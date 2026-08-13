#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cfenv>
#include <complex>
#include <cstddef>
#include <limits>
#include <optional>
#include <thread>

#ifdef _OPENMP
#include <omp.h>
#endif

#include "disc_norm_report_test_utils.hpp"
#include "weiss_task_test_access.hpp"

namespace task_fixture = qsp_tools::weiss::task_fixture;

namespace {

using Scalar = std::complex<double>;
using Event = task_fixture::Event;
using Failure = task_fixture::Failure;

#ifdef _OPENMP
class ScopedOpenmpSettings final {
 public:
	explicit ScopedOpenmpSettings(int threads) noexcept
			: dynamic_{omp_get_dynamic()}, threads_{omp_get_max_threads()} {
		omp_set_dynamic(0);
		omp_set_num_threads(threads);
	}
	~ScopedOpenmpSettings() {
		omp_set_num_threads(threads_);
		omp_set_dynamic(dynamic_);
	}

 private:
	int dynamic_;
	int threads_;
};
#else
class ScopedOpenmpSettings final {
 public:
	explicit ScopedOpenmpSettings(int) noexcept {}
};
#endif

class ScopedRoundingMode final {
 public:
	explicit ScopedRoundingMode(int mode) noexcept
			: original_{std::fegetround()}, active_{std::fesetround(mode) == 0} {}
	~ScopedRoundingMode() {
		if (original_ != -1) {
			static_cast<void>(std::fesetround(original_));
		}
	}

	[[nodiscard]] auto active() const noexcept -> bool { return active_; }

 private:
	int original_;
	bool active_;
};

struct Evidence {
	std::array<std::atomic_uint, 7> visits{};
	std::atomic_int wrong_task_rounding{};
	std::atomic_int wrong_interval_rounding{};
	std::atomic<Event> failure_event{Event::InterpolationValidation};
	std::array<std::atomic<Failure>, task_fixture::pointwise_task_cutoff>
			failures{};
	std::atomic_uint* indexed_visits{};
	std::size_t indexed_visit_count{};
};

auto active_evidence = std::atomic<Evidence*>{nullptr};

auto observe(Event event, std::size_t index) noexcept -> Failure {
	auto* evidence = active_evidence.load(std::memory_order_acquire);
	if (evidence == nullptr) {
		return Failure::None;
	}
	evidence->visits[static_cast<std::size_t>(event)].fetch_add(
			1U, std::memory_order_relaxed);
	if (evidence->indexed_visits != nullptr &&
	    index < evidence->indexed_visit_count) {
		evidence->indexed_visits[index].fetch_add(1U, std::memory_order_relaxed);
	}
	if (event == Event::ResidualRounding) {
		if (std::fegetround() != FE_UPWARD) {
			evidence->wrong_interval_rounding.fetch_add(1, std::memory_order_relaxed);
		}
	} else if (std::fegetround() != FE_DOWNWARD) {
		evidence->wrong_task_rounding.fetch_add(1, std::memory_order_relaxed);
	}
	if (event == evidence->failure_event.load(std::memory_order_relaxed) &&
	    index < evidence->failures.size()) {
		return evidence->failures[index].load(std::memory_order_relaxed);
	}
	return Failure::None;
}

class ScopedEvidence final {
 public:
	explicit ScopedEvidence(Evidence& evidence) {
		active_evidence.store(&evidence, std::memory_order_release);
		task_fixture::set_hook(observe);
	}
	~ScopedEvidence() {
		task_fixture::set_hook(nullptr);
		active_evidence.store(nullptr, std::memory_order_release);
	}
};

auto sample_points(std::size_t count) -> Eigen::VectorX<Scalar> {
	auto points = Eigen::VectorX<Scalar>(static_cast<Eigen::Index>(count));
	for (auto index = std::size_t{}; index < count; ++index) {
		points[static_cast<Eigen::Index>(index)] =
				Scalar{0.125 + (static_cast<double>(index) * 1e-4),
		           -0.25 + (static_cast<double>(index) * 2e-4)};
	}
	return points;
}

auto check_polynomial_exact(auto const& actual, auto const& expected) -> void {
	REQUIRE(actual.offset() == expected.offset());
	REQUIRE(actual.size() == expected.size());
	CHECK(
			(actual.coeffs_dense().array() == expected.coeffs_dense().array()).all());
}

auto event_visits(Evidence const& evidence, Event event) -> unsigned {
	return evidence.visits[static_cast<std::size_t>(event)].load(
			std::memory_order_relaxed);
}

auto check_report_exact(auto const& actual, auto const& expected) -> void {
	check_polynomial_exact(actual.factor(), expected.factor());
	CHECK(qsp_tools::test::disc_norm_report::same_report(
			actual.admission().norm_enclosure(),
			expected.admission().norm_enclosure()));
	CHECK(actual.admission().gap_lower_bound() ==
	      expected.admission().gap_lower_bound());
	CHECK(actual.residual().upper_bound() == expected.residual().upper_bound());
	CHECK(actual.termination() == expected.termination());
	CHECK(actual.resources().iterations() == expected.resources().iterations());
	CHECK(actual.resources().final_grid_size() ==
	      expected.resources().final_grid_size());
	CHECK(actual.resources().peak_grid_size() ==
	      expected.resources().peak_grid_size());
	CHECK(actual.resources().final_workspace_bytes() ==
	      expected.resources().final_workspace_bytes());
	CHECK(actual.resources().peak_workspace_bytes() ==
	      expected.resources().peak_workspace_bytes());
	CHECK(actual.resources().work() == expected.resources().work());
}

}  // namespace

TEST_CASE("Weiss task cutoffs are fixed at the specified boundaries",
          "[unit][weiss][tasks][cutoff]") {
	STATIC_REQUIRE(task_fixture::pointwise_task_cutoff == std::size_t{16'384});
	STATIC_REQUIRE(task_fixture::residual_pair_task_cutoff ==
	               std::size_t{65'536});
	CHECK_FALSE(task_fixture::pointwise_route_is_tasked(16'383));
	CHECK(task_fixture::pointwise_route_is_tasked(16'384));
	CHECK_FALSE(task_fixture::residual_route_is_tasked(65'535));
	CHECK(task_fixture::residual_route_is_tasked(65'536));
}

TEST_CASE("Weiss workspace model charges its actual indexed slot types",
          "[unit][weiss][tasks][workspace][accounting]") {
	constexpr auto grid = std::size_t{64};
	constexpr auto prior_scalar_bytes = grid * std::size_t{16} * sizeof(Scalar);
	constexpr auto status_bytes = grid * sizeof(task_fixture::status_slot);

	auto const status_dominant =
			task_fixture::modeled_workspace_bytes<Scalar>(grid, 0, 1);
	REQUIRE(status_dominant.has_value());
	constexpr auto one_residual = sizeof(task_fixture::residual_slot<Scalar>);
	CHECK(*status_dominant ==
	      prior_scalar_bytes + std::max(status_bytes, one_residual));

	auto const residual_dominant =
			task_fixture::modeled_workspace_bytes<Scalar>(grid, 1, 2);
	REQUIRE(residual_dominant.has_value());
	constexpr auto three_residuals =
			std::size_t{3} * sizeof(task_fixture::residual_slot<Scalar>);
	CHECK(*residual_dominant ==
	      prior_scalar_bytes + std::max(status_bytes, three_residuals));
}

TEST_CASE("Weiss workspace admission is exact and precedes task submission",
          "[unit][weiss][tasks][workspace][boundary]") {
	using Poly = qsp_tools::polynomial::Laurent<Scalar>;
	Poly const b{{Scalar{}, Scalar{0.25, 0.0}}, 0};
	auto const baseline = qsp_tools::weiss::complete(b, 1e-10);
	REQUIRE(baseline.has_value());
	auto config = qsp_tools::weiss::Options{};
	config.max_iterations = baseline->resources().iterations();
	config.max_grid_size = baseline->resources().peak_grid_size();
	config.max_work = baseline->resources().work();
	config.max_workspace_bytes = baseline->resources().peak_workspace_bytes();

	auto const exact = qsp_tools::weiss::complete(b, 1e-10, config);
	REQUIRE(exact.has_value());
	CHECK(exact->resources().final_workspace_bytes() ==
	      config.max_workspace_bytes);
	CHECK(exact->resources().peak_workspace_bytes() ==
	      config.max_workspace_bytes);

	--config.max_workspace_bytes;
	auto evidence = Evidence{};
	auto observed = ScopedEvidence{evidence};
	auto const rejected = qsp_tools::weiss::complete(b, 1e-10, config);
	REQUIRE_FALSE(rejected.has_value());
	CHECK(rejected.error() == qsp_tools::weiss::Error::WorkspaceLimit);
	CHECK(event_visits(evidence, Event::Logarithm) == 0U);
	CHECK(event_visits(evidence, Event::Exponential) == 0U);
	CHECK(event_visits(evidence, Event::ResidualCoefficient) == 0U);
}

TEST_CASE("Weiss interpolation tasks preserve exact state and lowest-index errors",
          "[unit][weiss][tasks][interpolation][determinism][error][fenv]") {
	auto const points = sample_points(32);
	auto rounding = ScopedRoundingMode{FE_DOWNWARD};
	REQUIRE(rounding.active());
	auto const serial = task_fixture::interpolate<false>(points, 0.875, 0.25);
	REQUIRE(serial.has_value());
	for (int threads : {1, 2, 4}) {
		auto settings = ScopedOpenmpSettings{threads};
		auto evidence = Evidence{};
		auto observed = ScopedEvidence{evidence};
		auto const tasked = task_fixture::interpolate<true>(points, 0.875, 0.25);
		REQUIRE(tasked.has_value());
		check_polynomial_exact(*tasked, *serial);
		CHECK(event_visits(evidence, Event::InterpolationValidation) == 32U);
		CHECK(event_visits(evidence, Event::InterpolationDemodulation) == 32U);
		CHECK(evidence.wrong_task_rounding.load(std::memory_order_relaxed) == 0);
		CHECK(std::fegetround() == FE_DOWNWARD);
	}

	auto serial_evidence = Evidence{};
	serial_evidence.failure_event.store(Event::InterpolationValidation);
	serial_evidence.failures[3].store(Failure::NonFiniteInput);
	serial_evidence.failures[17].store(Failure::BadAlloc);
	auto serial_failure = std::optional<qsp_tools::weiss::Error>{};
	{
		auto observed = ScopedEvidence{serial_evidence};
		auto const failed = task_fixture::interpolate<false>(points);
		REQUIRE_FALSE(failed.has_value());
		serial_failure.emplace(failed.error());
	}
	for (int threads : {1, 2, 4}) {
		auto settings = ScopedOpenmpSettings{threads};
		auto evidence = Evidence{};
		evidence.failure_event.store(Event::InterpolationValidation);
		evidence.failures[3].store(Failure::NonFiniteInput);
		evidence.failures[17].store(Failure::BadAlloc);
		auto observed = ScopedEvidence{evidence};
		auto const failed = task_fixture::interpolate<true>(points);
		REQUIRE_FALSE(failed.has_value());
		CHECK(failed.error() == *serial_failure);
		CHECK(event_visits(evidence, Event::InterpolationValidation) == 32U);
		CHECK(std::fegetround() == FE_DOWNWARD);
	}

	auto length_error_evidence = Evidence{};
	length_error_evidence.failure_event.store(Event::InterpolationDemodulation);
	length_error_evidence.failures[5].store(Failure::LengthError);
	{
		auto observed = ScopedEvidence{length_error_evidence};
		auto const failed = task_fixture::interpolate<true>(points);
		REQUIRE_FALSE(failed.has_value());
		CHECK(failed.error() == qsp_tools::weiss::Error::ResourceOverflow);
		CHECK(std::fegetround() == FE_DOWNWARD);
	}
}

TEST_CASE("Weiss public completion is exact across configured thread counts",
          "[unit][weiss][tasks][completion][determinism][accounting][fenv]") {
	using Poly = qsp_tools::polynomial::Laurent<Scalar>;
	Poly const b{{Scalar{}, Scalar{0.25, 0.0}}, 0};
	auto rounding = ScopedRoundingMode{FE_DOWNWARD};
	REQUIRE(rounding.active());
	auto const unconstrained = qsp_tools::weiss::complete(b, 1e-10);
	REQUIRE(unconstrained.has_value());
	auto config = qsp_tools::weiss::Options{};
	config.max_iterations = unconstrained->resources().iterations();
	config.max_grid_size = unconstrained->resources().peak_grid_size();
	config.max_workspace_bytes =
			unconstrained->resources().peak_workspace_bytes();
	config.max_work = unconstrained->resources().work();
	auto serial = std::optional<qsp_tools::weiss::CompletionResult<Scalar>>{};
	{
		auto settings = ScopedOpenmpSettings{1};
		serial.emplace(qsp_tools::weiss::complete(b, 1e-10, config));
	}
	REQUIRE(serial.has_value());
	REQUIRE(serial->has_value());
	for (int threads : {1, 2, 4}) {
		auto settings = ScopedOpenmpSettings{threads};
		auto const tasked = qsp_tools::weiss::complete(b, 1e-10, config);
		REQUIRE(tasked.has_value());
		check_report_exact(*tasked, **serial);
		CHECK(std::fegetround() == FE_DOWNWARD);
	}
}

TEST_CASE("Weiss public completion crosses both production task cutoffs",
          "[unit][weiss][tasks][completion][cutoff][public]") {
	using Poly = qsp_tools::polynomial::Laurent<Scalar>;
	Eigen::VectorX<Scalar> coefficients = Eigen::VectorX<Scalar>::Zero(257);
	coefficients[256] = Scalar{31.0 / 32.0, 0.0};
	Poly const b{std::move(coefficients), 0};
	auto config = qsp_tools::weiss::Options{};
	config.max_iterations = 1;
	config.max_grid_size = task_fixture::pointwise_task_cutoff;
	constexpr auto residual_pairs = std::size_t{66'050};
	STATIC_REQUIRE(residual_pairs >= task_fixture::residual_pair_task_cutoff);
	CHECK(task_fixture::residual_route_is_tasked(residual_pairs));
	auto rounding = ScopedRoundingMode{FE_DOWNWARD};
	REQUIRE(rounding.active());
	auto reference = std::optional<qsp_tools::weiss::CompletionResult<Scalar>>{};
	{
		auto settings = ScopedOpenmpSettings{1};
		reference.emplace(qsp_tools::weiss::complete(b, 1e-8, config));
	}
	REQUIRE(reference.has_value());
	REQUIRE(reference->has_value());
	CHECK((*reference)->resources().final_grid_size() ==
	      task_fixture::pointwise_task_cutoff);
	CHECK((*reference)->resources().iterations() == 1U);
	for (int threads : {1, 2, 4}) {
		auto settings = ScopedOpenmpSettings{threads};
		auto const result = qsp_tools::weiss::complete(b, 1e-8, config);
		REQUIRE(result.has_value());
		check_report_exact(*result, **reference);
		CHECK(std::fegetround() == FE_DOWNWARD);
	}
}

TEST_CASE("Weiss log and exponential task stages join lowest-index failures",
          "[unit][weiss][tasks][completion][pointwise][error][cleanup][fenv]") {
	constexpr auto count = task_fixture::pointwise_task_cutoff;
	constexpr auto block_grain = task_fixture::pointwise_block_grain;
	constexpr auto lower_failure_index = std::size_t{3};
	constexpr auto upper_failure_index = std::size_t{8'193};
	STATIC_REQUIRE(count / block_grain == std::size_t{4});
	STATIC_REQUIRE(lower_failure_index / block_grain !=
	               upper_failure_index / block_grain);
	auto rounding = ScopedRoundingMode{FE_DOWNWARD};
	REQUIRE(rounding.active());
	auto verify_stage = [&]<Event Stage>() {
		auto serial_evidence = Evidence{};
		auto serial_indexed_visits = std::array<std::atomic_uint, count>{};
		serial_evidence.indexed_visits = serial_indexed_visits.data();
		serial_evidence.indexed_visit_count = count;
		serial_evidence.failure_event.store(Stage);
		serial_evidence.failures[lower_failure_index].store(
				Failure::NumericalInstability);
		serial_evidence.failures[upper_failure_index].store(Failure::BadAlloc);
		auto serial_failure = std::optional<qsp_tools::weiss::Error>{};
		{
			auto observed = ScopedEvidence{serial_evidence};
			auto const failed = task_fixture::pointwise_stage<Stage, false>(count);
			REQUIRE_FALSE(failed.has_value());
			serial_failure.emplace(failed.error());
		}
		CHECK(*serial_failure == qsp_tools::weiss::Error::NumericalInstability);
		CHECK(event_visits(serial_evidence, Stage) == count);
		CHECK(std::ranges::all_of(serial_indexed_visits, [](auto const& visits) {
			return visits.load(std::memory_order_relaxed) == 1U;
		}));
		for (int threads : {1, 2, 4}) {
			auto settings = ScopedOpenmpSettings{threads};
			auto evidence = Evidence{};
			auto indexed_visits = std::array<std::atomic_uint, count>{};
			evidence.indexed_visits = indexed_visits.data();
			evidence.indexed_visit_count = count;
			evidence.failure_event.store(Stage);
			evidence.failures[lower_failure_index].store(
					Failure::NumericalInstability);
			evidence.failures[upper_failure_index].store(Failure::BadAlloc);
			{
				auto observed = ScopedEvidence{evidence};
				auto const failed = task_fixture::pointwise_stage<Stage, true>(count);
				REQUIRE_FALSE(failed.has_value());
				CHECK(failed.error() == *serial_failure);
				CHECK(event_visits(evidence, Stage) == count);
				CHECK(evidence.wrong_task_rounding.load(std::memory_order_relaxed) ==
				      0);
				CHECK(std::fegetround() == FE_DOWNWARD);
			}
			CHECK(std::ranges::all_of(indexed_visits, [](auto const& visits) {
				return visits.load(std::memory_order_relaxed) == 1U;
			}));
			auto const cleaned = task_fixture::pointwise_stage<Stage, true>(count);
			REQUIRE(cleaned.has_value());
			CHECK(std::fegetround() == FE_DOWNWARD);
		}
	};
	verify_stage.template operator()<Event::Logarithm>();
	verify_stage.template operator()<Event::Exponential>();
}

TEST_CASE(
		"Weiss residual tasks preserve coefficient order and per-task rounding",
		"[unit][weiss][tasks][residual][determinism][error][fenv]") {
	using Poly = qsp_tools::polynomial::Laurent<Scalar>;
	Poly const a{{Scalar{0.8, 0.1}, Scalar{-0.15, 0.05}, Scalar{0.025, -0.02},
	              Scalar{-0.005, 0.003}},
	             -3};
	Poly const b{{Scalar{0.1, -0.05}, Scalar{0.2, 0.025}, Scalar{-0.03, 0.01}},
	             0};
	auto rounding = ScopedRoundingMode{FE_DOWNWARD};
	REQUIRE(rounding.active());
	auto const serial = task_fixture::residual<false>(a, b);
	REQUIRE(serial.has_value());
	for (int threads : {1, 2, 4}) {
		auto settings = ScopedOpenmpSettings{threads};
		auto evidence = Evidence{};
		auto observed = ScopedEvidence{evidence};
		auto const tasked = task_fixture::residual<true>(a, b);
		REQUIRE(tasked.has_value());
		CHECK(*tasked == *serial);
		CHECK(event_visits(evidence, Event::ResidualCoefficient) == 7U);
		CHECK(event_visits(evidence, Event::ResidualRounding) == 7U);
		CHECK(evidence.wrong_task_rounding.load(std::memory_order_relaxed) == 0);
		CHECK(evidence.wrong_interval_rounding.load(std::memory_order_relaxed) ==
		      0);
		CHECK(std::fegetround() == FE_DOWNWARD);
	}

	auto serial_error_evidence = Evidence{};
	serial_error_evidence.failure_event.store(Event::ResidualCoefficient);
	serial_error_evidence.failures[1].store(Failure::DirectedRoundingFailure);
	serial_error_evidence.failures[4].store(Failure::BadAlloc);
	auto serial_failure = std::optional<qsp_tools::weiss::Error>{};
	{
		auto observed = ScopedEvidence{serial_error_evidence};
		auto const failed = task_fixture::residual<false>(a, b);
		REQUIRE_FALSE(failed.has_value());
		serial_failure.emplace(failed.error());
	}
	for (int threads : {1, 2, 4}) {
		auto settings = ScopedOpenmpSettings{threads};
		auto evidence = Evidence{};
		evidence.failure_event.store(Event::ResidualCoefficient);
		evidence.failures[1].store(Failure::DirectedRoundingFailure);
		evidence.failures[4].store(Failure::BadAlloc);
		{
			auto observed = ScopedEvidence{evidence};
			auto const failed = task_fixture::residual<true>(a, b);
			REQUIRE_FALSE(failed.has_value());
			CHECK(failed.error() == *serial_failure);
			CHECK(event_visits(evidence, Event::ResidualCoefficient) == 7U);
			CHECK(event_visits(evidence, Event::ResidualRounding) == 5U);
			CHECK(std::fegetround() == FE_DOWNWARD);
		}
	}
	auto const cleaned = task_fixture::residual<true>(a, b);
	REQUIRE(cleaned.has_value());
	CHECK(*cleaned == *serial);
}

TEST_CASE("Weiss keeps safe admission evidence exact across task routing",
          "[unit][weiss][tasks][completion][resource][evidence]") {
	using Poly = qsp_tools::polynomial::Laurent<Scalar>;
	Poly const b{{Scalar{1e-3, 0.0}, Scalar{1e-3, 0.0}, Scalar{-1e-3, 0.0}}, 0};
	auto config = qsp_tools::weiss::Options{};
	config.max_grid_size = 8;
	auto const serial = qsp_tools::weiss::complete(b, 1e-6, config);
	REQUIRE(serial.has_value());
	REQUIRE(serial->admission().norm_enclosure().resource_evidence());
	for (int threads : {1, 2, 4}) {
		auto settings = ScopedOpenmpSettings{threads};
		auto const tasked = qsp_tools::weiss::complete(b, 1e-6, config);
		REQUIRE(tasked.has_value());
		check_report_exact(*tasked, *serial);
	}
}

TEST_CASE("Weiss direct completion reuses an active task session",
          "[unit][weiss][tasks][completion][session][nested]") {
	using Poly = qsp_tools::polynomial::Laurent<Scalar>;
	Poly const b{{Scalar{}, Scalar{0.25, 0.0}}, 0};
	auto const serial = qsp_tools::weiss::complete(b, 1e-10);
	REQUIRE(serial.has_value());
	auto nested = std::optional<qsp_tools::weiss::CompletionResult<Scalar>>{};
	auto outer = [&]() noexcept {
		nested.emplace(qsp_tools::weiss::complete(b, 1e-10));
	};
	qsp_tools::detail::task_runtime::run_session(outer);
	REQUIRE(nested.has_value());
	REQUIRE(nested->has_value());
	check_report_exact(**nested, *serial);
}

TEST_CASE("Weiss concurrent direct completions return exact reports",
          "[unit][weiss][tasks][completion][session][concurrent]") {
	using Poly = qsp_tools::polynomial::Laurent<Scalar>;
	using Result = qsp_tools::weiss::CompletionResult<Scalar>;
	Poly const b{{Scalar{}, Scalar{0.25, 0.0}}, 0};
	auto const serial = qsp_tools::weiss::complete(b, 1e-10);
	REQUIRE(serial.has_value());
	auto concurrent = std::array<std::optional<Result>, 2>{};
	auto callers = std::array<std::jthread, 2>{};
	for (auto index = std::size_t{}; index < callers.size(); ++index) {
		callers[index] = std::jthread{[&, index] {
			auto settings = ScopedOpenmpSettings{4};
			concurrent[index].emplace(qsp_tools::weiss::complete(b, 1e-10));
		}};
	}
	for (auto& caller : callers) {
		caller.join();
	}
	for (auto const& result : concurrent) {
		REQUIRE(result.has_value());
		REQUIRE(result->has_value());
		check_report_exact(**result, *serial);
	}
}

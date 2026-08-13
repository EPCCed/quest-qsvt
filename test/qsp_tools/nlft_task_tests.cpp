#include <catch2/catch_test_macros.hpp>

#include <array>
#include <atomic>
#include <cfenv>
#include <complex>
#include <cstddef>
#include <limits>
#include <thread>
#include <vector>

#ifdef _OPENMP
#include <omp.h>
#endif

#include "detail/task_runtime.hpp"
#include "nlft.hpp"

namespace nlft = qsp_tools::nlft;
namespace task_runtime = qsp_tools::detail::task_runtime;

namespace {

using Scalar = std::complex<double>;
using ForwardResult = nlft::ForwardResult<Scalar>;
using InverseResult = nlft::InverseResult<Scalar>;
using TaskEvent = nlft::details::TaskTestEvent;
using TaskFailure = nlft::details::TaskTestFailure;

constexpr auto task_coefficient_count = std::size_t{2049};

#ifdef _OPENMP
class ScopedOpenmpSettings final {
 public:
	explicit ScopedOpenmpSettings(int threads) noexcept
			: dynamic_{omp_get_dynamic()}, threads_{omp_get_max_threads()} {
		omp_set_dynamic(0);
		omp_set_num_threads(threads);
	}

	ScopedOpenmpSettings(ScopedOpenmpSettings const&) = delete;
	auto operator=(ScopedOpenmpSettings const&) -> ScopedOpenmpSettings& = delete;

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

class ScopedRounding final {
 public:
	explicit ScopedRounding(int mode) : previous_{std::fegetround()} {
		REQUIRE(previous_ != -1);
		REQUIRE(std::fesetround(mode) == 0);
	}

	ScopedRounding(ScopedRounding const&) = delete;
	auto operator=(ScopedRounding const&) -> ScopedRounding& = delete;

	~ScopedRounding() { static_cast<void>(std::fesetround(previous_)); }

 private:
	int previous_;
};

struct TaskEvidence {
	std::array<std::atomic_uint, 5> visits{};
	std::atomic_int unexpected_rounding{};
	std::atomic_int maximum_level{};
	std::atomic<TaskEvent> injected_event{TaskEvent::Session};
	std::array<std::atomic<TaskFailure>, 4> injected_failures{};
};

auto active_evidence = std::atomic<TaskEvidence*>{};

auto record_task(TaskEvent event, std::size_t index) noexcept -> TaskFailure {
	auto* const evidence = active_evidence.load(std::memory_order_acquire);
	if (evidence == nullptr) {
		return TaskFailure::None;
	}
	auto const slot = static_cast<std::size_t>(event);
	evidence->visits[slot].fetch_add(1U, std::memory_order_relaxed);
	if (std::fegetround() != FE_DOWNWARD) {
		evidence->unexpected_rounding.fetch_add(1, std::memory_order_relaxed);
	}
#ifdef _OPENMP
	auto observed = omp_get_level();
	auto maximum = evidence->maximum_level.load(std::memory_order_relaxed);
	while (maximum < observed &&
	       !evidence->maximum_level.compare_exchange_weak(
						 maximum, observed, std::memory_order_relaxed)) {
	}
#endif
	if (evidence->injected_event.load(std::memory_order_relaxed) == event &&
	    index < evidence->injected_failures.size()) {
		return evidence->injected_failures[index].load(std::memory_order_relaxed);
	}
	return TaskFailure::None;
}

class ScopedTaskEvidence final {
 public:
	explicit ScopedTaskEvidence(TaskEvidence& evidence) : evidence_{evidence} {
		active_evidence.store(&evidence_, std::memory_order_release);
		nlft::details::set_task_test_hook(record_task);
	}

	ScopedTaskEvidence(ScopedTaskEvidence const&) = delete;
	auto operator=(ScopedTaskEvidence const&) -> ScopedTaskEvidence& = delete;

	~ScopedTaskEvidence() {
		nlft::details::set_task_test_hook(nullptr);
		active_evidence.store(nullptr, std::memory_order_release);
	}

 private:
	TaskEvidence& evidence_;
};

[[nodiscard]] auto make_gamma(std::size_t count) -> std::vector<Scalar> {
	auto gamma = std::vector<Scalar>(count);
	for (auto index = std::size_t{}; index < count; ++index) {
		auto const real = static_cast<double>((7 * index) % 19) - 9.0;
		auto const imaginary = static_cast<double>((11 * index) % 23) - 11.0;
		gamma[index] = Scalar{real * 1e-4, imaginary * 1e-4};
	}
	return gamma;
}

auto check_polynomial_exact(auto const& actual, auto const& expected) -> void {
	REQUIRE(actual.offset() == expected.offset());
	REQUIRE(actual.size() == expected.size());
	CHECK(
			(actual.coeffs_dense().array() == expected.coeffs_dense().array()).all());
}

auto check_forward_exact(ForwardResult const& actual,
                         ForwardResult const& expected) -> void {
	REQUIRE(actual.has_value() == expected.has_value());
	if (!expected) {
		CHECK(actual.error() == expected.error());
		return;
	}
	check_polynomial_exact(actual->a_poly, expected->a_poly);
	check_polynomial_exact(actual->b_poly, expected->b_poly);
}

auto check_inverse_exact(InverseResult const& actual,
                         InverseResult const& expected) -> void {
	REQUIRE(actual.has_value() == expected.has_value());
	if (!expected) {
		CHECK(actual.error() == expected.error());
		return;
	}
	REQUIRE(actual->gamma.size() == expected->gamma.size());
	CHECK(actual->gamma == expected->gamma);
	check_polynomial_exact(actual->xi, expected->xi);
	check_polynomial_exact(actual->eta, expected->eta);
}

[[nodiscard]] auto visit_count(TaskEvidence const& evidence, TaskEvent event)
		-> unsigned {
	return evidence.visits[static_cast<std::size_t>(event)].load(
			std::memory_order_relaxed);
}

}  // namespace

TEST_CASE("NLFT tasking preserves exact state with one, two, and four threads",
          "[unit][nlft][tasks][determinism]") {
	auto const gamma = make_gamma(task_coefficient_count);
	auto reference_forward =
			ForwardResult{std::unexpected(nlft::NLFTError::ResourceLimit)};
	auto reference_inverse =
			InverseResult{std::unexpected(nlft::NLFTError::ResourceLimit)};

	for (int const threads : {1, 2, 4}) {
		INFO("threads=" << threads);
		auto settings = ScopedOpenmpSettings{threads};
		auto rounding = ScopedRounding{FE_DOWNWARD};
		auto evidence = TaskEvidence{};
		auto observed = ScopedTaskEvidence{evidence};

		auto const forward = nlft::forward_transform(gamma, -7);
		REQUIRE(forward.has_value());
		auto const inverse =
				nlft::inverse_transform(forward->a_poly, forward->b_poly);
		REQUIRE(inverse.has_value());

		if (threads == 1) {
			reference_forward = forward;
			reference_inverse = inverse;
		} else {
			check_forward_exact(forward, reference_forward);
			check_inverse_exact(inverse, reference_inverse);
		}

		CHECK(visit_count(evidence, TaskEvent::Session) == 2U);
		CHECK(visit_count(evidence, TaskEvent::ForwardRecursion) == 2U);
		CHECK(visit_count(evidence, TaskEvent::ForwardProduct) == 4U);
		CHECK(visit_count(evidence, TaskEvent::InverseInputProduct) == 4U);
		CHECK(visit_count(evidence, TaskEvent::InverseOutputProduct) == 4U);
		CHECK(evidence.unexpected_rounding.load(std::memory_order_relaxed) == 0);
		CHECK(std::fegetround() == FE_DOWNWARD);
	}
}

TEST_CASE("NLFT retains serial recursion below the task cutoff",
          "[unit][nlft][tasks][cutoff]") {
	auto settings = ScopedOpenmpSettings{4};
	auto rounding = ScopedRounding{FE_DOWNWARD};
	auto evidence = TaskEvidence{};
	auto observed = ScopedTaskEvidence{evidence};

	auto const result = nlft::forward_transform(make_gamma(2048));

	REQUIRE(result.has_value());
	CHECK(visit_count(evidence, TaskEvent::Session) == 1U);
	CHECK(visit_count(evidence, TaskEvent::ForwardRecursion) == 0U);
	CHECK(visit_count(evidence, TaskEvent::ForwardProduct) == 0U);
}

TEST_CASE("NLFT task failures preserve lexical errors and resource mapping",
          "[unit][nlft][tasks][error][resource]") {
	auto const gamma = make_gamma(task_coefficient_count);

	for (int const threads : {1, 2, 4}) {
		INFO("threads=" << threads);
		auto settings = ScopedOpenmpSettings{threads};
		auto rounding = ScopedRounding{FE_DOWNWARD};

		{
			auto evidence = TaskEvidence{};
			evidence.injected_event.store(TaskEvent::ForwardRecursion);
			evidence.injected_failures[0].store(TaskFailure::InvalidInput);
			evidence.injected_failures[1].store(TaskFailure::BadAlloc);
			auto observed = ScopedTaskEvidence{evidence};
			auto const result = nlft::forward_transform(gamma);
			REQUIRE_FALSE(result.has_value());
			CHECK(result.error() == nlft::NLFTError::InvalidInput);
		}

		{
			auto evidence = TaskEvidence{};
			evidence.injected_event.store(TaskEvent::ForwardProduct);
			evidence.injected_failures[1].store(TaskFailure::BadAlloc);
			auto observed = ScopedTaskEvidence{evidence};
			auto const result = nlft::forward_transform(gamma);
			REQUIRE_FALSE(result.has_value());
			CHECK(result.error() == nlft::NLFTError::ResourceLimit);
		}

		{
			auto evidence = TaskEvidence{};
			evidence.injected_event.store(TaskEvent::ForwardProduct);
			evidence.injected_failures[2].store(TaskFailure::LengthError);
			auto observed = ScopedTaskEvidence{evidence};
			auto const result = nlft::forward_transform(gamma);
			REQUIRE_FALSE(result.has_value());
			CHECK(result.error() == nlft::NLFTError::ResourceLimit);
		}

		auto const forward = nlft::forward_transform(gamma);
		REQUIRE(forward.has_value());
		{
			auto evidence = TaskEvidence{};
			evidence.injected_event.store(TaskEvent::InverseInputProduct);
			evidence.injected_failures[0].store(TaskFailure::InvalidInput);
			evidence.injected_failures[1].store(TaskFailure::BadAlloc);
			auto observed = ScopedTaskEvidence{evidence};
			auto const result =
					nlft::inverse_transform(forward->a_poly, forward->b_poly);
			REQUIRE_FALSE(result.has_value());
			CHECK(result.error() == nlft::NLFTError::InvalidInput);
		}

		{
			auto evidence = TaskEvidence{};
			evidence.injected_event.store(TaskEvent::InverseOutputProduct);
			evidence.injected_failures[3].store(TaskFailure::LengthError);
			auto observed = ScopedTaskEvidence{evidence};
			auto const result =
					nlft::inverse_transform(forward->a_poly, forward->b_poly);
			REQUIRE_FALSE(result.has_value());
			CHECK(result.error() == nlft::NLFTError::ResourceLimit);
		}
	}
}

TEST_CASE("NLFT direct sessions compose when nested and called concurrently",
          "[unit][nlft][tasks][session][nested][concurrent]") {
	auto const gamma = make_gamma(task_coefficient_count);
	auto settings = ScopedOpenmpSettings{4};
	auto rounding = ScopedRounding{FE_DOWNWARD};
	auto evidence = TaskEvidence{};
	auto observed = ScopedTaskEvidence{evidence};
	auto nested = ForwardResult{std::unexpected(nlft::NLFTError::ResourceLimit)};

	auto session = [&]() noexcept { nested = nlft::forward_transform(gamma); };
	task_runtime::run_session(session);
	REQUIRE(nested.has_value());
#ifdef _OPENMP
	CHECK(evidence.maximum_level.load(std::memory_order_relaxed) == 1);
#endif

	auto concurrent = std::array<ForwardResult, 2>{
			std::unexpected(nlft::NLFTError::ResourceLimit),
			std::unexpected(nlft::NLFTError::ResourceLimit)};
	auto callers = std::array<std::jthread, 2>{};
	for (auto index = std::size_t{}; index < callers.size(); ++index) {
		callers[index] = std::jthread{[&, index] {
			static_cast<void>(std::fesetround(FE_DOWNWARD));
			concurrent[index] = nlft::forward_transform(gamma);
		}};
	}
	for (auto& caller : callers) {
		caller.join();
	}

	check_forward_exact(concurrent[0], nested);
	check_forward_exact(concurrent[1], nested);
	CHECK(visit_count(evidence, TaskEvent::Session) == 3U);
}

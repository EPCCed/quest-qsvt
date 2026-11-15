#include <cli_driver.hpp>
#include <qsp_execution.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <spdlog/sinks/ostream_sink.h>
#include <spdlog/spdlog.h>
#include <Eigen/Core>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <array>
#include <bit>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

namespace driver = qsvt::cli_driver;
namespace solvers = qsvt::cli_driver::qsp_solvers;

using PipelineOptions = solvers::PipelineOptions<double>;
using PipelineResult = solvers::PipelineResult<double>;
using PipelineReport = solvers::PhaseSynthesisResult<double>;
using PhaseOutcome = solvers::NumericalPhaseResult<double>;

class ScopedDefaultLogger final {
 public:
	explicit ScopedDefaultLogger(std::shared_ptr<spdlog::logger> replacement)
			: previous_{spdlog::default_logger()} {
		spdlog::set_default_logger(std::move(replacement));
	}
	~ScopedDefaultLogger() { spdlog::set_default_logger(std::move(previous_)); }

	ScopedDefaultLogger(ScopedDefaultLogger const&) = delete;
	auto operator=(ScopedDefaultLogger const&) -> ScopedDefaultLogger& = delete;

 private:
	std::shared_ptr<spdlog::logger> previous_;
};

[[nodiscard]] auto linear_phase_target() -> driver::PolyMonomial {
	auto coefficients = Eigen::VectorXcd(2);
	coefficients << std::complex<double>{0.0, 0.0},
			std::complex<double>{0.25, 0.0};
	return driver::PolyMonomial{std::move(coefficients), 0};
}

template <typename Polynomial>
[[nodiscard]] auto run_phase_pipeline(driver::QspExecutionOwner& execution,
                                      Polynomial polynomial,
                                      PipelineOptions options = {})
		-> std::expected<PipelineResult, std::string> {
	return execution.visit(
			[polynomial = std::move(polynomial), options = std::move(options)](
					auto const& executor) mutable -> PipelineResult {
				auto request = solvers::make_polynomial_phase_request(
						std::move(polynomial), std::move(options));
				if (!request) {
					return std::unexpected(std::move(request.error()));
				}
				return solvers::run_qsp(executor, std::move(*request));
			});
}

[[nodiscard]] auto phase_outcome(PipelineReport const& report)
		-> PhaseOutcome const* {
	return report.numerical.get();
}

[[nodiscard]] auto same_bits(double lhs, double rhs) noexcept -> bool {
	static_assert(sizeof(double) == sizeof(std::uint64_t));
	return std::bit_cast<std::uint64_t>(lhs) == std::bit_cast<std::uint64_t>(rhs);
}

}  // namespace

TEST_CASE("QSP worker requests accept auto or complete positive decimal counts",
          "[qsp-execution][workers]") {
	auto const automatic = driver::parse_qsp_worker_request("auto");
	REQUIRE(automatic.has_value());
	CHECK_FALSE(automatic->has_value());
	for (auto const text : {std::string_view{"1"}, std::string_view{"004"}}) {
		auto parsed = driver::parse_qsp_worker_request(text);
		REQUIRE(parsed.has_value());
		REQUIRE(parsed->has_value());
	}
	auto const maximum = driver::parse_qsp_worker_request(
			std::to_string(std::numeric_limits<std::size_t>::max()));
	REQUIRE(maximum.has_value());
	REQUIRE(maximum->has_value());
	CHECK(**maximum == std::numeric_limits<std::size_t>::max());
}

TEST_CASE("QSP worker requests reject incomplete or non-positive counts",
          "[qsp-execution][workers]") {
	auto const invalid = std::array{
			std::string_view{""},
			std::string_view{"0"},
			std::string_view{"-1"},
			std::string_view{"+1"},
			std::string_view{" 1"},
			std::string_view{"1 "},
			std::string_view{"1x"},
			std::string_view{"AUTO"},
			std::string_view{"184467440737095516160"},
	};
	std::ranges::for_each(invalid, [](std::string_view text) {
		CHECK_FALSE(driver::parse_qsp_worker_request(text).has_value());
	});
}

TEST_CASE("QSP worker resolution preserves exact local and distributed policy",
          "[qsp-execution][workers]") {
	auto const local_auto =
			driver::resolve_qsp_worker_request(std::nullopt, 4U, false);
	REQUIRE(local_auto.has_value());
	CHECK_FALSE(local_auto->requested.has_value());
	CHECK(local_auto->available == 4U);
	CHECK(local_auto->effective == 4U);
	CHECK_FALSE(local_auto->distributed);

	auto const local_two = driver::resolve_qsp_worker_request(2U, 4U, false);
	REQUIRE(local_two.has_value());
	CHECK(local_two->requested == 2U);
	CHECK(local_two->effective == 2U);
	CHECK_FALSE(driver::resolve_qsp_worker_request(5U, 4U, false));

	auto const distributed_auto =
			driver::resolve_qsp_worker_request(std::nullopt, 4U, true);
	REQUIRE(distributed_auto.has_value());
	CHECK(distributed_auto->effective == 1U);
	CHECK(distributed_auto->distributed);
	CHECK(driver::resolve_qsp_worker_request(1U, 4U, true));
	CHECK_FALSE(driver::resolve_qsp_worker_request(2U, 4U, true));
}

TEST_CASE("sequenced QSP execution stays lazy and starts no HPX runtime",
          "[qsp-execution][runtime]") {
	auto evidence = driver::resolve_qsp_worker_request(1U, 4U, false);
	REQUIRE(evidence.has_value());
	auto owner = driver::QspExecutionOwner::create(*evidence);
	REQUIRE(owner.has_value());
	CHECK_FALSE(owner->started());
	REQUIRE(owner->ensure_started().has_value());
	CHECK_FALSE(owner->started());
	auto const is_sequenced = owner->visit([](auto const& executor) {
		return std::same_as<std::remove_cvref_t<decltype(executor)>,
		                    hpx::execution::sequenced_executor>;
	});
	REQUIRE(is_sequenced.has_value());
	CHECK(*is_sequenced);
	REQUIRE(owner->finish().has_value());
}

TEST_CASE("parallel QSP execution starts an exact stock HPX runtime lazily",
          "[qsp-execution][runtime][hpx]") {
	auto const available = driver::qsp_available_worker_count();
	if (available < 2U) {
		SKIP("two processing units are required for the stock HPX runtime test");
	}
	auto evidence = driver::resolve_qsp_worker_request(2U, available, false);
	REQUIRE(evidence.has_value());
	auto owner = driver::QspExecutionOwner::create(*evidence);
	REQUIRE(owner.has_value());
	CHECK_FALSE(owner->started());
	auto const is_scheduled = owner->visit([](auto const& executor) {
		return std::same_as<std::remove_cvref_t<decltype(executor)>,
		                    qsp_tools::detail::graph_execution::ScheduledExecutor>;
	});
	REQUIRE(is_scheduled.has_value());
	CHECK(*is_scheduled);
	CHECK(owner->started());
	CHECK(owner->evidence().effective == 2U);
	REQUIRE(owner->finish().has_value());
	CHECK_FALSE(owner->started());
	REQUIRE(owner->finish().has_value());
}

TEST_CASE("distributed worker policy runs a graph without an HPX runtime",
          "[qsp-execution][runtime][mpi-policy]") {
	REQUIRE(hpx::get_runtime_ptr() == nullptr);
	for (auto const request :
	     {driver::QspWorkerRequest{std::nullopt}, driver::QspWorkerRequest{1U}}) {
		auto evidence = driver::resolve_qsp_worker_request(request, 4U, true);
		REQUIRE(evidence.has_value());
		auto owner = driver::QspExecutionOwner::create(*evidence);
		REQUIRE(owner.has_value());
		auto invoked = run_phase_pipeline(*owner, linear_phase_target());
		REQUIRE(invoked.has_value());
		REQUIRE(invoked->has_value());
		CHECK_FALSE(owner->started());
		REQUIRE(owner->finish().has_value());
		CHECK(hpx::get_runtime_ptr() == nullptr);
	}
}

TEST_CASE("QSP execution rejects inconsistent evidence before acquisition",
          "[qsp-execution][runtime][configuration]") {
	REQUIRE(hpx::get_runtime_ptr() == nullptr);
	auto const invalid = std::array{
			driver::QspWorkerEvidence{2U, 1U, 2U, false},
			driver::QspWorkerEvidence{2U, 4U, 1U, false},
			driver::QspWorkerEvidence{2U, 4U, 1U, true},
	};
	std::ranges::for_each(invalid, [](auto const& evidence) {
		CHECK_FALSE(driver::QspExecutionOwner::create(evidence));
		CHECK(hpx::get_runtime_ptr() == nullptr);
	});
}

TEST_CASE("QSP owner stops HPX after an early joined graph return",
          "[qsp-execution][runtime][lifecycle][hpx]") {
	auto const available = driver::qsp_available_worker_count();
	if (available < 2U) {
		SKIP("two processing units are required for the stock HPX lifecycle test");
	}
	REQUIRE(hpx::get_runtime_ptr() == nullptr);
	auto const return_early = [&]() -> std::expected<void, std::string> {
		auto evidence = driver::resolve_qsp_worker_request(2U, available, false);
		if (!evidence)
			return std::unexpected(evidence.error());
		auto owner = driver::QspExecutionOwner::create(*evidence);
		if (!owner)
			return std::unexpected(owner.error());
		auto invoked = run_phase_pipeline(*owner, linear_phase_target());
		if (!invoked)
			return std::unexpected(invoked.error());
		if (!*invoked) {
			return std::unexpected(
					std::string{driver::qsp_failure_to_string(invoked->error().code())});
		}
		CHECK(owner->started());
		CHECK(hpx::get_runtime_ptr() != nullptr);
		return std::unexpected("intentional early return after joined graph work");
	};
	auto const result = return_early();
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error() == "intentional early return after joined graph work");
	CHECK(hpx::get_runtime_ptr() == nullptr);
}

TEST_CASE("one HPX runtime spans a joined typed failure and catalog retry",
          "[qsp-execution][runtime][retry][hpx]") {
	auto const available = driver::qsp_available_worker_count();
	if (available < 2U) {
		SKIP("two processing units are required for the stock HPX retry test");
	}
	REQUIRE(hpx::get_runtime_ptr() == nullptr);
	auto selection = driver::select_inverse_catalog(5.0, 0.001);
	REQUIRE(selection.has_value());
	REQUIRE(selection->families.size() >= 2U);
	auto evidence = driver::resolve_qsp_worker_request(2U, available, false);
	REQUIRE(evidence.has_value());
	auto owner = driver::QspExecutionOwner::create(*evidence);
	REQUIRE(owner.has_value());

	auto captured = std::ostringstream{};
	auto sink = std::make_shared<spdlog::sinks::ostream_sink_mt>(captured);
	auto logger = std::make_shared<spdlog::logger>("qsp-retry-capture", sink);
	logger->set_level(spdlog::level::trace);
	logger->flush_on(spdlog::level::trace);
	auto runtime_address = static_cast<void const*>(nullptr);
	auto attempted_ids = std::vector<std::string>{};
	auto typed_failure = std::optional<solvers::PipelineFailureCode>{};
	auto retried = std::expected<std::size_t, std::string>{
			std::unexpected("retry body did not run")};
	{
		auto scoped_logger = ScopedDefaultLogger{logger};
		retried = driver::detail::with_inverse_catalog_retry<std::size_t>(
				*selection,
				{"no candidates", "typed graph failure",
				 "Classic NLFT synthesis failed", "Classic phase solving failed"},
				[&](auto const& family) -> std::expected<std::size_t, std::string> {
					attempted_ids.emplace_back(family.id);
					auto options = PipelineOptions{};
					if (attempted_ids.size() == 1U) {
						options.direct_certificate.max_work = 1U;
					}
					// Exercise a joined typed pipeline failure and success with one
					// polynomial type; catalog tests cover each family target itself.
					auto invoked =
							run_phase_pipeline(*owner, linear_phase_target(), options);
					if (!invoked)
						return std::unexpected(invoked.error());
					CHECK(owner->started());
					auto const current = static_cast<void const*>(hpx::get_runtime_ptr());
					REQUIRE(current != nullptr);
					if (runtime_address == nullptr)
						runtime_address = current;
					CHECK(current == runtime_address);
					if (!*invoked) {
						typed_failure = invoked->error().code();
						return std::unexpected(
								std::string{driver::qsp_failure_to_string(*typed_failure)});
					}
					auto const* outcome = phase_outcome(**invoked);
					if (outcome == nullptr)
						return std::unexpected("wrong QSP route");
					return outcome->phases.values().size();
				});
		logger->flush();
	}
	REQUIRE(retried.has_value());
	REQUIRE(attempted_ids.size() == 2U);
	REQUIRE(typed_failure.has_value());
	CHECK(*typed_failure == solvers::PipelineFailureCode::resource_limit);
	CHECK(*retried == 2U);
	CHECK(static_cast<void const*>(hpx::get_runtime_ptr()) == runtime_address);
	auto const log = captured.str();
	CHECK(log.find("solver resource limit. Retrying with looser epsilon=0.01") !=
	      std::string::npos);
	CHECK(log.find("kappa bucket 5 after typed graph failure") !=
	      std::string::npos);
	REQUIRE(owner->finish().has_value());
	CHECK(hpx::get_runtime_ptr() == nullptr);
}

TEST_CASE(
		"one and two workers preserve numerical and selected phase-certificate "
		"facts",
		"[qsp-execution][equivalence][hpx]") {
	auto const certificate_requested = GENERATE(false, true);
	auto const available = driver::qsp_available_worker_count();
	if (available < 2U) {
		SKIP("two processing units are required for executor equivalence");
	}
	auto run_with =
			[&](std::size_t workers) -> std::expected<PipelineReport, std::string> {
		auto evidence =
				driver::resolve_qsp_worker_request(workers, available, false);
		if (!evidence)
			return std::unexpected(evidence.error());
		auto owner = driver::QspExecutionOwner::create(*evidence);
		if (!owner)
			return std::unexpected(owner.error());
		auto options = PipelineOptions{};
		options.analysis.phase_certificate = certificate_requested;
		auto invoked = run_phase_pipeline(*owner, linear_phase_target(), options);
		if (!invoked)
			return std::unexpected(invoked.error());
		if (!*invoked) {
			return std::unexpected(
					std::string{driver::qsp_failure_to_string(invoked->error().code())});
		}
		auto report = std::move(*invoked).value();
		if (auto finished = owner->finish(); !finished) {
			return std::unexpected(finished.error());
		}
		return report;
	};
	auto sequenced = run_with(1U);
	auto scheduled = run_with(2U);
	REQUIRE(sequenced.has_value());
	REQUIRE(scheduled.has_value());
	CHECK(hpx::get_runtime_ptr() == nullptr);
	auto const* lhs = phase_outcome(*sequenced);
	auto const* rhs = phase_outcome(*scheduled);
	REQUIRE(lhs != nullptr);
	REQUIRE(rhs != nullptr);
	REQUIRE(lhs->phases.values().size() == rhs->phases.values().size());
	for (std::size_t index = 0; index < lhs->phases.values().size(); ++index) {
		CHECK(same_bits(lhs->phases.values()[index], rhs->phases.values()[index]));
	}
	auto const& left = lhs->facts;
	auto const& right = rhs->facts;
	CHECK(
			same_bits(left.admitted_gap_lower_bound, right.admitted_gap_lower_bound));
	CHECK(same_bits(left.completion_residual_upper_bound,
	                right.completion_residual_upper_bound));
	CHECK(left.completion_residual_upper_bound <=
	      PipelineOptions{}.completion_tolerance);
	CHECK(right.completion_residual_upper_bound <=
	      PipelineOptions{}.completion_tolerance);
	CHECK(left.completion_iterations == right.completion_iterations);
	CHECK(left.completion_final_grid_size == right.completion_final_grid_size);
	CHECK(left.completion_charged_work == right.completion_charged_work);
	CHECK(left.inverse.logical_work == right.inverse.logical_work);
	CHECK(sequenced->analysis.phase_certificate.has_value() ==
	      certificate_requested);
	CHECK(scheduled->analysis.phase_certificate.has_value() ==
	      certificate_requested);
	if (certificate_requested) {
		REQUIRE(sequenced->analysis.phase_certificate->has_value());
		REQUIRE(scheduled->analysis.phase_certificate->has_value());
		CHECK(same_bits(sequenced->analysis.phase_certificate->value()
		                    .report()
		                    .response_upper_bound(),
		                scheduled->analysis.phase_certificate->value()
		                    .report()
		                    .response_upper_bound()));
	}
}

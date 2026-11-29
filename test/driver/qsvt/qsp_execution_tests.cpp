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

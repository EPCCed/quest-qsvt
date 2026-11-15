#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <type_traits>
#include <variant>

namespace {
using namespace qsp_pipeline_test;
using namespace qsp_tools::solvers;

template <typename Analysis>
concept HasPhaseCertificate =
		requires(Analysis const& value) { value.phase_certificate; };

TEST_CASE("Optional control analysis is reflection scoped and preserves gates",
          "[unit][qsp][pipeline][control-analysis][controls][sequenced]") {
	STATIC_REQUIRE_FALSE(
			std::same_as<PhaseSynthesisResult<Real>, ControlSynthesisResult<Real>>);
	STATIC_REQUIRE_FALSE(HasPhaseCertificate<ControlAnalysis<Real>>);
	auto options = Options{};
	options.retention.max_bytes = 0;
	options.analysis.reflection_certificate = true;
	options.analysis.direct_certificate.max_work = 1;
	auto request = make_polynomial_control_request(
			Polynomial{{Scalar{0.125, 0.0}, Scalar{0.0625, 0.0}}, 0}, options);
	REQUIRE(request);
	auto result =
			run_qsp(qsp_tools::execution::SequencedExecutor{}, std::move(*request));
	REQUIRE(result);
	REQUIRE(result->numerical);
	CHECK(result->numerical->controls.gates.size() == 2);
	REQUIRE(result->analysis.reflection_certificate);
	REQUIRE_FALSE(result->analysis.reflection_certificate->has_value());
	auto const& failure = result->analysis.reflection_certificate->error();
	CHECK(failure.location ==
	      PipelineFailureLocation{PipelineStage::reconstruction, 3});
	REQUIRE(std::holds_alternative<direct_certificate::Failure>(failure.cause));
	CHECK(std::get<direct_certificate::Failure>(failure.cause) ==
	      direct_certificate::Failure::WorkLimit);
	auto numerical = result->numerical;
	auto accepted = require_certified(
			std::move(*result),
			ReflectionRequirements<Real>{.max_response_error = 1e-8});
	REQUIRE_FALSE(accepted);
	CHECK(accepted.error().reason ==
	      CertifiedAcceptanceFailure::analysis_unavailable);
	CHECK(accepted.error().result.numerical == numerical);
	CHECK(accepted.error().result.numerical->controls.gates.size() == 2);
}
}  // namespace

#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>
#include <variant>

namespace {
using namespace qsp_pipeline_test;
using namespace qsp_tools::solvers;

TEST_CASE(
		"An optional diagnostic cap preserves phases and both completed "
		"certificates",
		"[unit][qsp][pipeline][optional-diagnostic][phase][sequenced]") {
	auto options = Options{};
	options.retention.max_bytes = 0;
	options.analysis.phase_certificate = true;
	options.analysis.reflection_certificate = true;
	options.analysis.fast_diagnostic = true;
	options.analysis.forward_nlft.max_work = 1;
	auto request = make_polynomial_phase_request(
			Polynomial{{Scalar{}, Scalar{0.25, 0.0}}, 0}, options);
	REQUIRE(request);
	auto result =
			run_qsp(qsp_tools::execution::SequencedExecutor{}, std::move(*request));
	REQUIRE(result);
	REQUIRE(result->numerical);
	CHECK(result->numerical->phases.values().size() == 2);
	REQUIRE(result->analysis.phase_certificate);
	REQUIRE(result->analysis.phase_certificate->has_value());
	CHECK(result->analysis.phase_certificate->value().numerical() ==
	      result->numerical);
	REQUIRE(result->analysis.reflection_certificate);
	REQUIRE(result->analysis.reflection_certificate->has_value());
	CHECK(result->analysis.reflection_certificate->value().numerical() ==
	      result->numerical);
	CHECK(result->analysis.reflection_certificate->value()
	          .target()
	          .coeffs_dense() ==
	      result->analysis.phase_certificate->value().target().coeffs_dense());
	REQUIRE(result->analysis.fast_diagnostic);
	REQUIRE_FALSE(result->analysis.fast_diagnostic->has_value());
	auto const& failure = result->analysis.fast_diagnostic->error();
	CHECK(failure.location.stage == PipelineStage::reconstruction);
	CHECK(failure.code == PipelineFailureCode::resource_limit);
	REQUIRE(std::holds_alternative<qsp_tools::nlft::Error>(failure.cause));
	CHECK(std::get<qsp_tools::nlft::Error>(failure.cause) ==
	      qsp_tools::nlft::Error::ResourceLimit);
	auto const numerical = result->numerical;
	auto accepted = require_certified(
			std::move(*result), PhaseRequirements<Real>{.max_response_error = 1e-8});
	REQUIRE(accepted);
	CHECK(accepted->result.numerical == numerical);
	REQUIRE(accepted->result.retained->phase_certificate);
	CHECK(accepted->result.retained->phase_certificate->has_value());
}
}  // namespace

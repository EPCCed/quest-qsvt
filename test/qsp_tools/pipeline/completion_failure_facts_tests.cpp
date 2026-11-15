#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <variant>

namespace {
using namespace qsp_pipeline_test;
using namespace qsp_tools::solvers;

TEST_CASE("Completion grid failure publishes compact facts without history",
          "[unit][qsp][pipeline][completion-facts][phase][sequenced]") {
	auto options = Options{};
	options.retention.max_bytes = 0;
	options.completion.max_grid_size = 1;
	auto request = make_polynomial_phase_request(
			Polynomial{{Scalar{}, Scalar{0.25, 0.0}}, 0}, options);
	REQUIRE(request);
	auto result =
			run_qsp(qsp_tools::execution::SequencedExecutor{}, std::move(*request));
	REQUIRE_FALSE(result);
	CHECK(result.error().location().stage == PipelineStage::completion);
	CHECK(result.error().code() == PipelineFailureCode::resource_limit);
	auto const* failure =
			std::get_if<PipelineCompletionFailure<Real>>(&result.error().cause());
	REQUIRE(failure);
	CHECK(failure->cause == qsp_tools::weiss::Error::GridLimit);
	REQUIRE(failure->facts.resource);
	CHECK(failure->facts.resource->kind ==
	      qsp_tools::weiss::CompletionResourceKind::grid_size);
	CHECK(failure->facts.resource->requested == 4);
	CHECK(failure->facts.resource->available == 1);
	CHECK_FALSE(failure->facts.residual_upper_bound);
	CHECK_FALSE(failure->facts.completed_iteration);
	CHECK_FALSE(failure->facts.completed_grid_size);
	CHECK(failure->facts.charged_logical_work == 0);
	if (auto const& evidence = result.error().available_evidence()) {
		CHECK_FALSE(evidence->completion);
		CHECK_FALSE(evidence->normalized_target);
		CHECK_FALSE(evidence->reflection_coefficients);
	}
}
}  // namespace

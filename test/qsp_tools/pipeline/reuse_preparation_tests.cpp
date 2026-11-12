#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>

using namespace qsp_tools;
using namespace qsp_tools::solvers;
using qsp_pipeline_test::Options;
using qsp_pipeline_test::Scalar;

TEST_CASE("Reuse prospectively admits its actual dense execution copy",
          "[unit][qsp][pipeline][reuse-preparation]") {
	auto request = make_polynomial_control_request(
			polynomial::Laurent<Scalar>{{Scalar{0.25, 0.0}}, 32});
	REQUIRE(request);
	auto admitted =
			admit_qsp(execution::SequencedExecutor{}, std::move(*request));
	REQUIRE(admitted);
	REQUIRE(admitted->polynomial().size() == 33);
	struct Limit {
		std::size_t PipelinePreparationOptions::* member;
		std::size_t required;
		PipelineInfrastructureFailureKind kind;
	};
	// Reuse copies 33 complex coefficients, without conversion or norm work.
	auto const limits =
			std::array{Limit{&PipelinePreparationOptions::max_coefficients, 33,
			                 PipelineInfrastructureFailureKind::coefficient_limit},
			           Limit{&PipelinePreparationOptions::max_workspace_bytes,
			                 33 * sizeof(Scalar),
			                 PipelineInfrastructureFailureKind::workspace_limit},
			           Limit{&PipelinePreparationOptions::max_work, 33,
			                 PipelineInfrastructureFailureKind::work_limit}};
	for (auto const& limit : limits) {
		DYNAMIC_SECTION("resource kind " << static_cast<int>(limit.kind)) {
			auto options = Options{};
			options.retention.source = true;
			options.retention.normalized_target = true;
			options.completion.max_grid_size = 1;
			options.preparation.*limit.member = limit.required - 1;
			auto reuse = make_admitted_control_request(*admitted, options);
			REQUIRE(reuse);
			auto result = run_qsp(execution::SequencedExecutor{}, std::move(*reuse));
			REQUIRE_FALSE(result);
			CHECK(result.error().location().stage == PipelineStage::preparation);
			CHECK(result.error().code() == PipelineFailureCode::resource_limit);
			auto const* cause =
					std::get_if<PipelineInfrastructureFailure>(&result.error().cause());
			REQUIRE(cause);
			CHECK(cause->kind == limit.kind);
			CHECK(cause->requested == limit.required);
			CHECK(cause->available == limit.required - 1);
			auto const& evidence = result.error().available_evidence();
			REQUIRE(evidence);
			REQUIRE(evidence->source);
			REQUIRE(evidence->normalized_target);
			CHECK(evidence->normalized_target.get() == &admitted->polynomial());
			options.preparation.*limit.member = limit.required;
			auto exact = make_admitted_control_request(*admitted, options);
			REQUIRE(exact);
			auto next = run_qsp(execution::SequencedExecutor{}, std::move(*exact));
			REQUIRE_FALSE(next);
			CHECK(next.error().location().stage == PipelineStage::completion);
			CHECK(std::get<weiss::Error>(next.error().cause()) ==
			      weiss::Error::GridLimit);
		}
	}
}

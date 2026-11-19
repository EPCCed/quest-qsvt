#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

namespace {
using namespace qsp_pipeline_test;
using namespace qsp_tools::solvers;
namespace graph = qsp_tools::detail::graph_execution;

TEST_CASE("Exceptional roots preserve numerical success and completed analysis",
          "[unit][qsp][pipeline][numerical-root][phase][sequenced]") {
	auto options = Options{};
	options.retention.max_bytes = 0;
	options.analysis.phase_certificate = true;
	SECTION("selected analysis retains its completed certificate") {}
	SECTION("unselected analysis remains absent after a root failure") {
		options.analysis.phase_certificate = false;
	}
	auto const selected = options.analysis.phase_certificate;
	auto request = make_polynomial_phase_request(
			Polynomial{{Scalar{}, Scalar{0.25, 0.0}}, 0}, options);
	REQUIRE(request);
	auto context = graph::make_graph_context(
			qsp_tools::execution::SequencedExecutor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0xa82U}});
	REQUIRE(context);
	auto seal = detail::make_pipeline_root_seal<Real>(
			*context, {graph::StageId::validation, 0});
	using Request = std::remove_cvref_t<decltype(*request)>;
	auto root = detail::PipelineBuilder<Request>::submit(
			*context, std::move(*request), seal.state->evidence);
	auto const location =
			PipelineFailureLocation{.stage = detail::pipeline_stage(root.node.stage),
			                        .index = root.node.index};
	auto original =
			std::make_shared<std::shared_ptr<NumericalPhaseResult<Real> const>>();
	root.task = std::move(root.task).then(
			hpx::launch::sync,
			[original](auto completed)
					-> graph::NodeResult<PhaseSynthesisResult<Real>,
					                     detail::PipelineStageFailure<Real>> {
				auto result = completed.get();
				if (result)
					*original = result->numerical;
				throw std::bad_alloc{};
			});
	detail::bind_pipeline_root(std::move(root), seal.state, seal.construction);
	auto result = seal.public_result.get();
	REQUIRE(*original);
	REQUIRE(result);
	CHECK(result->numerical == *original);
	CHECK(result->numerical->phases.values().size() == 2);
	if (selected) {
		REQUIRE(result->analysis.phase_certificate);
		REQUIRE(result->analysis.phase_certificate->has_value());
		CHECK(result->analysis.phase_certificate->value().numerical() == *original);
	} else {
		CHECK_FALSE(result->analysis.phase_certificate);
	}
	REQUIRE(result->execution_failure);
	CHECK(result->execution_failure->location == location);
	CHECK(result->execution_failure->code ==
	      PipelineFailureCode::resource_limit);
	CHECK(std::get<PipelineInfrastructureFailure>(
						result->execution_failure->cause)
	          .kind == PipelineInfrastructureFailureKind::allocation_failure);
	REQUIRE(result->retained);
	CHECK(result->retained->numerical_phases == *original);
	if (selected) {
		REQUIRE(result->retained->phase_certificate);
		CHECK(result->retained->phase_certificate->has_value());
	} else {
		CHECK_FALSE(result->retained->phase_certificate);
	}
	CHECK_FALSE(result->retained->source);
	CHECK_FALSE(result->retained->completion);
}
}  // namespace

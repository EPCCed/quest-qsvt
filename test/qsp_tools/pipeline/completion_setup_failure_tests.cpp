#include "late_inverse_test_support.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <memory>
#include <utility>
#include <variant>

namespace {

using namespace qsp_pipeline_test;
using namespace qsp_tools::solvers;
namespace graph = qsp_tools::detail::graph_execution;
using Failure = detail::PipelineStageFailure<Real>;
using Report = PhaseSynthesisResult<Real>;

struct RejectedCompletionStateAllocation final {
	template <typename Value, typename... Arguments>
	auto operator()(Arguments&&...) const -> std::shared_ptr<Value> {
		throw std::bad_alloc{};
	}
};

TEST_CASE(
		"Completion graph setup failure preserves previously committed artifacts",
		"[unit][qsp][pipeline][evidence][inverse-late][completion-setup]") {
	auto const controls = GENERATE(false, true);
	auto const scheduled = GENERATE(false, true);
	CAPTURE(controls, scheduled);
	with_executor(scheduled, [&](auto executor) {
		auto input = completed_input(1, controls);
		auto prepared = std::move(input->prepared);
		auto retained = prepared.retention.evidence;
		retained->completion.reset();
		retained->admitted_gap_lower_bound.reset();
		auto context = graph::make_graph_context(
				executor, graph::GraphDescriptor{.graph_id = graph::GraphId{0x1a7e7U}});
		REQUIRE(context);
		auto const node =
				graph::NodeId{.stage = graph::StageId::completion, .index = 0};
		auto seal = detail::make_pipeline_root_seal<Real>(*context, node);
		seal.state->evidence->latest = retained;
		prepared.retention.publication = seal.state->evidence;
		auto attachment =
				detail::completion_attachment_node<Real>(prepared.options.completion);
		REQUIRE(attachment);
		auto completion = graph::dataflow_subgraph(
				*context, node, graph::SemanticNode::weiss_certify,
				graph::IndexedNodeTask<detail::PreparedPipelineTarget<Real>, Failure>{
						{.stage = graph::StageId::normalization, .index = 0},
						hpx::make_ready_future(
								graph::NodeResult<detail::PreparedPipelineTarget<Real>,
								                  Failure>{std::move(prepared)})},
				[context = *context, attachment = *attachment](auto&& value) {
					return detail::submit_completion_graph(
										 context, std::move(value), attachment,
										 RejectedCompletionStateAllocation{})
					    .task;
				});
		auto const report_node =
				graph::NodeId{.stage = graph::StageId::report_seal, .index = 0};
		auto report = graph::dataflow_leaf(
				*context, report_node, graph::SemanticNode::report_seal, 0,
				graph::IndexedNodeTask<std::shared_ptr<detail::ReflectionInput<Real>>,
				                       Failure>{*attachment, std::move(completion)},
				[](auto&&) -> std::expected<Report, Failure> {
					return std::unexpected(detail::map_nlft_failure<Real>(
							qsp_tools::nlft::Error::InvalidInput));
				});
		detail::bind_pipeline_root<Real>({report_node, std::move(report)}, seal.state,
		                                 seal.construction);
		auto result = seal.public_result.get();
		REQUIRE_FALSE(result);
		CHECK(result.error().location() ==
		      PipelineFailureLocation{.stage = PipelineStage::completion,
		                              .index = 0});
		CHECK(result.error().code() == PipelineFailureCode::resource_limit);
		CHECK(
				std::get<PipelineInfrastructureFailure>(result.error().cause()).kind ==
				PipelineInfrastructureFailureKind::allocation_failure);
		auto const& evidence = result.error().available_evidence();
		REQUIRE(evidence);
		CHECK(evidence->source == retained->source);
		CHECK(evidence->normalized_target == retained->normalized_target);
		CHECK_FALSE(evidence->completion);
		CHECK_FALSE(evidence->admitted_gap_lower_bound);
		CHECK_FALSE(evidence->nlft);
	});
}

TEST_CASE(
		"Exceptional pipeline roots obtain evidence from the request producer "
		"chain",
		"[unit][qsp][pipeline][evidence][inverse-late][root-ownership]") {
	auto const controls = GENERATE(false, true);
	auto check = []<PipelineRoute Route>() {
		using RouteReport = PipelineSynthesisValue<Real, Route>;
		auto context = graph::make_graph_context(
				hpx::execution::sequenced_executor{},
				graph::GraphDescriptor{.graph_id = graph::GraphId{0x1a7e8U}});
		REQUIRE(context);
		auto seal = detail::make_pipeline_root_seal<Real, RouteReport>(
				*context, {.stage = graph::StageId::validation, .index = 0});
		auto root = submit_plan_rejection<Route>(*context, seal.state->evidence);
		auto const location =
				PipelineFailureLocation{.stage = detail::pipeline_stage(root.node.stage),
				                        .index = root.node.index};
		root.task = std::move(root.task).then(
				hpx::launch::sync,
				[](auto completed) -> graph::NodeResult<RouteReport, Failure> {
					static_cast<void>(completed.get());
					throw std::bad_alloc{};
				});
		detail::bind_pipeline_root(std::move(root), seal.state, seal.construction);
		auto result = seal.public_result.get();
		REQUIRE_FALSE(result);
		CHECK(result.error().location() == location);
		CHECK(result.error().code() == PipelineFailureCode::resource_limit);
		CHECK(std::get<PipelineInfrastructureFailure>(result.error().cause()).kind ==
		      PipelineInfrastructureFailureKind::allocation_failure);
		auto const& evidence = result.error().available_evidence();
		REQUIRE(evidence);
		REQUIRE(evidence->source);
		REQUIRE(evidence->normalized_target);
		REQUIRE(evidence->completion);
		auto const& source =
				std::get<PolynomialSourceSnapshot<Real>>(*evidence->source);
		CHECK(source.coefficients.size() == 2);
		CHECK(source.coefficients(1) == Scalar{0.25, 0.0});
		CHECK(evidence->normalized_target->at(0) ==
		      (Route == PipelineRoute::controls ? Scalar{} : Scalar{0.125, 0.0}));
		CHECK(evidence->normalized_target->at(1) ==
		      (Route == PipelineRoute::controls ? Scalar{0.25, 0.0}
		                                       : Scalar{0.125, 0.0}));
		CHECK(evidence->admitted_gap_lower_bound ==
		      evidence->completion->admission().gap_lower_bound());
		CHECK_FALSE(evidence->nlft);
	};
	if (controls)
		check.template operator()<PipelineRoute::controls>();
	else
		check.template operator()<PipelineRoute::phases>();
}

TEST_CASE("Root fallback preserves a richer existing failure envelope",
          "[unit][qsp][pipeline][evidence][inverse-late][root-ownership]") {
	auto input = completed_input();
	auto const richer = input->prepared.retention.evidence;
	auto earlier = std::make_shared<PipelinePartialEvidence<Real>>(*richer);
	earlier->completion.reset();
	earlier->admitted_gap_lower_bound.reset();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0x1a7e9U}});
	REQUIRE(context);
	auto const node =
			graph::NodeId{.stage = graph::StageId::inverse_nlft, .index = 19};
	auto seal = detail::make_pipeline_root_seal<Real>(*context, node);
	seal.state->evidence->latest = std::move(earlier);
	auto failure =
			detail::map_nlft_failure<Real>(qsp_tools::nlft::Error::MultiplyFailed);
	failure.evidence = richer;
	detail::bind_pipeline_root(
			detail::body_failure_task<Report>(node, std::move(failure)), seal.state,
			seal.construction);
	auto result = seal.public_result.get();
	REQUIRE_FALSE(result);
	CHECK(result.error().available_evidence() == richer);
	CHECK(result.error().available_evidence()->completion);
	CHECK(result.error().location() ==
	      PipelineFailureLocation{.stage = PipelineStage::inverse_nlft,
	                              .index = 19});
	CHECK(std::get<qsp_tools::nlft::Error>(result.error().cause()) ==
	      qsp_tools::nlft::Error::MultiplyFailed);
}

}  // namespace

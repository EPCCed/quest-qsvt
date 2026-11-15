#pragma once

#include "late_inverse_test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <expected>
#include <memory>
#include <new>
#include <utility>
#include <variant>

namespace qsp_pipeline_test {

template <qsp_tools::solvers::PipelineRoute Route, typename Executor>
auto check_analysis_planner_failure(Executor executor) -> void {
	using namespace qsp_tools::solvers;
	namespace graph = qsp_tools::detail::graph_execution;
	using Value = PipelineSynthesisValue<Real, Route>;
	using State = detail::PipelineNumericalState<Real, Route>;
	using Failure = detail::PipelineStageFailure<Real>;

	auto initial_options = Options{};
	initial_options.retention.admitted_target = true;
	auto request = [&] {
		if constexpr (Route == PipelineRoute::phases)
			return make_polynomial_phase_request(
					Polynomial{{Scalar{}, Scalar{0.25, 0.0}}, 0}, initial_options);
		else
			return make_polynomial_control_request(
					Polynomial{{Scalar{0.125, 0.0}, Scalar{0.0625, 0.0}}, 0},
					initial_options);
	}();
	REQUIRE(request);
	auto numerical = run_qsp(executor, std::move(*request));
	REQUIRE(numerical);
	REQUIRE(numerical->numerical);
	REQUIRE(numerical->retained);
	REQUIRE(numerical->retained->admitted_target);
	auto const original = numerical->numerical;

	auto selected = true;
	SECTION("Selected analysis remains requested when its planner fails") {}
	SECTION("Unselected analysis remains absent when the planner fails") {
		selected = false;
	}
	auto options = Options{};
	options.retention.max_bytes = 0;
	if constexpr (Route == PipelineRoute::phases)
		options.analysis.phase_certificate = selected;
	else
		options.analysis.reflection_certificate = selected;

	auto context = graph::make_graph_context(
			executor, graph::GraphDescriptor{.graph_id = graph::GraphId{0xa83U}});
	REQUIRE(context);
	auto const planner_node =
			graph::NodeId{.stage = graph::StageId::reconstruction, .index = 2};
	auto const location =
			PipelineFailureLocation{PipelineStage::reconstruction, 2};
	auto seal =
			detail::make_pipeline_root_seal<Real, Value>(*context, planner_node);
	// Exercise ordinary admitted preparation with selected options. The fixture
	// reuses a real completed numerical owner; it never fabricates selection or
	// certificate outcomes in the publication state.
	auto prepared = detail::PipelineAdmittedTargetFactory::prepare(
			*numerical->retained->admitted_target, options, seal.state->evidence);
	REQUIRE(prepared);
	auto retained = std::make_shared<PipelinePartialEvidence<Real>>();
	if constexpr (Route == PipelineRoute::phases)
		retained->numerical_phases = original;
	else
		retained->numerical_controls = original;
	prepared->retention.evidence = retained;
	seal.state->evidence->latest = retained;
	auto input = std::make_shared<detail::ReflectionInput<Real>>(
			detail::ReflectionInput<Real>{.prepared = std::move(*prepared)});
	auto data = std::make_shared<detail::ReflectionData<Real>>(
			detail::ReflectionData<Real>{.input = std::move(input)});
	auto state =
			State{.reflection = std::move(data),
			      .value = Value{.numerical = original, .retained = retained}};
	auto planner_calls = std::make_shared<std::atomic_size_t>();
	auto held_activity = context->begin_activity();
	auto analyzed = graph::dataflow_subgraph(
			*context, planner_node, graph::SemanticNode::reconstruction_join,
			graph::IndexedNodeTask<State, Failure>{
					{.stage = graph::StageId::lowering, .index = 0},
					hpx::make_ready_future(
							graph::NodeResult<State, Failure>{std::move(state)})},
			[planner_calls](State&&) -> graph::NodeTask<State, Failure> {
				++*planner_calls;
				throw std::bad_alloc{};
			});
	auto const report_node =
			graph::NodeId{.stage = graph::StageId::report_seal, .index = 0};
	auto report = graph::dataflow_leaf(
			*context, report_node, graph::SemanticNode::report_seal, 0,
			graph::IndexedNodeTask<State, Failure>{planner_node, std::move(analyzed)},
			[](State&& completed) -> std::expected<Value, Failure> {
				return std::move(completed.value);
			});
	// Wait only for the bounded planner/report chain, not the public root: the
	// deliberately held activity must still keep that root unpublished.
	report.wait();
	CHECK(planner_calls->load() == 1U);
	detail::bind_pipeline_root(
			detail::PipelineNodeTask<Real, Value>{report_node, std::move(report)},
			seal.state, seal.construction);
	CHECK_FALSE(seal.public_result.is_ready());
	held_activity.complete();
	auto result = seal.public_result.get();
	REQUIRE(result);
	CHECK(result->numerical == original);
	REQUIRE(result->retained);
	CHECK(result->retained == retained);
	CHECK_FALSE(result->retained->source);
	CHECK_FALSE(result->retained->completion);
	// This regression uses the currently implemented location; the independent
	// root API migration moves this fact onto result.execution_failure.
	REQUIRE(result->analysis.execution_failure);
	CHECK(result->analysis.execution_failure->location == location);
	CHECK(result->analysis.execution_failure->code ==
	      PipelineFailureCode::resource_limit);
	CHECK(std::get<PipelineInfrastructureFailure>(
						result->analysis.execution_failure->cause)
	          .kind == PipelineInfrastructureFailureKind::allocation_failure);
	auto const& outcome = [&]() -> auto const& {
		if constexpr (Route == PipelineRoute::phases)
			return result->analysis.phase_certificate;
		else
			return result->analysis.reflection_certificate;
	}();
	if (selected) {
		CHECK(outcome.has_value());
		if (outcome) {
			REQUIRE_FALSE(outcome->has_value());
			CHECK(outcome->error().location == location);
			CHECK(outcome->error().code == PipelineFailureCode::resource_limit);
			CHECK(std::get<PipelineInfrastructureFailure>(outcome->error().cause)
			          .kind == PipelineInfrastructureFailureKind::allocation_failure);
		}
	} else {
		CHECK_FALSE(outcome);
	}
	auto accepted = require_certified(*result);
	REQUIRE_FALSE(accepted);
	CHECK(accepted.error().reason ==
	      (selected ? CertifiedAcceptanceFailure::analysis_unavailable
	                : CertifiedAcceptanceFailure::analysis_unrequested));
	CHECK(accepted.error().result.numerical == original);
}

}  // namespace qsp_pipeline_test

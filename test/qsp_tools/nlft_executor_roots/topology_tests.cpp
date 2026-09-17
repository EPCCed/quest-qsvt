#include "test_support.hpp"

#include <hpx/modules/executors.hpp>

#include <array>
#include <cstddef>
#include <iterator>
#include <limits>
#include <memory>
#include <ranges>
#include <utility>
#include <vector>

namespace graph = qsp_tools::detail::graph_execution;
namespace nlft = qsp_tools::nlft;
namespace nlft_detail = qsp_tools::nlft::details;
namespace nlft_graph = qsp_tools::nlft::details::nlft_graph_implementation;

namespace {

using nlft_executor_root_test::ObserverState;
using nlft_executor_root_test::RecordingObserver;
using nlft_executor_root_test::Scalar;
using nlft_executor_root_test::canonical_dependencies;
using nlft_executor_root_test::event_position;
using nlft_executor_root_test::input;
using nlft_executor_root_test::snapshot;

}  // namespace

TEST_CASE("NLFT plan index derives nested full-inverse endpoints",
          "[unit][nlft][graph][plan][endpoint]") {
	constexpr auto count = std::size_t{8106};
	auto const plan = nlft_detail::make_inverse_plan(
			count, -static_cast<int>(count - 1U), 0, sizeof(Scalar));
	REQUIRE(plan.has_value());
	auto const index = nlft_graph::PlanNodeIndex::create(plan->nodes());

	auto const root = index.full_inverse_endpoints(0, count);
	REQUIRE(root.has_value());
	CHECK(root->entry->ordinal == 0);
	CHECK(root->entry->kind == nlft_detail::NodeKind::InverseSerial);
	CHECK(root->terminal->kind == nlft_detail::NodeKind::InverseOutput);
	CHECK(root->terminal->coefficients ==
	      nlft_detail::CoefficientRange{.begin = 0, .count = count});

	auto const upper_count = count - count / 2U;
	auto const lower = index.full_inverse_endpoints(upper_count, count / 2U);
	REQUIRE(lower.has_value());
	CHECK(lower->entry->coefficients.begin == upper_count);
	CHECK(lower->terminal->kind == nlft_detail::NodeKind::InverseOutput);
	CHECK(
			lower->terminal->coefficients ==
			nlft_detail::CoefficientRange{.begin = upper_count, .count = count / 2U});
}

TEST_CASE("Forward NLFT wires fork join merge and releases bounded workspace",
          "[unit][nlft][graph][topology][workspace][forward]") {
	constexpr auto count = std::size_t{2049};
	constexpr auto node_base = std::size_t{4096};
	auto plan = nlft_detail::make_forward_plan(count, 0, sizeof(Scalar));
	REQUIRE(plan.has_value());
	auto placement = nlft_graph::PlanNodePlacement::create(
			*plan, graph::StageId::reconstruction, node_base);
	REQUIRE(placement.has_value());
	auto const placed_node = [](std::size_t ordinal) {
		return graph::NodeId{.stage = graph::StageId::reconstruction,
		                     .index = node_base + ordinal};
	};
	auto state = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::RootDescriptor{.domain = 0x465744U, .instance = count}, 1, 1,
			graph::GraphOptions{.transient_workspace_capacity = 0},
			RecordingObserver{state});
	REQUIRE(context.has_value());

	auto submitted = nlft_graph::submit_forward_graph(
			*context, std::move(*plan), input(count), 0, *placement);
	REQUIRE(submitted.has_value());
	auto completed =
			nlft_graph::project_graph_root(*context, std::move(submitted->root));
	REQUIRE(completed.get().has_value());

	auto const events = snapshot(state);
	auto const left_finish =
			event_position(events, graph::GraphEventKind::task_finish, placed_node(0),
			               graph::SemanticNode::nlft_forward);
	auto const right_finish =
			event_position(events, graph::GraphEventKind::task_finish, placed_node(1),
			               graph::SemanticNode::nlft_forward);
	auto const join_start =
			event_position(events, graph::GraphEventKind::task_start, placed_node(2),
			               graph::SemanticNode::nlft_forward_join);
	auto const join_finish =
			event_position(events, graph::GraphEventKind::task_finish, placed_node(2),
			               graph::SemanticNode::nlft_forward_join);
	auto const merge_start =
			event_position(events, graph::GraphEventKind::task_start, placed_node(3),
			               graph::SemanticNode::nlft_forward);
	REQUIRE(left_finish.has_value());
	REQUIRE(right_finish.has_value());
	REQUIRE(join_start.has_value());
	REQUIRE(join_finish.has_value());
	REQUIRE(merge_start.has_value());
	CHECK(*left_finish < *join_start);
	CHECK(*right_finish < *join_start);
	CHECK(*join_finish < *merge_start);

	auto const edge_count = [&events](auto const subject, auto const peer) {
		return std::ranges::count_if(events, [subject, peer](auto const& event) {
			return event.kind == graph::GraphEventKind::edge &&
			       event.subject == subject && event.peer == peer;
		});
	};
	CHECK(edge_count(placed_node(2), placed_node(0)) == 1);
	CHECK(edge_count(placed_node(2), placed_node(1)) == 1);
	CHECK(edge_count(placed_node(3), placed_node(2)) == 1);

	auto const telemetry = submitted->workspace->telemetry();
	CHECK(telemetry.resident_coefficients_bytes == 0);
	CHECK(telemetry.resident_coefficients_high_water_bytes > 0);
	CHECK(telemetry.active_coefficient_leases == 0);
	CHECK(telemetry.active_leases == 0);
	CHECK(telemetry.leased_physical_bytes == 0);
	CHECK(telemetry.pending_requests == 0);
	CHECK(telemetry.known_high_water_bytes > 0);
	CHECK(telemetry.known_high_water_bytes <=
	      submitted->plan.requested_workspace_bytes());
	CHECK(telemetry.known_resident_bytes <=
	      submitted->plan.admitted_workspace_bytes());
	CHECK(submitted->plan.requested_workspace_bytes() <=
	      24U * count * sizeof(Scalar));
}

TEST_CASE("NLFT plan node placement is checked and separates graph stages",
          "[unit][nlft][graph][topology][placement]") {
	constexpr auto count = std::size_t{2049};
	auto const plan = nlft_detail::make_forward_plan(count, 0, sizeof(Scalar));
	REQUIRE(plan.has_value());
	REQUIRE_FALSE(plan->nodes().empty());

	auto const inverse = nlft_graph::PlanNodePlacement::create(
			*plan, graph::StageId::inverse_nlft, 0);
	auto const reconstruction = nlft_graph::PlanNodePlacement::create(
			*plan, graph::StageId::reconstruction, 0);
	REQUIRE(inverse.has_value());
	REQUIRE(reconstruction.has_value());
	CHECK(nlft_graph::node_id(plan->nodes().front(), *inverse) !=
	      nlft_graph::node_id(plan->nodes().front(), *reconstruction));

	auto const overflow = nlft_graph::PlanNodePlacement::create(
			*plan, graph::StageId::reconstruction,
			std::numeric_limits<std::size_t>::max());
	REQUIRE_FALSE(overflow.has_value());
	CHECK(overflow.error() == nlft::Error::ResourceLimit);
}

TEST_CASE("Inverse NLFT executes Algorithm 1 edges in strict order",
          "[unit][nlft][graph][topology][workspace][inverse]") {
	constexpr auto count = std::size_t{2049};
	constexpr auto node_base = std::size_t{8192};
	auto const forward = nlft::forward_transform(input(count));
	REQUIRE(forward.has_value());
	auto plan = nlft_detail::make_inverse_plan(
			count, forward->a.offset(), forward->b.offset(), sizeof(Scalar));
	REQUIRE(plan.has_value());
	auto placement = nlft_graph::PlanNodePlacement::create(
			*plan, graph::StageId::inverse_nlft, node_base);
	REQUIRE(placement.has_value());
	auto const placed_node = [](std::size_t ordinal) {
		return graph::NodeId{.stage = graph::StageId::inverse_nlft,
		                     .index = node_base + ordinal};
	};
	auto state = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::RootDescriptor{.domain = 0x494e56U, .instance = count}, 1, 1,
			graph::GraphOptions{.transient_workspace_capacity = 0},
			RecordingObserver{state});
	REQUIRE(context.has_value());

	auto submitted = nlft_graph::submit_inverse_graph(
			*context, std::move(*plan),
			qsp_tools::polynomial::Laurent<Scalar>{forward->a},
			qsp_tools::polynomial::Laurent<Scalar>{forward->b}, false, *placement);
	REQUIRE(submitted.has_value());
	REQUIRE(submitted->plan.nodes().size() == 5);
	auto const terminal = placed_node(submitted->plan.nodes().back().ordinal);
	CHECK(submitted->root.node == terminal);
	auto completed = nlft_graph::project_inverse_root(
			*context, std::move(submitted->root),
			std::move(submitted->reflection_coefficients));
	REQUIRE(completed.get().has_value());

	auto const events = snapshot(state);
	constexpr auto semantics =
			std::array{graph::SemanticNode::nlft_inverse_upper,
	               graph::SemanticNode::nlft_inverse_midpoint,
	               graph::SemanticNode::nlft_inverse_lower,
	               graph::SemanticNode::nlft_inverse_lower,
	               graph::SemanticNode::nlft_inverse_output};
	for (auto const dependency : submitted->plan.dependencies()) {
		CAPTURE(dependency.predecessor, dependency.successor);
		auto const predecessor_finish = event_position(
				events, graph::GraphEventKind::task_finish,
				placed_node(dependency.predecessor), semantics[dependency.predecessor]);
		auto const successor_start = event_position(
				events, graph::GraphEventKind::task_start,
				placed_node(dependency.successor), semantics[dependency.successor]);
		REQUIRE(predecessor_finish.has_value());
		REQUIRE(successor_start.has_value());
		CHECK(*predecessor_finish < *successor_start);
	}

	auto inverse_edges =
			events | std::views::filter([](auto const& event) {
				return event.kind == graph::GraphEventKind::edge &&
		           event.subject.stage == graph::StageId::inverse_nlft;
			});
	auto observed_dependencies = std::vector<nlft_detail::Dependency>{};
	std::ranges::transform(inverse_edges,
	                       std::back_inserter(observed_dependencies),
	                       [](auto const& event) {
											 return nlft_detail::Dependency{
													 .predecessor = event.peer.index - node_base,
													 .successor = event.subject.index - node_base};
										 });
	CHECK(canonical_dependencies(std::move(observed_dependencies)) ==
	      canonical_dependencies(std::vector<nlft_detail::Dependency>{
					submitted->plan.dependencies().begin(),
					submitted->plan.dependencies().end()}));
	CHECK(std::ranges::none_of(events, [](auto const& event) {
		return event.subject.stage == graph::StageId::preparation &&
		       (event.semantic == graph::SemanticNode::nlft_inverse_upper ||
		        event.semantic == graph::SemanticNode::nlft_inverse_midpoint ||
		        event.semantic == graph::SemanticNode::nlft_inverse_lower ||
		        event.semantic == graph::SemanticNode::nlft_inverse_output);
	}));
	auto const graph_finish = std::ranges::find_if(events, [](auto const& event) {
		return event.kind == graph::GraphEventKind::graph_finish;
	});
	REQUIRE(graph_finish != events.end());
	CHECK(graph_finish->subject == terminal);

	auto const telemetry = submitted->workspace->telemetry();
	CHECK(telemetry.resident_coefficients_bytes == 0);
	CHECK(telemetry.resident_coefficients_high_water_bytes > 0);
	CHECK(telemetry.active_coefficient_leases == 0);
	CHECK(telemetry.active_leases == 0);
	CHECK(telemetry.leased_physical_bytes == 0);
	CHECK(telemetry.pending_requests == 0);
	CHECK(telemetry.known_high_water_bytes > 0);
	CHECK(telemetry.known_high_water_bytes <=
	      submitted->plan.requested_workspace_bytes());
	CHECK(telemetry.known_resident_bytes <=
	      submitted->plan.admitted_workspace_bytes());
	CHECK(submitted->plan.requested_workspace_bytes() <=
	      36U * count * sizeof(Scalar));
}

TEST_CASE("Gamma execution omits only root Eq 40 and preserves reflection data",
          "[unit][nlft][graph][gamma][topology][workspace]") {
	constexpr auto count = std::size_t{4098};
	constexpr auto child_count = std::size_t{2049};
	auto const forward = nlft::forward_transform(input(count));
	REQUIRE(forward.has_value());
	auto const full = nlft::inverse_transform(forward->a, forward->b);
	REQUIRE(full.has_value());
	auto const full_plan = nlft_detail::make_inverse_plan(
			count, forward->a.offset(), forward->b.offset(), sizeof(Scalar));
	auto gamma_plan = nlft_detail::make_gamma_plan(
			count, forward->a.offset(), forward->b.offset(), sizeof(Scalar));
	REQUIRE(full_plan.has_value());
	REQUIRE(gamma_plan.has_value());

	auto const output_count = [](auto const& plan) {
		return std::ranges::count(plan.nodes(),
		                          nlft_detail::NodeKind::InverseOutput,
		                          &nlft_detail::PlanNode::kind);
	};
	CHECK(output_count(*full_plan) == output_count(*gamma_plan) + 1);
	CHECK(std::ranges::none_of(gamma_plan->nodes(), [](auto const& node) {
		return node.kind == nlft_detail::NodeKind::InverseOutput &&
		       node.coefficients == nlft_detail::CoefficientRange{0, count};
	}));
	CHECK(std::ranges::count_if(gamma_plan->nodes(), [](auto const& node) {
					return node.kind == nlft_detail::NodeKind::InverseOutput &&
		             (node.coefficients ==
		                  nlft_detail::CoefficientRange{0, child_count} ||
		              node.coefficients ==
		                  nlft_detail::CoefficientRange{child_count, child_count});
				}) == 2);

	auto const index = nlft_graph::PlanNodeIndex::create(gamma_plan->nodes());
	auto const lower = index.full_inverse_endpoints(child_count, child_count);
	REQUIRE(lower.has_value());
	REQUIRE(lower->terminal->kind == nlft_detail::NodeKind::InverseOutput);
	auto const terminal = nlft_graph::node_id(*lower->terminal);
	auto observations = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::RootDescriptor{.domain = 0x47414dU, .instance = count}, 1, 1,
			graph::GraphOptions{.transient_workspace_capacity = 0},
			RecordingObserver{observations});
	REQUIRE(context.has_value());
	auto submitted = nlft_graph::submit_inverse_graph(
			*context, std::move(*gamma_plan),
			qsp_tools::polynomial::Laurent<Scalar>{forward->a},
			qsp_tools::polynomial::Laurent<Scalar>{forward->b}, true);
	REQUIRE(submitted.has_value());
	CHECK(submitted->root.node == terminal);
	auto actual = nlft_graph::project_inverse_root(
										*context, std::move(submitted->root),
										std::move(submitted->reflection_coefficients))
	                  .get();
	REQUIRE(actual.has_value());
	CHECK(actual->reflection_coefficients == full->reflection_coefficients);

	auto const events = snapshot(observations);
	auto graph_finishes =
			events | std::views::filter([](auto const& event) {
				return event.kind == graph::GraphEventKind::graph_finish;
			});
	REQUIRE(std::ranges::distance(graph_finishes) == 1);
	auto const& graph_finish = *graph_finishes.begin();
	CHECK(graph_finish.subject == terminal);
	CHECK(graph_finish.semantic == graph::SemanticNode::report_seal);
	CHECK(graph_finish.outcome == graph::GraphEventOutcome::success);
	auto const telemetry = submitted->workspace->telemetry();
	CHECK(telemetry.resident_coefficients_bytes == 0);
	CHECK(telemetry.resident_coefficients_high_water_bytes > 0);
	CHECK(telemetry.active_coefficient_leases == 0);
	CHECK(telemetry.active_leases == 0);
	CHECK(telemetry.leased_physical_bytes == 0);
	CHECK(telemetry.pending_requests == 0);
	CHECK(telemetry.known_high_water_bytes > 0);
	CHECK(telemetry.known_high_water_bytes <=
	      submitted->plan.requested_workspace_bytes());
	CHECK(telemetry.known_resident_bytes <=
	      submitted->plan.admitted_workspace_bytes());
	CHECK(context->gate().available() == context->gate().capacity());
}

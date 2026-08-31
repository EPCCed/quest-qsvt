#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <expected>
#include <memory>
#include <ranges>
#include <stdexcept>
#include <utility>
#include <vector>

namespace graph = qsp_tools::detail::graph_execution;

using qsp_graph_test::ObserverState;
using qsp_graph_test::RecordingObserver;
using qsp_graph_test::TestFailure;
using qsp_graph_test::node;
using qsp_graph_test::snapshot;

TEST_CASE("Weighted admission is FIFO and enforces exact capacity",
          "[unit][qsp][graph][gate]") {
	auto gate = graph::AsyncWeightedGate{3};
	auto held = gate.acquire(3).get();
	REQUIRE(held.has_value());
	CHECK(gate.available() == 0);
	CHECK(gate.high_water() == 3);

	auto first = gate.acquire(3);
	auto second = gate.acquire(1);
	auto zero = gate.acquire(0);
	CHECK_FALSE(first.is_ready());
	CHECK_FALSE(second.is_ready());
	REQUIRE(zero.is_ready());
	CHECK(zero.get().has_value());
	held->release();
	REQUIRE(first.is_ready());
	CHECK_FALSE(second.is_ready());
	auto first_lease = first.get();
	REQUIRE(first_lease.has_value());
	first_lease->release();
	REQUIRE(second.is_ready());
	auto second_lease = second.get();
	REQUIRE(second_lease.has_value());
	second_lease->release();
	CHECK(gate.available() == 3);

	auto overweight = gate.acquire(4).get();
	REQUIRE_FALSE(overweight.has_value());
	CHECK(overweight.error().kind ==
	      graph::InfrastructureFailureKind::workspace_limit);
	CHECK(overweight.error().requested == 4);
	CHECK(overweight.error().available == 3);
}

TEST_CASE("Graph activity epochs remain live across parent child handoff",
          "[unit][qsp][graph][activity][lifetime]") {
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0xA471U}});
	REQUIRE(context.has_value());

	auto idle = hpx::shared_future<void>{};
	{
		auto parent = context->begin_activity();
		idle = context->when_idle();
		CHECK_FALSE(idle.is_ready());
		{
			auto child = context->begin_activity();
			parent = std::move(child);
			CHECK_FALSE(idle.is_ready());
		}
		CHECK_FALSE(idle.is_ready());
	}
	REQUIRE(idle.is_ready());
	CHECK_NOTHROW(idle.get());
}

TEST_CASE("Graph activity joins a child discarded by planner failure",
          "[unit][qsp][graph][activity][lifetime][failure]") {
	auto observations = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0xA472U}},
			graph::GraphOptions{.transient_workspace_capacity = 1},
			RecordingObserver{observations});
	REQUIRE(context.has_value());
	auto held = context->gate().acquire(1).get();
	REQUIRE(held.has_value());

	auto predecessor_id = node(graph::StageId::preparation, 20);
	auto planner_id = node(graph::StageId::preparation, 21);
	auto child_id = node(graph::StageId::preparation, 22);
	auto child_ran = false;
	auto predecessor = graph::IndexedNodeTask<int, TestFailure>{
			predecessor_id,
			graph::submit_leaf(
					*context, predecessor_id, graph::SemanticNode::target_prepare, 0,
					[]() noexcept -> std::expected<int, TestFailure> { return 1; })};
	auto planned = graph::dataflow_subgraph(
			*context, planner_id, graph::SemanticNode::target_prepare,
			std::move(predecessor),
			[context = *context, child_id,
	     &child_ran](int&&) -> graph::NodeTask<int, TestFailure> {
				auto child = graph::submit_leaf(
						context, child_id, graph::SemanticNode::target_prepare, 1,
						[&child_ran]() noexcept -> std::expected<int, TestFailure> {
							child_ran = true;
							return 2;
						});
				if (child.valid()) {
					throw std::runtime_error{"planner failed after child submission"};
				}
				return child;
			});
	auto result = planned.get();
	REQUIRE_FALSE(result.has_value());
	REQUIRE(result.error().infrastructure_error() != nullptr);
	CHECK(result.error().node == planner_id);
	auto idle = context->when_idle();
	CHECK_FALSE(idle.is_ready());
	CHECK_FALSE(child_ran);

	held->release();
	REQUIRE(idle.is_ready());
	CHECK_NOTHROW(idle.get());
	CHECK(child_ran);
	auto const events = snapshot(observations);
	CHECK(std::ranges::count_if(events, [&](auto const& event) {
					return event.kind == graph::GraphEventKind::task_finish &&
		             event.subject == child_id &&
		             event.outcome == graph::GraphEventOutcome::success;
				}) == 1);
	CHECK(context->gate().available() == context->gate().capacity());
}

TEST_CASE("Sequenced gate wakeups use a bounded drain stack",
          "[unit][qsp][graph][gate][sequenced]") {
	constexpr auto request_count = std::size_t{16'384};
	auto gate = graph::AsyncWeightedGate{1};
	auto held = gate.acquire(1).get();
	REQUIRE(held.has_value());

	auto completions = std::vector<hpx::future<void>>{};
	completions.reserve(request_count);
	for (auto index = std::size_t{}; index < request_count; ++index) {
		completions.push_back(hpx::dataflow(
				hpx::execution::sequenced_executor{},
				hpx::unwrapping([](auto admitted) { REQUIRE(admitted.has_value()); }),
				gate.acquire(1)));
	}

	held->release();
	for (auto& completion : completions) {
		completion.get();
	}
	CHECK(gate.available() == 1);
}

TEST_CASE("A leaf finishes before its lease admits the next leaf",
          "[unit][qsp][graph][gate][observer]") {
	auto observer_state = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0x0D3E4U}},
			graph::GraphOptions{.transient_workspace_capacity = 1},
			RecordingObserver{observer_state});
	REQUIRE(context.has_value());
	auto held = context->gate().acquire(1).get();
	REQUIRE(held.has_value());

	auto const first_id = node(graph::StageId::norm, 0);
	auto const second_id = node(graph::StageId::norm, 1);
	auto first = graph::submit_leaf(
			*context, first_id, graph::SemanticNode::norm_batch, 1,
			[]() noexcept -> std::expected<int, TestFailure> { return 1; });
	auto second = graph::submit_leaf(
			*context, second_id, graph::SemanticNode::norm_batch, 1,
			[]() noexcept -> std::expected<int, TestFailure> { return 2; });
	CHECK_FALSE(first.is_ready());
	CHECK_FALSE(second.is_ready());

	held->release();
	REQUIRE(first.get() == 1);
	REQUIRE(second.get() == 2);
	auto const events = snapshot(observer_state);
	auto const first_finish =
			std::ranges::find_if(events, [&](auto const& event) {
				return event.kind == graph::GraphEventKind::task_finish &&
		           event.subject == first_id;
			});
	auto const second_start =
			std::ranges::find_if(events, [&](auto const& event) {
				return event.kind == graph::GraphEventKind::task_start &&
		           event.subject == second_id;
			});
	REQUIRE(first_finish != events.end());
	REQUIRE(second_start != events.end());
	CHECK(std::ranges::distance(events.begin(), first_finish) <
	      std::ranges::distance(events.begin(), second_start));
}

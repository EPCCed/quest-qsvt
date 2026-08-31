#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <exception>
#include <expected>
#include <memory>
#include <ranges>
#include <stdexcept>
#include <utility>
#include <vector>

namespace graph = qsp_tools::detail::graph_execution;

using qsp_graph_test::node;
using qsp_graph_test::ObserverState;
using qsp_graph_test::RecordingObserver;
using qsp_graph_test::snapshot;
using qsp_graph_test::TestFailure;

struct OverloadedCompletionMetrics final {
	[[nodiscard]] auto operator()(std::expected<int, TestFailure> const&)
			const noexcept -> graph::GraphEventMetrics {
		return {.logical_work = 4,
		        .resource_bytes = 999,
		        .has_logical_work = true,
		        .has_resource_bytes = true};
	}

	[[nodiscard]] auto operator()(std::expected<int, TestFailure>&) const noexcept
			-> graph::GraphEventMetrics {
		return {.logical_work = 99, .has_logical_work = true};
	}
};

static_assert(graph::implementation::CompletionMetricsProjection<
							OverloadedCompletionMetrics,
							std::expected<int, TestFailure>>);

TEST_CASE("Indexed joins wait for every sibling and choose the lowest node",
          "[unit][qsp][graph][join][determinism]") {
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0xD371U}});
	REQUIRE(context.has_value());

	auto low = hpx::promise<graph::NodeResult<int, TestFailure>>{};
	auto high = hpx::promise<graph::NodeResult<int, TestFailure>>{};
	auto success = hpx::promise<graph::NodeResult<int, TestFailure>>{};
	auto const low_id = node(graph::StageId::completion, 1);
	auto const success_id = node(graph::StageId::completion, 3);
	auto const high_id = node(graph::StageId::completion, 5);
	auto tasks = std::vector<graph::IndexedNodeTask<int, TestFailure>>{};
	tasks.emplace_back(high_id, high.get_future());
	tasks.emplace_back(low_id, low.get_future());
	tasks.emplace_back(success_id, success.get_future());
	auto joined = graph::join_indexed(
			*context, node(graph::StageId::completion, 9),
			graph::SemanticNode::weiss_pointwise_join, std::move(tasks));

	high.set_value(std::unexpected(
			graph::IndexedFailure<TestFailure>{high_id, TestFailure::high}));
	CHECK_FALSE(joined.is_ready());
	success.set_value(11);
	CHECK_FALSE(joined.is_ready());
	low.set_value(std::unexpected(
			graph::IndexedFailure<TestFailure>{low_id, TestFailure::low}));
	auto result = joined.get();
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error().node == low_id);
	REQUIRE(result.error().body_error() != nullptr);
	CHECK(*result.error().body_error() == TestFailure::low);
}

TEST_CASE("Dataflow propagates dependencies without submitting failed leaves",
          "[unit][qsp][graph][dataflow]") {
	auto observer_state = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0xDA7AU}}, {},
			RecordingObserver{observer_state});
	REQUIRE(context.has_value());

	auto const source_id = node(graph::StageId::preparation, 0);
	auto const target_id = node(graph::StageId::normalization, 0);
	auto source = graph::submit_leaf(
			*context, source_id, graph::SemanticNode::target_prepare, 0,
			[]() noexcept -> std::expected<int, TestFailure> { return 6; });
	auto target = graph::dataflow_leaf(
			*context, target_id, graph::SemanticNode::support_normalize, 0,
			graph::IndexedNodeTask<int, TestFailure>{source_id, std::move(source)},
			[](int value) noexcept -> std::expected<int, TestFailure> {
				return value * 7;
			});
	REQUIRE(target.get() == 42);

	auto const failed_source_id = node(graph::StageId::preparation, 1);
	auto const skipped_id = node(graph::StageId::normalization, 1);
	auto failed_source = graph::submit_leaf(
			*context, failed_source_id, graph::SemanticNode::target_prepare, 0,
			[]() noexcept -> std::expected<int, TestFailure> {
				return std::unexpected(TestFailure::high);
			});
	auto called = false;
	auto skipped = graph::dataflow_leaf(
			*context, skipped_id, graph::SemanticNode::support_normalize, 0,
			graph::IndexedNodeTask<int, TestFailure>{failed_source_id,
			                                         std::move(failed_source)},
			[&](int) noexcept -> std::expected<int, TestFailure> {
				called = true;
				return 0;
			});
	auto skipped_result = skipped.get();
	REQUIRE_FALSE(skipped_result.has_value());
	CHECK(skipped_result.error().node == failed_source_id);
	CHECK_FALSE(called);

	auto const events = snapshot(observer_state);
	CHECK(std::ranges::count_if(events, [&](auto const& event) {
					return event.kind == graph::GraphEventKind::edge &&
					       event.subject == target_id && event.has_peer &&
					       event.peer == source_id;
				}) == 1);
	CHECK(std::ranges::count_if(events, [&](auto const& event) {
					return event.kind == graph::GraphEventKind::task_submit &&
					       event.subject == skipped_id;
				}) == 0);
	CHECK(std::ranges::count_if(events, [&](auto const& event) {
					return event.kind == graph::GraphEventKind::task_skip &&
					       event.subject == skipped_id && event.has_peer &&
					       event.peer == failed_source_id &&
					       event.outcome == graph::GraphEventOutcome::dependency_failure;
				}) == 1);
}

TEST_CASE("Graph metrics distinguish authoritative zero from unavailable",
          "[unit][qsp][graph][metrics]") {
	auto observer_state = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0xC057U}}, {},
			RecordingObserver{observer_state});
	REQUIRE(context.has_value());

	auto const unavailable_id = node(graph::StageId::validation, 0);
	auto unavailable = graph::submit_leaf(
			*context, unavailable_id, graph::SemanticNode::request_validation,
			graph::GraphEventMetrics{},
			[]() noexcept -> std::expected<int, TestFailure> { return 1; });
	auto const zero_id = node(graph::StageId::validation, 1);
	auto zero = graph::submit_leaf(
			*context, zero_id, graph::SemanticNode::request_validation,
			graph::GraphEventMetrics{.logical_work = 0,
			                         .resource_bytes = 0,
			                         .has_logical_work = true,
			                         .has_resource_bytes = true},
			[]() noexcept -> std::expected<int, TestFailure> { return 2; });
	auto const projected_id = node(graph::StageId::validation, 2);
	auto projected = graph::submit_leaf_with_completion_metrics(
			*context, projected_id, graph::SemanticNode::request_validation,
			graph::transient_resource_metrics(0),
			[](auto const& result) noexcept -> graph::GraphEventMetrics {
				return result ? graph::GraphEventMetrics{.logical_work = 0,
				                                         .has_logical_work = true}
				              : graph::GraphEventMetrics{};
			},
			[]() noexcept -> std::expected<int, TestFailure> { return 3; });

	REQUIRE(unavailable.get() == 1);
	REQUIRE(zero.get() == 2);
	REQUIRE(projected.get() == 3);
	auto const events = snapshot(observer_state);
	auto const lifecycle = [](graph::GraphEvent const& event) {
		return event.kind == graph::GraphEventKind::task_submit ||
		       event.kind == graph::GraphEventKind::task_start ||
		       event.kind == graph::GraphEventKind::task_finish;
	};

	CHECK(std::ranges::count_if(events, [&](auto const& event) {
					return lifecycle(event) && event.subject == unavailable_id &&
					       !event.has_logical_work && !event.has_resource_bytes;
				}) == 3);
	CHECK(std::ranges::count_if(events, [&](auto const& event) {
					return lifecycle(event) && event.subject == zero_id &&
					       event.has_logical_work && event.logical_work == 0 &&
					       event.has_resource_bytes && event.resource_bytes == 0;
				}) == 3);
	CHECK(std::ranges::count_if(events, [&](auto const& event) {
					return event.subject == projected_id &&
					       (event.kind == graph::GraphEventKind::task_submit ||
					        event.kind == graph::GraphEventKind::task_start) &&
					       !event.has_logical_work && event.has_resource_bytes &&
					       event.resource_bytes == 0;
				}) == 2);
	CHECK(std::ranges::count_if(events, [&](auto const& event) {
					return event.subject == projected_id &&
					       event.kind == graph::GraphEventKind::task_finish &&
					       event.outcome == graph::GraphEventOutcome::success &&
					       event.has_logical_work && event.logical_work == 0 &&
					       event.has_resource_bytes && event.resource_bytes == 0;
				}) == 1);
}

TEST_CASE("Completion metric projection uses its checked const overload",
          "[unit][qsp][graph][metrics][static-dispatch]") {
	auto observer_state = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0xC057C057U}}, {},
			RecordingObserver{observer_state});
	REQUIRE(context.has_value());
	auto const id = node(graph::StageId::validation, 0);
	auto task = graph::submit_leaf_with_completion_metrics(
			*context, id, graph::SemanticNode::request_validation,
			graph::transient_resource_metrics(7), OverloadedCompletionMetrics{},
			[]() noexcept -> std::expected<int, TestFailure> { return 1; });
	REQUIRE(task.get() == 1);

	auto const events = snapshot(observer_state);
	auto const finish = std::ranges::find_if(events, [&](auto const& event) {
		return event.subject == id &&
		       event.kind == graph::GraphEventKind::task_finish;
	});
	REQUIRE(finish != events.end());
	REQUIRE(finish->has_logical_work);
	CHECK(finish->logical_work == 4);
	REQUIRE(finish->has_resource_bytes);
	CHECK(finish->resource_bytes == 7);
}

TEST_CASE("Immutable fan-out shares one move-only source with two successors",
          "[unit][qsp][graph][dataflow][fanout]") {
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0xFA40U}});
	REQUIRE(context.has_value());

	auto const source_id = node(graph::StageId::preparation, 0);
	auto source =
			hpx::promise<graph::NodeResult<std::unique_ptr<int>, TestFailure>>{};
	auto shared = graph::share_immutable(
			*context, graph::IndexedNodeTask<std::unique_ptr<int>, TestFailure>{
										source_id, source.get_future()});

	auto left = graph::dataflow_shared_leaf(
			*context, node(graph::StageId::normalization, 0),
			graph::SemanticNode::support_normalize, 0, shared,
			[](std::unique_ptr<int> const& value) -> std::expected<int, TestFailure> {
				return *value + 1;
			});
	auto right = graph::dataflow_shared_leaf(
			*context, node(graph::StageId::normalization, 1),
			graph::SemanticNode::support_normalize, 0, std::move(shared),
			[](std::unique_ptr<int> const& value) -> std::expected<int, TestFailure> {
				return 2 * *value;
			});

	CHECK_FALSE(left.is_ready());
	CHECK_FALSE(right.is_ready());
	source.set_value(std::make_unique<int>(21));
	REQUIRE(left.get() == 22);
	REQUIRE(right.get() == 42);

	auto const failed_source_id = node(graph::StageId::preparation, 1);
	auto failed_source =
			hpx::promise<graph::NodeResult<std::unique_ptr<int>, TestFailure>>{};
	auto failed_shared = graph::share_immutable(
			*context, graph::IndexedNodeTask<std::unique_ptr<int>, TestFailure>{
										failed_source_id, failed_source.get_future()});
	auto called = false;
	auto skipped = graph::dataflow_shared_leaf(
			*context, node(graph::StageId::normalization, 2),
			graph::SemanticNode::support_normalize, 0, std::move(failed_shared),
			[&](std::unique_ptr<int> const&) -> std::expected<int, TestFailure> {
				called = true;
				return 0;
			});
	failed_source.set_value(std::unexpected(
			graph::IndexedFailure<TestFailure>{failed_source_id, TestFailure::high}));
	auto skipped_result = skipped.get();
	REQUIRE_FALSE(skipped_result.has_value());
	CHECK(skipped_result.error().node == failed_source_id);
	CHECK_FALSE(called);

	auto const exceptional_source_id = node(graph::StageId::preparation, 2);
	auto exceptional_source =
			hpx::promise<graph::NodeResult<std::unique_ptr<int>, TestFailure>>{};
	auto exceptional_shared = graph::share_immutable(
			*context, graph::IndexedNodeTask<std::unique_ptr<int>, TestFailure>{
										exceptional_source_id, exceptional_source.get_future()});
	auto exceptional = graph::dataflow_shared_leaf(
			*context, node(graph::StageId::normalization, 3),
			graph::SemanticNode::support_normalize, 0, std::move(exceptional_shared),
			[](std::unique_ptr<int> const&) -> std::expected<int, TestFailure> {
				return 0;
			});
	exceptional_source.set_exception(
			std::make_exception_ptr(std::runtime_error{"source failure"}));
	auto exceptional_result = exceptional.get();
	REQUIRE_FALSE(exceptional_result.has_value());
	CHECK(exceptional_result.error().node == exceptional_source_id);
	REQUIRE(exceptional_result.error().infrastructure_error() != nullptr);
	CHECK(exceptional_result.error().infrastructure_error()->kind ==
	      graph::InfrastructureFailureKind::unexpected_exception);
}

TEST_CASE("Dynamic subgraphs flatten child futures without a worker wait",
          "[unit][qsp][graph][dataflow][subgraph]") {
	auto observer_state = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0x5AB6A4F7U}}, {},
			RecordingObserver{observer_state});
	REQUIRE(context.has_value());

	auto const source_id = node(graph::StageId::norm, 0);
	auto const root_id = node(graph::StageId::completion, 0);
	auto source = hpx::promise<graph::NodeResult<int, TestFailure>>{};
	auto child = hpx::promise<graph::NodeResult<int, TestFailure>>{};
	auto expanded = graph::dataflow_subgraph(
			*context, root_id, graph::SemanticNode::weiss_certify,
			graph::IndexedNodeTask<int, TestFailure>{source_id, source.get_future()},
			[&](int value) -> graph::NodeTask<int, TestFailure> {
				CHECK(value == 6);
				return child.get_future();
			});

	CHECK_FALSE(expanded.is_ready());
	source.set_value(6);
	CHECK_FALSE(expanded.is_ready());
	child.set_value(42);
	REQUIRE(expanded.get() == 42);

	auto failed_source = hpx::promise<graph::NodeResult<int, TestFailure>>{};
	auto called = false;
	auto skipped = graph::dataflow_subgraph(
			*context, node(graph::StageId::completion, 1),
			graph::SemanticNode::weiss_certify,
			graph::IndexedNodeTask<int, TestFailure>{source_id,
			                                         failed_source.get_future()},
			[&](int) -> graph::NodeTask<int, TestFailure> {
				called = true;
				return hpx::make_ready_future(graph::NodeResult<int, TestFailure>{0});
			});
	failed_source.set_value(std::unexpected(
			graph::IndexedFailure<TestFailure>{source_id, TestFailure::high}));
	auto skipped_result = skipped.get();
	REQUIRE_FALSE(skipped_result.has_value());
	CHECK_FALSE(called);
	CHECK(skipped_result.error().node == source_id);

	auto const events = snapshot(observer_state);
	CHECK(std::ranges::count_if(events, [&](auto const& event) {
					return event.kind == graph::GraphEventKind::edge &&
					       event.subject == root_id && event.has_peer &&
					       event.peer == source_id;
				}) == 1);
	CHECK(std::ranges::count_if(events, [&](auto const& event) {
					return event.kind == graph::GraphEventKind::task_skip &&
					       event.subject == node(graph::StageId::completion, 1) &&
					       event.outcome == graph::GraphEventOutcome::dependency_failure;
				}) == 1);

	auto const throwing_planner_id = node(graph::StageId::completion, 2);
	auto throwing_source =
			hpx::make_ready_future(graph::NodeResult<int, TestFailure>{1});
	auto throwing = graph::dataflow_subgraph(
			*context, throwing_planner_id, graph::SemanticNode::weiss_certify,
			graph::IndexedNodeTask<int, TestFailure>{source_id,
			                                         std::move(throwing_source)},
			[](int) -> graph::NodeTask<int, TestFailure> {
				throw std::runtime_error{"planner failure"};
			});
	auto throwing_result = throwing.get();
	REQUIRE_FALSE(throwing_result.has_value());
	CHECK(throwing_result.error().node == throwing_planner_id);
	REQUIRE(throwing_result.error().infrastructure_error() != nullptr);
	CHECK(throwing_result.error().infrastructure_error()->kind ==
	      graph::InfrastructureFailureKind::unexpected_exception);

	auto const child_id = node(graph::StageId::completion, 3);
	auto failing_child_source =
			hpx::make_ready_future(graph::NodeResult<int, TestFailure>{1});
	auto failing_child = graph::dataflow_subgraph(
			*context, node(graph::StageId::completion, 4),
			graph::SemanticNode::weiss_certify,
			graph::IndexedNodeTask<int, TestFailure>{source_id,
			                                         std::move(failing_child_source)},
			[child_id](int) -> graph::NodeTask<int, TestFailure> {
				return hpx::make_ready_future(graph::NodeResult<int, TestFailure>{
						std::unexpected(graph::IndexedFailure<TestFailure>{
								child_id, TestFailure::low})});
			});
	auto child_result = failing_child.get();
	REQUIRE_FALSE(child_result.has_value());
	CHECK(child_result.error().node == child_id);
}

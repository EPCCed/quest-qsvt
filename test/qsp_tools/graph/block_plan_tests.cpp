#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <expected>
#include <limits>
#include <memory>
#include <ranges>
#include <vector>

namespace graph = qsp_tools::detail::graph_execution;

using qsp_graph_test::node;
using qsp_graph_test::ObserverState;
using qsp_graph_test::RecordingObserver;
using qsp_graph_test::snapshot;
using qsp_graph_test::TestFailure;

TEST_CASE("Block plans and node ordinals are worker-independent",
          "[unit][qsp][graph][blocks][topology]") {
	auto blocks = graph::make_blocks(10, 3);
	REQUIRE(blocks.has_value());
	CHECK(*blocks ==
	      std::vector<graph::BlockSpec>{{0, 3}, {3, 6}, {6, 9}, {9, 10}});

	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0xB10CU}},
			graph::GraphOptions{.transient_workspace_capacity = 2});
	REQUIRE(context.has_value());
	auto submitted = graph::submit_blocks(
			*context, graph::StageId::norm, 20, graph::SemanticNode::norm_batch,
			node(graph::StageId::norm, 30), graph::SemanticNode::norm_batch_join, 10,
			3, [](graph::BlockSpec) noexcept { return std::size_t{1}; },
			[](graph::BlockSpec block) noexcept
					-> std::expected<std::size_t, TestFailure> {
				return block.end - block.begin;
			});
	auto result = submitted.get();
	REQUIRE(result.has_value());
	CHECK(*result == std::vector<std::size_t>{3, 3, 3, 1});

	auto invalid = graph::make_blocks(10, 0);
	REQUIRE_FALSE(invalid.has_value());
	CHECK(invalid.error().kind ==
	      graph::InfrastructureFailureKind::invalid_block_policy);
}

TEST_CASE("Explicit block plans separate scheduling weight from partition work",
          "[unit][qsp][graph][blocks][explicit]") {
	auto observer_state = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0xE8B10CU}},
			graph::GraphOptions{.transient_workspace_capacity = 1},
			RecordingObserver{observer_state});
	REQUIRE(context.has_value());

	auto submitted = graph::submit_block_specs(
			*context, graph::StageId::completion, 40,
			graph::SemanticNode::weiss_residual, node(graph::StageId::completion, 50),
			graph::SemanticNode::weiss_pointwise_join, graph::BlockSpec{0, 10},
			std::vector<graph::BlockSpec>{{0, 1}, {1, 4}, {4, 10}},
			[](graph::BlockSpec) noexcept { return std::size_t{1}; },
			[](graph::BlockSpec block) noexcept
					-> std::expected<std::size_t, TestFailure> {
				return block.end - block.begin;
			});
	auto result = submitted.get();
	REQUIRE(result.has_value());
	CHECK(*result == std::vector<std::size_t>{1, 3, 6});
	CHECK(context->gate().high_water() == 1);

	auto measured = graph::submit_block_specs_with_metrics(
			*context, graph::StageId::completion, 80,
			graph::SemanticNode::weiss_residual, node(graph::StageId::completion, 90),
			graph::SemanticNode::weiss_pointwise_join, graph::BlockSpec{0, 10},
			std::vector<graph::BlockSpec>{{0, 1}, {1, 4}, {4, 10}},
			[](graph::BlockSpec block) noexcept -> graph::GraphEventMetrics {
				return {.logical_work = block.end - block.begin,
				        .resource_bytes = 1,
				        .has_logical_work = true,
				        .has_resource_bytes = true};
			},
			[](graph::BlockSpec block) noexcept
					-> std::expected<std::size_t, TestFailure> {
				return block.end - block.begin;
			});
	auto measured_result = measured.get();
	REQUIRE(measured_result.has_value());
	CHECK(*measured_result == std::vector<std::size_t>{1, 3, 6});

	auto invalid = graph::submit_block_specs(
			*context, graph::StageId::completion, 60,
			graph::SemanticNode::weiss_residual, node(graph::StageId::completion, 70),
			graph::SemanticNode::weiss_pointwise_join, graph::BlockSpec{0, 4},
			std::vector<graph::BlockSpec>{{0, 2}, {3, 4}},
			[](graph::BlockSpec) noexcept { return std::size_t{}; },
			[](graph::BlockSpec) noexcept -> std::expected<std::size_t, TestFailure> {
				return 0;
			});
	auto invalid_result = invalid.get();
	REQUIRE_FALSE(invalid_result.has_value());
	REQUIRE(invalid_result.error().infrastructure_error() != nullptr);
	CHECK(invalid_result.error().infrastructure_error()->kind ==
	      graph::InfrastructureFailureKind::invalid_block_policy);

	auto overflow = graph::submit_block_specs(
			*context, graph::StageId::completion,
			std::numeric_limits<std::size_t>::max(),
			graph::SemanticNode::weiss_residual, node(graph::StageId::completion, 71),
			graph::SemanticNode::weiss_pointwise_join, graph::BlockSpec{0, 2},
			std::vector<graph::BlockSpec>{{0, 1}, {1, 2}},
			[](graph::BlockSpec) noexcept { return std::size_t{}; },
			[](graph::BlockSpec) noexcept -> std::expected<std::size_t, TestFailure> {
				return 0;
			});
	auto overflow_result = overflow.get();
	REQUIRE_FALSE(overflow_result.has_value());
	REQUIRE(overflow_result.error().infrastructure_error() != nullptr);
	CHECK(overflow_result.error().infrastructure_error()->kind ==
	      graph::InfrastructureFailureKind::index_overflow);

	CHECK_FALSE(graph::valid_block_specs(
			{0, 4}, std::vector<graph::BlockSpec>{{0, 3}, {2, 4}}));
	CHECK_FALSE(graph::valid_block_specs(
			{0, 4}, std::vector<graph::BlockSpec>{{0, 2}, {2, 2}, {2, 4}}));
	CHECK_FALSE(graph::valid_block_specs(
			{0, 4}, std::vector<graph::BlockSpec>{{1, 2}, {2, 4}}));
	CHECK_FALSE(graph::valid_block_specs(
			{0, 4}, std::vector<graph::BlockSpec>{{0, 2}, {2, 3}}));

	auto const events = snapshot(observer_state);
	CHECK(std::ranges::count_if(events, [](auto const& event) {
					return event.kind == graph::GraphEventKind::task_submit &&
					       event.subject.index >= 60 && event.subject.index < 80;
				}) == 0);
	auto const expected_work = std::vector<std::size_t>{1, 3, 6};
	for (auto index = std::size_t{}; index < expected_work.size(); ++index) {
		CHECK(std::ranges::count_if(events, [&](auto const& event) {
						return event.subject ==
						           node(graph::StageId::completion, 80 + index) &&
						       (event.kind == graph::GraphEventKind::task_submit ||
						        event.kind == graph::GraphEventKind::task_start ||
						        event.kind == graph::GraphEventKind::task_finish) &&
						       event.has_logical_work &&
						       event.logical_work == expected_work[index] &&
						       event.has_resource_bytes && event.resource_bytes == 1;
					}) == 3);
	}
}

TEST_CASE("Weiss batching does not bypass weighted admission",
          "[unit][qsp][graph][block-policy][resources]") {
	using Dispatch = qsp_tools::execution::BlockDispatch;
	for (auto dispatch : {Dispatch::bulk, Dispatch::chunked}) {
		auto context = graph::make_graph_context(
				hpx::execution::sequenced_executor{}, graph::GraphDescriptor{},
				graph::GraphOptions{.transient_workspace_capacity = 1,
				                    .weiss_blocks = {dispatch, 3}});
		REQUIRE(context);
		auto submitted = graph::submit_blocks(
				*context, graph::StageId::completion, 10,
				graph::SemanticNode::weiss_residual,
				node(graph::StageId::completion, 20),
				graph::SemanticNode::weiss_pointwise_join, 6, 1,
				[](graph::BlockSpec) { return std::size_t{1}; },
				[](graph::BlockSpec block) -> std::expected<std::size_t, TestFailure> {
					return block.begin;
				});
		auto result = submitted.get();
		REQUIRE(result);
		CHECK(*result == std::vector<std::size_t>{0, 1, 2, 3, 4, 5});
		CHECK(context->gate().high_water() == 1);
		CHECK(context->gate().available() == 1);
	}
}

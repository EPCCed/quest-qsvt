#include "fenv_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <array>
#include <atomic>
#include <cfenv>
#include <cstdint>
#include <expected>
#include <iterator>
#include <memory>
#include <ranges>
#include <stdexcept>
#include <vector>

namespace graph = qsp_tools::detail::graph_execution;

using qsp_graph_test::FenvObservation;
using qsp_graph_test::FloatingEnvironmentOwner;
using qsp_graph_test::node;
using qsp_graph_test::observe_fenv;
using qsp_graph_test::ObserverState;
using qsp_graph_test::perturb_fenv;
using qsp_graph_test::PerturbingObserver;
using qsp_graph_test::RecordingObserver;
using qsp_graph_test::RestoreFailureScope;
using qsp_graph_test::snapshot;
using qsp_graph_test::TestFailure;

TEST_CASE("Sequenced graphs execute without an HPX runtime",
          "[unit][qsp][graph][sequenced]") {
	REQUIRE(hpx::get_runtime_ptr() == nullptr);
	auto observer_state = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0x5100U}},
			graph::GraphOptions{.transient_workspace_capacity = 2},
			RecordingObserver{observer_state});
	REQUIRE(context.has_value());

	auto value = graph::submit_leaf(
			*context, node(graph::StageId::validation, 1),
			graph::SemanticNode::request_validation, 1,
			[]() noexcept -> std::expected<int, TestFailure> { return 42; });
	auto empty = graph::submit_leaf(
			*context, node(graph::StageId::validation, 2),
			graph::SemanticNode::request_validation, 1,
			[]() noexcept -> std::expected<void, TestFailure> { return {}; });

	REQUIRE(value.get() == 42);
	REQUIRE(empty.get().has_value());
	context->finish(node(graph::StageId::report_seal, 0));
	context->finish(node(graph::StageId::report_seal, 0));
	CHECK(hpx::get_runtime_ptr() == nullptr);

	auto const events = snapshot(observer_state);
	CHECK(std::ranges::count(events, graph::GraphEventKind::graph_start,
	                         &graph::GraphEvent::kind) == 1);
	CHECK(std::ranges::count(events, graph::GraphEventKind::graph_finish,
	                         &graph::GraphEvent::kind) == 1);
	for (auto const id : std::array{node(graph::StageId::validation, 1),
	                                node(graph::StageId::validation, 2)}) {
		auto lifecycle = events | std::views::filter([id](auto const& event) {
											 return event.subject == id &&
											        event.kind != graph::GraphEventKind::edge;
										 });
		auto correlations = std::vector<std::uint64_t>{};
		std::ranges::transform(lifecycle, std::back_inserter(correlations),
		                       &graph::GraphEvent::correlation_id);
		REQUIRE(correlations.size() == 3);
		CHECK(std::ranges::all_of(correlations, [&](auto correlation) {
			return correlation == correlations.front();
		}));
	}
}

TEST_CASE("Leaves install the root floating environment and restore the caller",
          "[unit][qsp][graph][fenv]") {
	auto owner = FloatingEnvironmentOwner{};
	REQUIRE(std::feclearexcept(FE_ALL_EXCEPT) == 0);
	REQUIRE(std::fesetround(FE_DOWNWARD) == 0);
	REQUIRE(std::feraiseexcept(FE_INEXACT) == 0);
	auto const root_environment = observe_fenv();

	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0xF300U}});
	REQUIRE(context.has_value());
	REQUIRE(std::feclearexcept(FE_ALL_EXCEPT) == 0);
	REQUIRE(std::fesetround(FE_UPWARD) == 0);
	auto const caller_environment = observe_fenv();

	auto observed_value = FenvObservation{};
	auto value = graph::submit_leaf(
			*context, node(graph::StageId::norm, 0), graph::SemanticNode::norm_batch,
			0, [&]() noexcept -> std::expected<int, TestFailure> {
				observed_value = observe_fenv();
				perturb_fenv();
				return 7;
			});
	REQUIRE(value.get() == 7);
	CHECK(observed_value.rounding == root_environment.rounding);
	CHECK((observed_value.flags & FE_INEXACT) != 0);
#if defined(__SSE__)
	CHECK(observed_value.mxcsr == root_environment.mxcsr);
#endif
	CHECK(observe_fenv() == caller_environment);

	auto typed_error = graph::submit_leaf(
			*context, node(graph::StageId::norm, 1), graph::SemanticNode::norm_batch,
			0, []() noexcept -> std::expected<int, TestFailure> {
				perturb_fenv();
				return std::unexpected(TestFailure::low);
			});
	auto typed_result = typed_error.get();
	REQUIRE_FALSE(typed_result.has_value());
	REQUIRE(typed_result.error().body_error() != nullptr);
	CHECK(*typed_result.error().body_error() == TestFailure::low);
	CHECK(observe_fenv() == caller_environment);

	auto exception = graph::submit_leaf(
			*context, node(graph::StageId::norm, 2), graph::SemanticNode::norm_batch,
			0, []() -> std::expected<int, TestFailure> {
				perturb_fenv();
				throw std::runtime_error{"ordinary leaf failure"};
			});
	auto exception_result = exception.get();
	REQUIRE_FALSE(exception_result.has_value());
	REQUIRE(exception_result.error().infrastructure_error() != nullptr);
	CHECK(exception_result.error().infrastructure_error()->kind ==
	      graph::InfrastructureFailureKind::unexpected_exception);
	CHECK(observe_fenv() == caller_environment);
}

TEST_CASE("Graph observation preserves the complete floating environment",
          "[unit][qsp][graph][observer][fenv]") {
	auto owner = FloatingEnvironmentOwner{};
	REQUIRE(std::feclearexcept(FE_ALL_EXCEPT) == 0);
	REQUIRE(std::fesetround(FE_UPWARD) == 0);
	REQUIRE(std::feraiseexcept(FE_INEXACT) == 0);
	auto const before = observe_fenv();
	auto calls = std::make_shared<std::atomic_size_t>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0xF30BU}}, {},
			PerturbingObserver{calls});
	REQUIRE(context.has_value());
	auto const before_calls = calls->load(std::memory_order_relaxed);

	context->observe(graph::GraphEventKind::task_submit,
	                 node(graph::StageId::norm, 3),
	                 graph::SemanticNode::norm_batch);
	CHECK(calls->load(std::memory_order_relaxed) == before_calls + 1U);
	CHECK(observe_fenv() == before);
}

TEST_CASE("Floating environment restoration preserves typed failure precedence",
          "[unit][qsp][graph][fenv][failure]") {
	auto observer_state = std::make_shared<ObserverState>();
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0xF311U}}, {},
			RecordingObserver{observer_state});
	REQUIRE(context.has_value());
	auto const metrics = graph::transient_resource_metrics(0);

	auto const success_id = node(graph::StageId::norm, 10);
	auto success = graph::implementation::submit_leaf_impl<RestoreFailureScope>(
			*context, success_id, graph::SemanticNode::norm_batch, metrics,
			graph::implementation::PreserveGraphEventMetrics{metrics},
			[]() noexcept -> std::expected<int, TestFailure> { return 7; });
	auto success_result = success.get();
	REQUIRE_FALSE(success_result.has_value());
	CHECK(success_result.error().node == success_id);
	REQUIRE(success_result.error().infrastructure_error() != nullptr);
	CHECK(success_result.error().infrastructure_error()->kind ==
	      graph::InfrastructureFailureKind::floating_environment_restore);

	auto const body_error_id = node(graph::StageId::norm, 11);
	auto body_error =
			graph::implementation::submit_leaf_impl<RestoreFailureScope>(
					*context, body_error_id, graph::SemanticNode::norm_batch, metrics,
					graph::implementation::PreserveGraphEventMetrics{metrics},
					[]() noexcept -> std::expected<int, TestFailure> {
						return std::unexpected(TestFailure::low);
					});
	auto body_error_result = body_error.get();
	REQUIRE_FALSE(body_error_result.has_value());
	CHECK(body_error_result.error().node == body_error_id);
	REQUIRE(body_error_result.error().body_error() != nullptr);
	CHECK(*body_error_result.error().body_error() == TestFailure::low);

	auto const exception_id = node(graph::StageId::norm, 12);
	auto exception = graph::implementation::submit_leaf_impl<RestoreFailureScope>(
			*context, exception_id, graph::SemanticNode::norm_batch, metrics,
			graph::implementation::PreserveGraphEventMetrics{metrics},
			[]() -> std::expected<int, TestFailure> {
				throw std::runtime_error{"body failure before restore"};
			});
	auto exception_result = exception.get();
	REQUIRE_FALSE(exception_result.has_value());
	CHECK(exception_result.error().node == exception_id);
	REQUIRE(exception_result.error().infrastructure_error() != nullptr);
	CHECK(exception_result.error().infrastructure_error()->kind ==
	      graph::InfrastructureFailureKind::floating_environment_restore);

	auto const events = snapshot(observer_state);
	for (auto const id : std::array{success_id, exception_id}) {
		CHECK(std::ranges::count_if(events, [&](auto const& event) {
						return event.kind == graph::GraphEventKind::task_finish &&
						       event.subject == id &&
						       event.outcome ==
						           graph::GraphEventOutcome::infrastructure_failure;
					}) == 1);
	}
	CHECK(std::ranges::count_if(events, [&](auto const& event) {
					return event.kind == graph::GraphEventKind::task_finish &&
					       event.subject == body_error_id &&
					       event.outcome == graph::GraphEventOutcome::body_failure;
				}) == 1);
}

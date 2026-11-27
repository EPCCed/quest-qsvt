#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>

#include <atomic>
#include <cfenv>
#include <chrono>
#include <deque>
#include <functional>
#include <future>
#include <latch>
#include <mutex>
#include <optional>

namespace {
namespace graph = qsp_tools::detail::graph_execution;
using qsp_graph_test::TestFailure;
using Dispatch = qsp_tools::execution::BlockDispatch;
using ChunkResult = graph::NodeResult<std::monostate, TestFailure>;
constexpr auto stage = graph::StageId::completion;
constexpr auto join_node = graph::NodeId{stage, 30};

struct Queue final {
	std::mutex mutex;
	std::deque<std::move_only_function<void()>> work;
	std::optional<std::size_t> reject_before;
	bool reject_after_accept{};
	std::size_t submitted{};
	std::latch rejected{1};
};

// A concrete submission policy controls only registration. The real numerical
// block operations, sender terminal conversion and drainage remain in use.
struct ControlledSubmission final {
	std::shared_ptr<Queue> queue;
	template <typename Executor, typename Function>
	auto operator()(Executor const&, Function function) const
			-> graph::NodeTask<std::monostate, TestFailure> {
		auto lock = std::scoped_lock{queue->mutex};
		if (queue->reject_before == queue->submitted) {
			queue->rejected.count_down();
			throw std::bad_alloc{};
		}
		auto promise = std::make_shared<hpx::promise<ChunkResult>>();
		auto result = promise->get_future();
		queue->work.emplace_back(
				[promise, function = std::move(function)]() mutable {
					promise->set_value(function());
				});
		++queue->submitted;
		if (queue->reject_after_accept) {
			queue->rejected.count_down();
			throw std::bad_alloc{};
		}
		return result;
	}
};

auto drain_queue(std::shared_ptr<Queue> const& queue) -> void {
	for (;;) {
		auto work = std::move_only_function<void()>{};
		{
			auto lock = std::scoped_lock{queue->mutex};
			if (queue->work.empty())
				return;
			// Deliberately complete later chunks before their earlier siblings.
			work = std::move(queue->work.back());
			queue->work.pop_back();
		}
		work();
	}
}

auto check_partial_submission(auto executor) -> void {
	for (auto dispatch : {Dispatch::bulk, Dispatch::chunked}) {
		for (auto after_accept : {false, true}) {
			auto context = graph::make_graph_context(
					executor, graph::GraphDescriptor{},
					graph::GraphOptions{.transient_workspace_capacity = 1,
					                    .weiss_blocks = {dispatch, 2}});
			REQUIRE(context);
			auto queue = std::make_shared<Queue>();
			queue->reject_after_accept = after_accept;
			if (!after_accept)
				queue->reject_before = dispatch == Dispatch::bulk ? 0 : 2;
			auto marker = std::make_shared<int>(42);
			auto weak = std::weak_ptr<int>{marker};
			auto calls = std::atomic_size_t{};
			auto function =
					[marker = std::move(marker), &calls](
							graph::BlockSpec) -> std::expected<std::size_t, TestFailure> {
				++calls;
				return static_cast<std::size_t>(*marker);
			};
			auto owned =
					std::make_shared<decltype(function) const>(std::move(function));
			auto submitted = std::async(
					std::launch::async,
					[context = *context, queue, owned = std::move(owned)]() mutable {
						return graph::implementation::submit_inline_bulk_blocks(
											 context, stage, 10, graph::SemanticNode::weiss_pointwise,
											 join_node, graph::SemanticNode::weiss_pointwise_join,
											 *graph::make_blocks(6, 1),
											 std::vector<graph::GraphEventMetrics>(6),
											 std::move(owned), ControlledSubmission{queue})
						    .get();
					});
			queue->rejected.wait();
			auto const accepted = queue->submitted;
			if (accepted != 0) {
				CHECK(submitted.wait_for(std::chrono::seconds{0}) ==
				      std::future_status::timeout);
				CHECK_FALSE(context->when_idle().is_ready());
				CHECK_FALSE(weak.expired());
				CHECK(calls == 0);
			}
			drain_queue(queue);
			auto result = submitted.get();
			REQUIRE_FALSE(result);
			REQUIRE(result.error().infrastructure_error());
			CHECK(result.error().infrastructure_error()->kind ==
			      graph::InfrastructureFailureKind::allocation_failure);
			CHECK(result.error().node == join_node);
			CHECK(calls == accepted * (dispatch == Dispatch::bulk ? 6 : 2));
			CHECK(weak.expired());
			CHECK(context->when_idle().is_ready());
			CHECK(context->gate().available() == 1);
		}
	}
}

enum class RegistrationPoint { collect, publish };

struct RejectContinuation final {
	std::shared_ptr<Queue> queue;
	RegistrationPoint point;

	template <typename Function, typename Task>
	auto collect(Function function, Task task) const {
		if (point == RegistrationPoint::collect) {
			queue->rejected.count_down();
			throw std::bad_alloc{};
		}
		return graph::implementation::BlockContinuations{}.collect(
				std::move(function), std::move(task));
	}
	template <typename Function, typename Task, typename Idle>
	auto publish(Function function, Task task, Idle idle) const {
		if (point == RegistrationPoint::publish) {
			queue->rejected.count_down();
			throw std::bad_alloc{};
		}
		return graph::implementation::BlockContinuations{}.publish(
				std::move(function), std::move(task), std::move(idle));
	}
};

auto check_join_registration(auto executor) -> void {
	for (auto point : {RegistrationPoint::collect, RegistrationPoint::publish}) {
		auto context = graph::make_graph_context(
				executor, graph::GraphDescriptor{},
				graph::GraphOptions{.weiss_blocks = {Dispatch::chunked, 2}});
		REQUIRE(context);
		auto queue = std::make_shared<Queue>();
		auto marker = std::make_shared<int>(42);
		auto weak = std::weak_ptr<int>{marker};
		auto calls = std::atomic_size_t{};
		auto function =
				[marker = std::move(marker), &calls](
						graph::BlockSpec block) -> std::expected<std::size_t, TestFailure> {
			++calls;
			if (block.begin == 0)
				return std::unexpected(TestFailure::low);
			return static_cast<std::size_t>(*marker);
		};
		auto owned =
				std::make_shared<decltype(function) const>(std::move(function));
		auto submitted = std::async(
				std::launch::async,
				[context = *context, queue, point, owned = std::move(owned)]() mutable {
					return graph::implementation::submit_inline_bulk_blocks(
										 context, stage, 10, graph::SemanticNode::weiss_pointwise,
										 join_node, graph::SemanticNode::weiss_pointwise_join,
										 *graph::make_blocks(6, 1),
										 std::vector<graph::GraphEventMetrics>(6), std::move(owned),
										 ControlledSubmission{queue},
										 RejectContinuation{queue, point})
					    .get();
				});
		queue->rejected.wait();
		CHECK(submitted.wait_for(std::chrono::seconds{0}) ==
		      std::future_status::timeout);
		CHECK_FALSE(weak.expired());
		CHECK_FALSE(context->when_idle().is_ready());
		drain_queue(queue);
		auto result = submitted.get();
		REQUIRE_FALSE(result);
		REQUIRE(result.error().infrastructure_error());
		CHECK(result.error().infrastructure_error()->kind ==
		      graph::InfrastructureFailureKind::allocation_failure);
		// Existing assembly failure precedence is the join infrastructure error,
		// even when an accepted earlier sibling produces a domain failure.
		CHECK(result.error().node == join_node);
		CHECK(calls == 6);
		CHECK(weak.expired());
		CHECK(context->when_idle().is_ready());
	}
}

auto check_sibling_failures(auto executor) -> void {
	auto const original_rounding = std::fegetround();
	REQUIRE(std::fesetround(FE_DOWNWARD) == 0);
	for (auto dispatch : {Dispatch::bulk, Dispatch::chunked}) {
		auto context = graph::make_graph_context(
				executor, graph::GraphDescriptor{},
				graph::GraphOptions{.weiss_blocks = {dispatch, 2}});
		REQUIRE(context);
		auto queue = std::make_shared<Queue>();
		auto calls = std::size_t{};
		auto modes = std::vector<int>(6);
		auto function =
				[&calls, &modes](
						graph::BlockSpec block) -> std::expected<std::size_t, TestFailure> {
			++calls;
			modes[block.begin] = std::fegetround();
			static_cast<void>(std::fesetround(FE_TOWARDZERO));
			if (block.begin == 1)
				return std::unexpected(TestFailure::low);
			if (block.begin == 4)
				return std::unexpected(TestFailure::high);
			return block.begin;
		};
		auto submitted = graph::implementation::submit_inline_bulk_blocks(
				*context, stage, 10, graph::SemanticNode::weiss_pointwise, join_node,
				graph::SemanticNode::weiss_pointwise_join, *graph::make_blocks(6, 1),
				std::vector<graph::GraphEventMetrics>(6),
				std::make_shared<decltype(function) const>(std::move(function)),
				ControlledSubmission{queue});
		CHECK_FALSE(submitted.is_ready());
		drain_queue(queue);
		auto result = submitted.get();
		REQUIRE_FALSE(result);
		REQUIRE(result.error().body_error());
		CHECK(*result.error().body_error() == TestFailure::low);
		CHECK(result.error().node == graph::NodeId{stage, 11});
		CHECK(calls == 6);
		CHECK(std::ranges::all_of(modes,
		                          [](int value) { return value == FE_DOWNWARD; }));
		CHECK(std::fegetround() == FE_DOWNWARD);
		CHECK(context->when_idle().is_ready());
	}
	REQUIRE(std::fesetround(original_rounding) == 0);
}

struct CountingSubmission final {
	std::shared_ptr<std::atomic_size_t> count;
	template <typename Executor, typename Function>
	auto operator()(Executor const& executor, Function function) const {
		++*count;
		return hpx::async(executor, std::move(function));
	}
};

auto check_real_chunk_dispatch(auto executor) -> void {
	auto const original_rounding = std::fegetround();
	REQUIRE(std::fesetround(FE_DOWNWARD) == 0);
	for (auto dispatch : {Dispatch::bulk, Dispatch::chunked}) {
		auto context = graph::make_graph_context(
				executor, graph::GraphDescriptor{},
				graph::GraphOptions{.weiss_blocks = {dispatch, 2}});
		REQUIRE(context);
		auto registrations = std::make_shared<std::atomic_size_t>();
		auto modes = std::vector<int>(6);
		auto function =
				[&modes](
						graph::BlockSpec block) -> std::expected<std::size_t, TestFailure> {
			modes[block.begin] = std::fegetround();
			static_cast<void>(std::fesetround(FE_TOWARDZERO));
			return block.begin * 2;
		};
		auto result =
				graph::implementation::submit_inline_bulk_blocks(
						*context, stage, 10, graph::SemanticNode::weiss_pointwise,
						join_node, graph::SemanticNode::weiss_pointwise_join,
						*graph::make_blocks(6, 1), std::vector<graph::GraphEventMetrics>(6),
						std::make_shared<decltype(function) const>(std::move(function)),
						CountingSubmission{registrations})
						.get();
		REQUIRE(result);
		CHECK(*result == std::vector<std::size_t>{0, 2, 4, 6, 8, 10});
		CHECK(registrations->load() == (dispatch == Dispatch::bulk ? 1 : 3));
		CHECK(std::ranges::all_of(modes,
		                          [](int value) { return value == FE_DOWNWARD; }));
		CHECK(std::fegetround() == FE_DOWNWARD);
		CHECK(context->when_idle().is_ready());
	}
	REQUIRE(std::fesetround(original_rounding) == 0);
}

TEST_CASE("Weiss bulk policy drains zero and partially registered chunks",
          "[unit][qsp][graph][block-policy][failure][lifetime]") {
	check_partial_submission(hpx::execution::sequenced_executor{});
	check_join_registration(hpx::execution::sequenced_executor{});
	check_sibling_failures(hpx::execution::sequenced_executor{});
	check_real_chunk_dispatch(hpx::execution::sequenced_executor{});
	auto runtime = hpx::manage_runtime{};
	auto parameters = hpx::init_params{};
	parameters.mode = hpx::runtime_mode::local;
	parameters.cfg = {"hpx.os_threads=2", "hpx.scheduler=local-priority-fifo"};
#if !defined(__APPLE__)
	parameters.cfg.emplace_back("hpx.use_process_mask!=1");
#endif
	REQUIRE(runtime.start(0, nullptr, parameters));
	{
		auto executor = hpx::run_as_hpx_thread([] {
			return graph::make_scheduled_executor(
					hpx::resource::get_thread_pool("default"));
		});
		check_partial_submission(executor);
		check_join_registration(executor);
		check_sibling_failures(executor);
		check_real_chunk_dispatch(executor);
	}
	CHECK(runtime.stop() == 0);
}

TEST_CASE("Inline block senders normalize value error and stopped outcomes",
          "[unit][qsp][graph][block-policy][sender]") {
	namespace ex = hpx::execution::experimental;
	auto good = graph::implementation::block_sender_future<TestFailure>(
									ex::just(ChunkResult{std::monostate{}}), join_node)
	                .get();
	CHECK(good);
	auto error =
			graph::implementation::block_sender_future<TestFailure>(
					ex::just_error(std::make_exception_ptr(std::bad_alloc{})), join_node)
					.get();
	REQUIRE_FALSE(error);
	REQUIRE(error.error().infrastructure_error());
	CHECK(error.error().infrastructure_error()->kind ==
	      graph::InfrastructureFailureKind::allocation_failure);
	auto stopped = graph::implementation::block_sender_future<TestFailure>(
										 ex::just_stopped(), join_node)
	                   .get();
	REQUIRE_FALSE(stopped);
	REQUIRE(stopped.error().infrastructure_error());
	CHECK(stopped.error().infrastructure_error()->kind ==
	      graph::InfrastructureFailureKind::unexpected_exception);
}
}  // namespace

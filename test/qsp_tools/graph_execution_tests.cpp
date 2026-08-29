#include <catch2/catch_test_macros.hpp>

#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cfenv>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <memory>
#include <mutex>
#include <ranges>
#include <stdexcept>
#include <utility>
#include <vector>

#if defined(__SSE__)
#include <xmmintrin.h>
#endif

#include "detail/graph_execution.hpp"

namespace graph = qsp_tools::detail::graph_execution;

namespace {

enum class TestFailure : std::uint8_t { low, high };

struct ObserverState final {
	std::mutex mutex;
	std::vector<graph::GraphEvent> events;
};

class RecordingObserver final {
 public:
	explicit RecordingObserver(std::shared_ptr<ObserverState> state) noexcept
			: state_{std::move(state)} {}

	auto operator()(graph::GraphEvent event) noexcept -> void {
		auto lock = std::scoped_lock{state_->mutex};
		state_->events.push_back(event);
	}

 private:
	std::shared_ptr<ObserverState> state_;
};

[[nodiscard]] auto snapshot(std::shared_ptr<ObserverState> const& state)
		-> std::vector<graph::GraphEvent> {
	auto lock = std::scoped_lock{state->mutex};
	return state->events;
}

[[nodiscard]] constexpr auto node(graph::StageId stage, std::size_t index)
		-> graph::NodeId {
	return {.stage = stage, .index = index};
}

class FloatingEnvironmentOwner final {
 public:
	FloatingEnvironmentOwner() : valid_{std::fegetenv(&environment_) == 0} {
#if defined(__SSE__)
		mxcsr_ = _mm_getcsr();
#endif
	}
	FloatingEnvironmentOwner(FloatingEnvironmentOwner const&) = delete;
	auto operator=(FloatingEnvironmentOwner const&)
			-> FloatingEnvironmentOwner& = delete;
	~FloatingEnvironmentOwner() {
		if (valid_) {
			static_cast<void>(std::fesetenv(&environment_));
		}
#if defined(__SSE__)
		_mm_setcsr(mxcsr_);
#endif
	}

 private:
	std::fenv_t environment_{};
	bool valid_{};
#if defined(__SSE__)
	unsigned int mxcsr_{};
#endif
};

struct FenvObservation final {
	int rounding{};
	int flags{};
#if defined(__SSE__)
	unsigned int mxcsr{};
#endif
};

[[nodiscard]] auto observe_fenv() noexcept -> FenvObservation {
	return {
			.rounding = std::fegetround(),
			.flags = std::fetestexcept(FE_ALL_EXCEPT),
#if defined(__SSE__)
			.mxcsr = _mm_getcsr(),
#endif
	};
}

auto perturb_fenv() noexcept -> void {
	static_cast<void>(std::fesetround(FE_TOWARDZERO));
	static_cast<void>(std::feraiseexcept(FE_OVERFLOW));
#if defined(__SSE__)
	constexpr auto flush_to_zero = 1U << 15U;
	_mm_setcsr(_mm_getcsr() ^ flush_to_zero);
#endif
}

static_assert(graph::GraphExecutor<hpx::execution::sequenced_executor>);
static_assert(graph::GraphObserver<graph::NoopObserver>);
static_assert(graph::GraphObserver<RecordingObserver>);
static_assert(graph::derive_graph_id({1, 2, 3, 4}) ==
              graph::derive_graph_id({1, 2, 3, 4}));
static_assert(graph::derive_graph_id({1, 2, 3, 4}) !=
              graph::derive_graph_id({1, 2, 3, 5}));

}  // namespace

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
	CHECK(observe_fenv().rounding == caller_environment.rounding);
	CHECK(observe_fenv().flags == caller_environment.flags);
#if defined(__SSE__)
	CHECK(observe_fenv().mxcsr == caller_environment.mxcsr);
#endif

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
	CHECK(observe_fenv().rounding == caller_environment.rounding);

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
	CHECK(observe_fenv().rounding == caller_environment.rounding);
}

TEST_CASE("Weighted admission is FIFO and enforces exact capacity",
          "[unit][qsp][graph][gate]") {
	auto gate = graph::AsyncWeightedGate{3};
	auto held = gate.acquire(3).get();
	REQUIRE(held.has_value());
	CHECK(gate.available() == 0);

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

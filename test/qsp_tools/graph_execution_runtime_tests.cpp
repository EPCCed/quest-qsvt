#include <catch2/catch_test_macros.hpp>

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/async_local.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <cfenv>
#include <cstdint>
#include <expected>
#include <memory>
#include <utility>

#if defined(__SSE__)
#include <xmmintrin.h>
#endif

#include "detail/graph_execution.hpp"

namespace graph = qsp_tools::detail::graph_execution;

namespace {

enum class TestFailure : std::uint8_t { unexpected };

class RuntimeOwner final {
 public:
	RuntimeOwner() {
		auto parameters = hpx::init_params{};
		parameters.mode = hpx::runtime_mode::local;
		parameters.cfg = {"hpx.os_threads=1", "hpx.scheduler=local-priority-fifo"};
#if !defined(__APPLE__)
		parameters.cfg.emplace_back("hpx.use_process_mask!=1");
#endif
		started_ = runtime_.start(0, nullptr, parameters);
	}

	RuntimeOwner(RuntimeOwner const&) = delete;
	auto operator=(RuntimeOwner const&) -> RuntimeOwner& = delete;
	~RuntimeOwner() {
		if (started_) {
			static_cast<void>(runtime_.stop());
		}
	}

	[[nodiscard]] auto started() const noexcept -> bool { return started_; }

 private:
	hpx::manage_runtime runtime_;
	bool started_{};
};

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
	auto operator==(FenvObservation const&) const -> bool = default;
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

auto establish_worker_fenv() noexcept -> FenvObservation {
	static_cast<void>(std::feclearexcept(FE_ALL_EXCEPT));
	static_cast<void>(std::fesetround(FE_UPWARD));
	static_cast<void>(std::feraiseexcept(FE_UNDERFLOW));
#if defined(__SSE__)
	constexpr auto flush_to_zero = 1U << 15U;
	_mm_setcsr(_mm_getcsr() | flush_to_zero);
#endif
	return observe_fenv();
}

auto perturb_fenv() noexcept -> void {
	static_cast<void>(std::fesetround(FE_TOWARDZERO));
	static_cast<void>(std::feraiseexcept(FE_OVERFLOW));
#if defined(__SSE__)
	constexpr auto denormals_are_zero = 1U << 6U;
	_mm_setcsr(_mm_getcsr() ^ denormals_are_zero);
#endif
}

}  // namespace

TEST_CASE("Scheduled graphs use the caller-owned HPX runtime and selected pool",
          "[unit][qsp][graph][runtime]") {
	REQUIRE(hpx::get_runtime_ptr() == nullptr);
	auto runtime = RuntimeOwner{};
	REQUIRE(runtime.started());
	REQUIRE(hpx::get_runtime_ptr() != nullptr);

	auto executor_and_pool = hpx::run_as_hpx_thread([] {
		auto& pool = hpx::resource::get_thread_pool("default");
		return std::pair{graph::make_scheduled_executor(pool), &pool};
	});
	auto const executor = executor_and_pool.first;
	auto* const selected_pool = executor_and_pool.second;
	auto context = graph::make_graph_context(
			executor,
			graph::GraphDescriptor{.graph_id = graph::GraphId{0x72554eU},
			                       .requested_workers = 1,
			                       .effective_workers = 1},
			graph::GraphOptions{.transient_workspace_capacity = 1});
	REQUIRE(context.has_value());
	CHECK(context->descriptor().executor_kind == graph::ExecutorKind::scheduled);
	CHECK(context->descriptor().scheduler_kind ==
	      graph::SchedulerKind::thread_pool);

	{
		auto held = context->gate().acquire(1).get();
		REQUIRE(held.has_value());

		auto delayed = graph::submit_leaf(
				*context, node(graph::StageId::norm, 0),
				graph::SemanticNode::norm_batch, 1,
				[selected_pool]() noexcept -> std::expected<bool, TestFailure> {
					return hpx::this_thread::get_pool() == selected_pool;
				});
		auto independent = hpx::async(executor, [selected_pool]() noexcept {
			return hpx::this_thread::get_pool() == selected_pool;
		});

		// If admission consumed the sole HPX worker, this get would deadlock.
		CHECK(independent.get());
		held->release();
		auto delayed_result = delayed.get();
		REQUIRE(delayed_result.has_value());
		CHECK(*delayed_result);
	}

	{
		auto held = context->gate().acquire(1).get();
		REQUIRE(held.has_value());
		auto input = std::make_unique<int>(21);
		auto delayed = graph::submit_leaf(
				*context, node(graph::StageId::inverse_nlft, 0),
				graph::SemanticNode::nlft_inverse_midpoint, 1,
				[](std::unique_ptr<int> value) noexcept
						-> std::expected<int, TestFailure> { return 2 * *value; },
				std::move(input));
		CHECK(input == nullptr);
		held->release();
		REQUIRE(delayed.get() == 42);
	}

	{
		auto first_id = node(graph::StageId::approximation, 0);
		auto first = graph::submit_leaf(
				*context, first_id, graph::SemanticNode::remez_approximation, 1,
				[]() noexcept -> std::expected<int, TestFailure> { return 21; });
		auto second = graph::dataflow_leaf(
				*context, node(graph::StageId::materialization, 0),
				graph::SemanticNode::target_materialize, 1,
				graph::IndexedNodeTask<int, TestFailure>{first_id, std::move(first)},
				[](int value) noexcept -> std::expected<int, TestFailure> {
					return 2 * value;
				});
		REQUIRE(second.get() == 42);
	}

	{
		auto const source_id = node(graph::StageId::norm, 3);
		auto const planner_id = node(graph::StageId::completion, 3);
		auto source = hpx::promise<graph::NodeResult<int, TestFailure>>{};
		auto child = hpx::promise<graph::NodeResult<int, TestFailure>>{};
		auto expanded = graph::dataflow_subgraph(
				*context, planner_id, graph::SemanticNode::weiss_certify,
				graph::IndexedNodeTask<int, TestFailure>{source_id,
				                                         source.get_future()},
				[&child](int value) -> graph::NodeTask<int, TestFailure> {
					CHECK(value == 6);
					return child.get_future();
				});
		source.set_value(6);
		auto independent = hpx::async(executor, [] { return 7; });
		// A planner waiting on its child would consume the only HPX worker here.
		CHECK(independent.get() == 7);
		CHECK_FALSE(expanded.is_ready());
		child.set_value(42);
		REQUIRE(expanded.get() == 42);
	}

	{
		auto environment_owner = FloatingEnvironmentOwner{};
		REQUIRE(std::feclearexcept(FE_ALL_EXCEPT) == 0);
		REQUIRE(std::fesetround(FE_DOWNWARD) == 0);
		REQUIRE(std::feraiseexcept(FE_INEXACT) == 0);
		auto const root_environment = observe_fenv();
		auto fenv_context = graph::make_graph_context(
				executor, graph::GraphDescriptor{.graph_id = graph::GraphId{0xF3E4U},
				                                 .requested_workers = 1,
				                                 .effective_workers = 1});
		REQUIRE(fenv_context.has_value());

		auto const worker_environment =
				hpx::async(executor, establish_worker_fenv).get();
		auto observed_root = FenvObservation{};
		auto leaf = graph::submit_leaf(
				*fenv_context, node(graph::StageId::norm, 2),
				graph::SemanticNode::norm_batch, 0,
				[&observed_root]() noexcept -> std::expected<int, TestFailure> {
					observed_root = observe_fenv();
					perturb_fenv();
					return 42;
				});
		REQUIRE(leaf.get() == 42);
		CHECK(observed_root == root_environment);
		CHECK(hpx::async(executor, observe_fenv).get() == worker_environment);
	}

	context->finish(node(graph::StageId::report_seal, 0));
}

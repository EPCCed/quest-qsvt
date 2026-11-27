#pragma once

#include <hpx/execution/algorithms/bulk.hpp>
#include <hpx/execution/algorithms/make_future.hpp>
#include <hpx/modules/async_combinators.hpp>
#include <hpx/modules/async_local.hpp>
#include <hpx/modules/executors.hpp>
#include <hpx/modules/futures.hpp>
#include <hpx/modules/threading_base.hpp>

#include <algorithm>
#include <atomic>
#include <compare>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <expected>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "native_floating_environment.hpp"
#include "qsp_execution_policy.hpp"

/** @cond INTERNAL */
namespace qsp_tools::detail::graph_execution {

using ThreadPoolScheduler = hpx::execution::experimental::thread_pool_scheduler;
using ScheduledExecutor =
		hpx::execution::experimental::scheduler_executor<ThreadPoolScheduler>;

template <typename Executor>
concept GraphExecutor =
		(std::same_as<std::remove_cvref_t<Executor>,
		              hpx::execution::sequenced_executor> ||
		 std::same_as<std::remove_cvref_t<Executor>, ScheduledExecutor>) &&
		std::copy_constructible<std::remove_cvref_t<Executor>> &&
		hpx::traits::is_two_way_executor_v<std::remove_cvref_t<Executor>>;

[[nodiscard]] inline auto make_scheduled_executor(
		hpx::threads::thread_pool_base& pool) -> ScheduledExecutor {
	// Certified norm and NLFT leaves retain substantial value-semantic evidence
	// on their coroutine stack. HPX's default small stack is only 64 KiB in
	// release builds, so select the stock large-stack policy explicitly.
	auto const policy =
			hpx::launch::async_policy{hpx::threads::thread_priority::default_,
			                          hpx::threads::thread_stacksize::large};
	return ScheduledExecutor{ThreadPoolScheduler{&pool, hpx::launch{policy}}};
}

struct GraphId final {
	std::uint64_t value{};
	auto operator<=>(GraphId const&) const = default;
};

enum class StageId : std::uint8_t {
	validation,
	approximation,
	materialization,
	preparation,
	normalization,
	norm,
	completion,
	inverse_nlft,
	reconstruction,
	lowering,
	report_seal,
};

struct NodeId final {
	StageId stage{};
	std::size_t index{};
	auto operator<=>(NodeId const&) const = default;
};

struct RootDescriptor final {
	std::uint64_t domain{};
	std::uint64_t instance{};
	std::uint64_t attempt{};
	std::uint64_t route{};
	bool catalog_attempt{};
	std::size_t catalog_index{};
	std::size_t retry_tier{};
	auto operator<=>(RootDescriptor const&) const = default;
};

namespace implementation {

[[nodiscard]] constexpr auto stable_mix(std::uint64_t state,
                                        std::uint64_t value) noexcept
		-> std::uint64_t {
	constexpr auto prime = std::uint64_t{1099511628211ULL};
	for (auto byte = std::uint32_t{}; byte < 8U; ++byte) {
		state ^= (value >> (byte * 8U)) & std::uint64_t{0xffU};
		state *= prime;
	}
	return state;
}

}  // namespace implementation

[[nodiscard]] constexpr auto derive_graph_id(RootDescriptor descriptor) noexcept
		-> GraphId {
	auto state = std::uint64_t{14695981039346656037ULL};
	state = implementation::stable_mix(state, descriptor.domain);
	state = implementation::stable_mix(state, descriptor.instance);
	state = implementation::stable_mix(state, descriptor.attempt);
	state = implementation::stable_mix(state, descriptor.route);
	if (descriptor.catalog_attempt) {
		state = implementation::stable_mix(state, std::uint64_t{1});
		state = implementation::stable_mix(state, descriptor.catalog_index);
		state = implementation::stable_mix(state, descriptor.retry_tier);
	}
	return GraphId{state};
}

enum class ExecutorKind : std::uint8_t { sequenced, scheduled };
enum class SchedulerKind : std::uint8_t { inline_deferred, thread_pool };

struct GraphDescriptor final {
	GraphId graph_id{};
	std::size_t requested_workers{1};
	std::size_t effective_workers{1};
	ExecutorKind executor_kind{ExecutorKind::sequenced};
	SchedulerKind scheduler_kind{SchedulerKind::inline_deferred};
	RootDescriptor root{};
	auto operator<=>(GraphDescriptor const&) const = default;
};

struct GraphOptions final {
	// Admission covers transient leaf scratch. Persistent graph results are owned
	// and budgeted by each numerical plan before submission.
	std::size_t transient_workspace_capacity{
			std::numeric_limits<std::size_t>::max()};
	execution::BlockExecution weiss_blocks{};
	auto operator<=>(GraphOptions const&) const = default;
};

enum class GraphEventKind : std::uint8_t {
	graph_start,
	graph_finish,
	task_submit,
	task_start,
	task_finish,
	task_skip,
	edge,
};

enum class SemanticNode : std::uint8_t {
	request_validation,
	remez_approximation,
	target_materialize,
	target_prepare,
	support_normalize,
	norm_batch,
	norm_batch_join,
	weiss_pointwise,
	weiss_pointwise_join,
	weiss_interpolate,
	weiss_residual,
	weiss_certify,
	nlft_forward,
	nlft_forward_join,
	nlft_inverse_upper,
	nlft_inverse_midpoint,
	nlft_inverse_lower,
	nlft_inverse_output,
	reconstruction_fast,
	reconstruction_certified,
	reconstruction_join,
	phase_lowering,
	control_lowering,
	report_seal,
};

enum class GraphEventOutcome : std::uint8_t {
	none,
	success,
	body_failure,
	infrastructure_failure,
	dependency_failure,
};

struct GraphEvent final {
	GraphEventKind kind{};
	GraphId graph_id{};
	NodeId subject{};
	NodeId peer{};
	bool has_peer{};
	SemanticNode semantic{};
	GraphEventOutcome outcome{};
	std::uint64_t correlation_id{};
	std::uint64_t edge_id{};
	RootDescriptor root{};
	std::size_t requested_workers{1};
	std::size_t effective_workers{1};
	ExecutorKind executor_kind{ExecutorKind::sequenced};
	SchedulerKind scheduler_kind{SchedulerKind::inline_deferred};
	std::size_t logical_work{};
	std::size_t resource_bytes{};
	bool has_logical_work{};
	bool has_resource_bytes{};
};

static_assert(std::is_trivially_copyable_v<GraphEvent>);

class NoopObserver final {
 public:
	constexpr auto operator()(GraphEvent) const noexcept -> void {}
};

template <typename Observer>
concept GraphObserver = std::move_constructible<Observer> &&
                        requires(Observer& observer, GraphEvent event) {
													{ observer(event) } noexcept -> std::same_as<void>;
												};

struct GraphEventMetrics final {
	std::size_t logical_work{};
	std::size_t resource_bytes{};
	bool has_logical_work{};
	bool has_resource_bytes{};
};

[[nodiscard]] constexpr auto transient_resource_metrics(
		std::size_t resource_bytes) noexcept -> GraphEventMetrics {
	return {.resource_bytes = resource_bytes, .has_resource_bytes = true};
}

[[nodiscard]] constexpr auto overlay_completion_metrics(
		GraphEventMetrics base,
		GraphEventMetrics completion) noexcept -> GraphEventMetrics {
	// Resource bytes are the gate-admission weight frozen at submission. A
	// successful result may add exact work evidence, but cannot rewrite that
	// already-observed resource contract.
	if (completion.has_logical_work) {
		base.logical_work = completion.logical_work;
		base.has_logical_work = true;
	}
	return base;
}

enum class InfrastructureFailureKind : std::uint8_t {
	workspace_limit,
	invalid_block_policy,
	index_overflow,
	floating_environment_capture,
	floating_environment_install,
	floating_environment_restore,
	allocation_failure,
	length_error,
	unexpected_exception,
};

struct InfrastructureFailure final {
	InfrastructureFailureKind kind{};
	std::size_t requested{};
	std::size_t available{};
	auto operator<=>(InfrastructureFailure const&) const = default;
};

template <typename BodyError>
class IndexedFailure final {
 public:
	IndexedFailure(NodeId source, BodyError error)
			: node{source}, cause_{std::in_place_index<0>, std::move(error)} {}
	IndexedFailure(NodeId source, InfrastructureFailure error)
			: node{source}, cause_{std::in_place_index<1>, std::move(error)} {}

	[[nodiscard]] auto body_error() const noexcept -> BodyError const* {
		return std::get_if<0>(&cause_);
	}
	[[nodiscard]] auto body_error() noexcept -> BodyError* {
		return std::get_if<0>(&cause_);
	}
	[[nodiscard]] auto infrastructure_error() const noexcept
			-> InfrastructureFailure const* {
		return std::get_if<1>(&cause_);
	}
	[[nodiscard]] auto infrastructure_error() noexcept -> InfrastructureFailure* {
		return std::get_if<1>(&cause_);
	}

	NodeId node{};

	friend auto operator==(IndexedFailure const&, IndexedFailure const&) -> bool
		requires std::equality_comparable<BodyError>
	= default;

 private:
	std::variant<BodyError, InfrastructureFailure> cause_;
};

template <typename Value, typename BodyError>
using NodeResult = std::expected<Value, IndexedFailure<BodyError>>;

template <typename Value, typename BodyError>
using NodeTask = hpx::future<NodeResult<Value, BodyError>>;

namespace implementation {

template <typename Type>
struct NodeTaskTraits;

template <typename Value, typename BodyError>
struct NodeTaskTraits<
		hpx::future<std::expected<Value, IndexedFailure<BodyError>>>>
		final {
	using value_type = Value;
	using error_type = BodyError;
};

template <typename Type>
concept NodeTaskType = requires {
	typename NodeTaskTraits<std::remove_cvref_t<Type>>::value_type;
	typename NodeTaskTraits<std::remove_cvref_t<Type>>::error_type;
};

}  // namespace implementation

template <typename Value, typename BodyError>
struct IndexedNodeTask final {
	NodeId node{};
	NodeTask<Value, BodyError> task;

	IndexedNodeTask(NodeId source, NodeTask<Value, BodyError> submitted)
			: node{source}, task{std::move(submitted)} {}
	IndexedNodeTask(IndexedNodeTask const&) = delete;
	auto operator=(IndexedNodeTask const&) -> IndexedNodeTask& = delete;
	IndexedNodeTask(IndexedNodeTask&&) noexcept = default;
	auto operator=(IndexedNodeTask&&) noexcept -> IndexedNodeTask& = default;
};

template <typename Value, typename BodyError>
using SharedNodeResult =
		std::expected<std::shared_ptr<Value const>, IndexedFailure<BodyError>>;

template <typename Value, typename BodyError>
struct SharedIndexedNodeTask final {
	NodeId node{};
	hpx::shared_future<SharedNodeResult<Value, BodyError>> task;
};

namespace implementation {

using NativeFloatingEnvironment =
		utils::floating_point::NativeFloatingEnvironment;

class FloatingEnvironmentScope final {
 public:
	explicit FloatingEnvironmentScope(
			NativeFloatingEnvironment const& requested) noexcept {
		auto captured = NativeFloatingEnvironment::capture();
		if (!captured) {
			failure_ = InfrastructureFailure{
					.kind = InfrastructureFailureKind::floating_environment_capture};
			return;
		}
		worker_ = std::move(*captured);
		if (!requested.install()) {
			failure_ = InfrastructureFailure{
					.kind = InfrastructureFailureKind::floating_environment_install};
			static_cast<void>(worker_->install());
			return;
		}
		active_ = true;
	}

	FloatingEnvironmentScope(FloatingEnvironmentScope const&) = delete;
	auto operator=(FloatingEnvironmentScope const&)
			-> FloatingEnvironmentScope& = delete;
	~FloatingEnvironmentScope() { static_cast<void>(restore()); }

	[[nodiscard]] auto ready() const noexcept -> bool {
		return !failure_.has_value();
	}
	[[nodiscard]] auto failure() const noexcept
			-> std::optional<InfrastructureFailure> const& {
		return failure_;
	}
	[[nodiscard]] auto restore() noexcept -> bool {
		if (!active_) {
			return !failure_.has_value();
		}
		active_ = false;
		if (worker_->install()) {
			return true;
		}
		failure_ = InfrastructureFailure{
				.kind = InfrastructureFailureKind::floating_environment_restore};
		return false;
	}

 private:
	std::optional<NativeFloatingEnvironment> worker_;
	std::optional<InfrastructureFailure> failure_;
	bool active_{};
};

template <typename Scope>
concept FloatingEnvironmentScopePolicy =
		std::constructible_from<Scope, NativeFloatingEnvironment const&> &&
		requires(Scope& scope, Scope const& const_scope) {
			{ const_scope.ready() } noexcept -> std::same_as<bool>;
			{
				const_scope.failure()
			} noexcept -> std::same_as<std::optional<InfrastructureFailure> const&>;
			{ scope.restore() } noexcept -> std::same_as<bool>;
		};

template <FloatingEnvironmentScopePolicy Scope>
[[nodiscard]] auto restore_failure(Scope const& scope) noexcept
		-> InfrastructureFailure {
	return scope.failure().value_or(InfrastructureFailure{
			.kind = InfrastructureFailureKind::floating_environment_restore});
}

template <typename Type>
struct ExpectedTraits;

template <typename Value, typename Error>
struct ExpectedTraits<std::expected<Value, Error>> final {
	using value_type = Value;
	using error_type = Error;
};

template <typename Type>
concept ExpectedResult = requires {
	typename ExpectedTraits<std::remove_cvref_t<Type>>::value_type;
	typename ExpectedTraits<std::remove_cvref_t<Type>>::error_type;
};

[[nodiscard]] inline auto classify_current_exception() noexcept
		-> InfrastructureFailure {
	try {
		throw;
	} catch (std::bad_alloc const&) {
		return {.kind = InfrastructureFailureKind::allocation_failure};
	} catch (std::length_error const&) {
		return {.kind = InfrastructureFailureKind::length_error};
	} catch (...) {
		return {.kind = InfrastructureFailureKind::unexpected_exception};
	}
}

[[nodiscard]] constexpr auto correlation_id(GraphId graph, NodeId node) noexcept
		-> std::uint64_t {
	auto result = stable_mix(graph.value, static_cast<std::uint64_t>(node.stage));
	return stable_mix(result, node.index);
}

[[nodiscard]] constexpr auto edge_id(GraphId graph,
                                     NodeId source,
                                     NodeId target) noexcept -> std::uint64_t {
	auto result =
			stable_mix(graph.value, static_cast<std::uint64_t>(source.stage));
	result = stable_mix(result, source.index);
	result = stable_mix(result, static_cast<std::uint64_t>(target.stage));
	return stable_mix(result, target.index);
}

}  // namespace implementation

class AsyncWeightedGate final {
 private:
	struct State;
	struct Request;

 public:
	class Lease final {
	 public:
		Lease(Lease const&) = delete;
		auto operator=(Lease const&) -> Lease& = delete;
		Lease(Lease&& other) noexcept
				: state_{std::move(other.state_)},
					weight_{std::exchange(other.weight_, 0)} {}
		auto operator=(Lease&& other) noexcept -> Lease& {
			if (this != &other) {
				release();
				state_ = std::move(other.state_);
				weight_ = std::exchange(other.weight_, 0);
			}
			return *this;
		}
		~Lease() { release(); }

		auto release() noexcept -> void;
		[[nodiscard]] auto weight() const noexcept -> std::size_t {
			return weight_;
		}

	 private:
		friend class AsyncWeightedGate;
		Lease(std::shared_ptr<State> state, std::size_t weight) noexcept
				: state_{std::move(state)}, weight_{weight} {}
		std::shared_ptr<State> state_;
		std::size_t weight_{};
	};

	using Admission = std::expected<Lease, InfrastructureFailure>;

	explicit AsyncWeightedGate(std::size_t capacity)
			: state_{std::make_shared<State>(capacity)} {}

	[[nodiscard]] auto acquire(std::size_t weight) const
			-> hpx::future<Admission>;
	[[nodiscard]] auto capacity() const noexcept -> std::size_t {
		return state_->capacity;
	}
	[[nodiscard]] auto available() const noexcept -> std::size_t {
		auto lock = std::scoped_lock{state_->mutex};
		return state_->available;
	}
	[[nodiscard]] auto high_water() const noexcept -> std::size_t {
		auto lock = std::scoped_lock{state_->mutex};
		return state_->high_water;
	}

 private:
	struct Request final {
		explicit Request(std::size_t requested) : weight{requested} {}
		std::size_t weight{};
		hpx::promise<Admission> promise;
	};
	struct State final {
		explicit State(std::size_t limit) : capacity{limit}, available{limit} {}
		std::size_t capacity{};
		std::size_t available{};
		std::size_t high_water{};
		bool draining{};
		std::mutex mutex;
		std::deque<std::shared_ptr<Request>> pending;
	};

	static auto drain(std::shared_ptr<State> const& state) noexcept -> void;
	static auto release(std::shared_ptr<State> state, std::size_t weight) noexcept
			-> void;
	std::shared_ptr<State> state_;
};

inline auto AsyncWeightedGate::Lease::release() noexcept -> void {
	if (state_ != nullptr) {
		auto state = std::exchange(state_, {});
		auto const weight = std::exchange(weight_, 0);
		AsyncWeightedGate::release(std::move(state), weight);
	}
}

inline auto AsyncWeightedGate::acquire(std::size_t weight) const
		-> hpx::future<Admission> {
	if (weight == 0) {
		return hpx::make_ready_future(
				Admission{Lease{std::shared_ptr<State>{}, 0}});
	}
	if (weight > state_->capacity) {
		return hpx::make_ready_future(
				Admission{std::unexpected(InfrastructureFailure{
						.kind = InfrastructureFailureKind::workspace_limit,
						.requested = weight,
						.available = state_->capacity})});
	}
	auto request = std::make_shared<Request>(weight);
	auto result = request->promise.get_future();
	auto start_drainer = false;
	{
		auto lock = std::scoped_lock{state_->mutex};
		state_->pending.push_back(request);
		if (!state_->draining) {
			state_->draining = true;
			start_drainer = true;
		}
	}
	if (start_drainer) {
		drain(state_);
	}
	return result;
}

inline auto AsyncWeightedGate::drain(
		std::shared_ptr<State> const& state) noexcept -> void {
	for (;;) {
		auto request = std::shared_ptr<Request>{};
		{
			auto lock = std::scoped_lock{state->mutex};
			if (state->pending.empty() ||
			    state->pending.front()->weight > state->available) {
				state->draining = false;
				return;
			}
			request = std::move(state->pending.front());
			state->pending.pop_front();
			state->available -= request->weight;
			state->high_water =
					std::max(state->high_water, state->capacity - state->available);
		}
		try {
			request->promise.set_value(Admission{Lease{state, request->weight}});
		} catch (...) {
			try {
				request->promise.set_exception(std::current_exception());
			} catch (...) {
			}
		}
	}
}

inline auto AsyncWeightedGate::release(std::shared_ptr<State> state,
                                       std::size_t weight) noexcept -> void {
	auto start_drainer = false;
	{
		auto lock = std::scoped_lock{state->mutex};
		state->available += weight;
		if (!state->draining) {
			state->draining = true;
			start_drainer = true;
		}
	}
	if (start_drainer) {
		drain(state);
	}
}

namespace implementation {

/**
 * Keeps one graph activity epoch alive across dynamically submitted
 * continuations.
 *
 * Every continuation acquires its lease before it is submitted and submits any
 * descendants before releasing that lease.  Consequently the epoch cannot
 * become idle between a predecessor and a dynamically created child.
 */
class GraphActivityCounter final {
	struct Epoch final {
		Epoch() : idle{promise.get_future().share()} {}
		hpx::promise<void> promise;
		hpx::shared_future<void> idle;
	};
	struct State final {
		State() : epoch{std::make_shared<Epoch>()} { epoch->promise.set_value(); }
		std::mutex mutex;
		std::size_t active{};
		std::shared_ptr<Epoch> epoch;
	};

 public:
	class Lease final {
	 public:
		Lease(Lease const&) = delete;
		auto operator=(Lease const&) -> Lease& = delete;
		Lease(Lease&&) noexcept = default;
		auto operator=(Lease&& other) noexcept -> Lease& {
			if (this != &other) {
				release();
				state_ = std::move(other.state_);
			}
			return *this;
		}
		~Lease() { release(); }
		auto complete() noexcept -> void { release(); }

	 private:
		friend class GraphActivityCounter;
		explicit Lease(std::shared_ptr<State> state) noexcept
				: state_{std::move(state)} {}
		auto release() noexcept -> void {
			if (state_ == nullptr) {
				return;
			}
			auto state = std::exchange(state_, {});
			auto completed = std::shared_ptr<Epoch>{};
			{
				auto lock = std::scoped_lock{state->mutex};
				if (--state->active == 0) {
					completed = state->epoch;
				}
			}
			if (completed != nullptr) {
				try {
					completed->promise.set_value();
				} catch (...) {
					try {
						completed->promise.set_exception(std::current_exception());
					} catch (...) {
					}
				}
			}
		}

		std::shared_ptr<State> state_;
	};

	GraphActivityCounter() : state_{std::make_shared<State>()} {}

	[[nodiscard]] auto acquire() const -> Lease {
		auto lock = std::scoped_lock{state_->mutex};
		if (state_->active == 0) {
			state_->epoch = std::make_shared<Epoch>();
		}
		++state_->active;
		return Lease{state_};
	}

	[[nodiscard]] auto idle() const -> hpx::shared_future<void> {
		auto lock = std::scoped_lock{state_->mutex};
		return state_->epoch->idle;
	}

 private:
	std::shared_ptr<State> state_;
};

}  // namespace implementation

template <GraphExecutor Executor, GraphObserver Observer = NoopObserver>
class GraphContext final {
 private:
	struct State final {
		State(Executor executor_value,
		      GraphDescriptor descriptor_value,
		      GraphOptions options,
		      Observer observer_value,
		      implementation::NativeFloatingEnvironment environment_value)
				: executor{std::move(executor_value)},
					descriptor{descriptor_value},
					observer{std::move(observer_value)},
					environment{std::move(environment_value)},
					gate{options.transient_workspace_capacity},
					weiss_blocks{options.weiss_blocks} {}
		Executor executor;
		GraphDescriptor descriptor;
		Observer observer;
		implementation::NativeFloatingEnvironment environment;
		AsyncWeightedGate gate;
		execution::BlockExecution weiss_blocks;
		implementation::GraphActivityCounter activities;
		std::atomic_bool finished{};
	};

 public:
	GraphContext(GraphContext const&) noexcept = default;
	auto operator=(GraphContext const&) noexcept -> GraphContext& = default;
	GraphContext(GraphContext&&) noexcept = default;
	auto operator=(GraphContext&&) noexcept -> GraphContext& = default;

	[[nodiscard]] auto executor() const -> Executor const& {
		return state_->executor;
	}
	[[nodiscard]] auto weiss_blocks() const noexcept
			-> execution::BlockExecution {
		return state_->weiss_blocks;
	}
	[[nodiscard]] auto descriptor() const noexcept -> GraphDescriptor const& {
		return state_->descriptor;
	}
	[[nodiscard]] auto gate() const noexcept -> AsyncWeightedGate const& {
		return state_->gate;
	}
	[[nodiscard]] auto begin_activity() const
			-> implementation::GraphActivityCounter::Lease {
		return state_->activities.acquire();
	}
	[[nodiscard]] auto when_idle() const -> hpx::shared_future<void> {
		return state_->activities.idle();
	}
	[[nodiscard]] auto environment() const noexcept
			-> implementation::NativeFloatingEnvironment const& {
		return state_->environment;
	}

	auto observe(GraphEventKind kind,
	             NodeId subject,
	             SemanticNode semantic,
	             GraphEventOutcome outcome = GraphEventOutcome::none,
	             std::optional<NodeId> peer = std::nullopt,
	             GraphEventMetrics metrics = {}) const noexcept -> void {
		auto const event = GraphEvent{
				.kind = kind,
				.graph_id = state_->descriptor.graph_id,
				.subject = subject,
				.peer = peer.value_or(NodeId{}),
				.has_peer = peer.has_value(),
				.semantic = semantic,
				.outcome = outcome,
				.correlation_id = implementation::correlation_id(
						state_->descriptor.graph_id, subject),
				.edge_id = peer ? implementation::edge_id(state_->descriptor.graph_id,
				                                          *peer, subject)
				                : std::uint64_t{},
				.root = state_->descriptor.root,
				.requested_workers = state_->descriptor.requested_workers,
				.effective_workers = state_->descriptor.effective_workers,
				.executor_kind = state_->descriptor.executor_kind,
				.scheduler_kind = state_->descriptor.scheduler_kind,
				.logical_work = metrics.logical_work,
				.resource_bytes = metrics.resource_bytes,
				.has_logical_work = metrics.has_logical_work,
				.has_resource_bytes = metrics.has_resource_bytes};
		if constexpr (std::same_as<Observer, NoopObserver>) {
			state_->observer(event);
		} else {
			// Instrumentation is outside numerical authority. Preserve the complete
			// native environment so an observer cannot change a later task or a lane
			// awakened synchronously by resource release. The Noop production path
			// remains branch- and syscall-free.
			auto environment = implementation::NativeFloatingEnvironment::capture();
			if (!environment) {
				std::terminate();
			}
			state_->observer(event);
			if (!environment->install()) {
				std::terminate();
			}
		}
	}

	auto finish(NodeId root,
	            GraphEventOutcome outcome =
	                GraphEventOutcome::success) const noexcept -> void {
		auto expected = false;
		if (state_->finished.compare_exchange_strong(expected, true,
		                                             std::memory_order_relaxed)) {
			observe(GraphEventKind::graph_finish, root, SemanticNode::report_seal,
			        outcome);
		}
	}

 private:
	template <GraphExecutor E, GraphObserver O>
	friend auto make_graph_context(E, GraphDescriptor, GraphOptions, O)
			-> std::expected<GraphContext<E, O>, InfrastructureFailure>;
	explicit GraphContext(std::shared_ptr<State> state) noexcept
			: state_{std::move(state)} {}
	std::shared_ptr<State> state_;
};

template <GraphExecutor Executor, GraphObserver Observer = NoopObserver>
[[nodiscard]] auto make_graph_context(Executor executor,
                                      GraphDescriptor descriptor,
                                      GraphOptions options = {},
                                      Observer observer = {})
		-> std::expected<GraphContext<Executor, Observer>, InfrastructureFailure> {
	auto environment = implementation::NativeFloatingEnvironment::capture();
	if (!environment) {
		return std::unexpected(InfrastructureFailure{
				.kind = InfrastructureFailureKind::floating_environment_capture});
	}
	if constexpr (std::same_as<Executor, ScheduledExecutor>) {
		descriptor.executor_kind = ExecutorKind::scheduled;
		descriptor.scheduler_kind = SchedulerKind::thread_pool;
	} else {
		descriptor.executor_kind = ExecutorKind::sequenced;
		descriptor.scheduler_kind = SchedulerKind::inline_deferred;
		descriptor.effective_workers = 1;
	}
	try {
		auto state =
				std::make_shared<typename GraphContext<Executor, Observer>::State>(
						std::move(executor), descriptor, options, std::move(observer),
						std::move(*environment));
		auto result = GraphContext<Executor, Observer>{std::move(state)};
		result.observe(GraphEventKind::graph_start,
		               NodeId{.stage = StageId::validation},
		               SemanticNode::request_validation);
		return result;
	} catch (...) {
		return std::unexpected(implementation::classify_current_exception());
	}
}

template <GraphExecutor Executor, GraphObserver Observer = NoopObserver>
[[nodiscard]] auto make_graph_context(Executor executor,
                                      RootDescriptor root,
                                      std::size_t requested_workers,
                                      std::size_t effective_workers,
                                      GraphOptions options = {},
                                      Observer observer = {})
		-> std::expected<GraphContext<Executor, Observer>, InfrastructureFailure> {
	return make_graph_context(
			std::move(executor),
			GraphDescriptor{.graph_id = derive_graph_id(root),
			                .requested_workers = requested_workers,
			                .effective_workers = effective_workers,
			                .root = root},
			options, std::move(observer));
}

namespace implementation {

template <typename Function, typename... Arguments>
using LeafBody =
		std::invoke_result_t<std::decay_t<Function>&, std::decay_t<Arguments>&&...>;

template <typename Body>
using LeafValue =
		typename ExpectedTraits<std::remove_cvref_t<Body>>::value_type;

template <typename Body>
using LeafError =
		typename ExpectedTraits<std::remove_cvref_t<Body>>::error_type;

struct PreserveGraphEventMetrics final {
	GraphEventMetrics metrics;

	template <typename Body>
	[[nodiscard]] constexpr auto operator()(Body const&) const noexcept
			-> GraphEventMetrics {
		return metrics;
	}
};

template <typename Projection, typename Body>
concept CompletionMetricsProjection =
		std::constructible_from<std::decay_t<Projection>, Projection> &&
		std::is_nothrow_invocable_r_v<GraphEventMetrics,
		                              std::decay_t<Projection> const&,
		                              Body const&>;

template <typename EnvironmentScope = FloatingEnvironmentScope,
          typename Context,
          typename CompletionMetrics,
          typename Function,
          typename... Arguments>
	requires FloatingEnvironmentScopePolicy<EnvironmentScope> &&
	         ExpectedResult<LeafBody<Function, Arguments...>> &&
	         CompletionMetricsProjection<CompletionMetrics,
	                                     LeafBody<Function, Arguments...>>
[[nodiscard]] auto make_leaf_operation(Context const& context,
                                       NodeId node,
                                       SemanticNode semantic,
                                       GraphEventMetrics metrics,
                                       CompletionMetrics&& completion_metrics,
                                       Function&& function,
                                       Arguments&&... arguments) {
	using Body = LeafBody<Function, Arguments...>;
	using Value = LeafValue<Body>;
	using Error = LeafError<Body>;
	using Result = NodeResult<Value, Error>;
	auto activity = context.begin_activity();
	context.observe(GraphEventKind::task_submit, node, semantic,
	                GraphEventOutcome::none, std::nullopt, metrics);
	return [context, node, semantic, metrics, activity = std::move(activity),
	        completion_metrics =
	            std::decay_t<CompletionMetrics>{
									std::forward<CompletionMetrics>(completion_metrics)},
	        function = std::decay_t<Function>{std::forward<Function>(function)},
	        arguments =
	            std::tuple<std::decay_t<Arguments>...>{
									std::forward<Arguments>(arguments)...}](
						 AsyncWeightedGate::Admission admitted) mutable -> Result {
		[[maybe_unused]] auto activity_completion = std::move(activity);
		if (!admitted) {
			context.observe(GraphEventKind::task_finish, node, semantic,
			                GraphEventOutcome::infrastructure_failure, std::nullopt,
			                metrics);
			return std::unexpected(
					IndexedFailure<Error>{node, std::move(admitted.error())});
		}

		auto lease = std::move(*admitted);
		context.observe(GraphEventKind::task_start, node, semantic,
		                GraphEventOutcome::none, std::nullopt, metrics);
		auto environment = EnvironmentScope{context.environment()};
		if (!environment.ready()) {
			context.observe(GraphEventKind::task_finish, node, semantic,
			                GraphEventOutcome::infrastructure_failure, std::nullopt,
			                metrics);
			lease.release();
			return std::unexpected(
					IndexedFailure<Error>{node, *environment.failure()});
		}

		try {
			auto body = std::apply(
					[&function](auto&... values) {
						return std::invoke(function, std::move(values)...);
					},
					arguments);
			auto const finish_metrics = overlay_completion_metrics(
					metrics,
					std::invoke(std::as_const(completion_metrics), std::as_const(body)));
			auto result = [&]() -> Result {
				if (!body) {
					return std::unexpected(
							IndexedFailure<Error>{node, std::move(body.error())});
				}
				if constexpr (std::is_void_v<Value>) {
					return {};
				} else {
					return Result{std::move(*body)};
				}
			}();
			auto const restored = environment.restore();
			if (!restored && result) {
				context.observe(GraphEventKind::task_finish, node, semantic,
				                GraphEventOutcome::infrastructure_failure, std::nullopt,
				                finish_metrics);
				lease.release();
				return std::unexpected(
						IndexedFailure<Error>{node, restore_failure(environment)});
			}
			context.observe(
					GraphEventKind::task_finish, node, semantic,
					result ? GraphEventOutcome::success : GraphEventOutcome::body_failure,
					std::nullopt, finish_metrics);
			lease.release();
			return result;
		} catch (...) {
			auto failure = classify_current_exception();
			if (!environment.restore()) {
				failure = restore_failure(environment);
			}
			context.observe(GraphEventKind::task_finish, node, semantic,
			                GraphEventOutcome::infrastructure_failure, std::nullopt,
			                metrics);
			lease.release();
			return std::unexpected(IndexedFailure<Error>{node, failure});
		}
	};
}

template <typename EnvironmentScope = FloatingEnvironmentScope,
          typename Context,
          typename CompletionMetrics,
          typename Function,
          typename... Arguments>
	requires FloatingEnvironmentScopePolicy<EnvironmentScope> &&
	         ExpectedResult<LeafBody<Function, Arguments...>> &&
	         CompletionMetricsProjection<CompletionMetrics,
	                                     LeafBody<Function, Arguments...>>
[[nodiscard]] auto submit_leaf_impl(Context const& context,
                                    NodeId node,
                                    SemanticNode semantic,
                                    GraphEventMetrics metrics,
                                    CompletionMetrics&& completion_metrics,
                                    Function&& function,
                                    Arguments&&... arguments)
		-> NodeTask<LeafValue<LeafBody<Function, Arguments...>>,
		            LeafError<LeafBody<Function, Arguments...>>> {
	auto operation = make_leaf_operation<EnvironmentScope>(
			context, node, semantic, metrics,
			std::forward<CompletionMetrics>(completion_metrics),
			std::forward<Function>(function), std::forward<Arguments>(arguments)...);
	auto admission = context.gate().acquire(
			metrics.has_resource_bytes ? metrics.resource_bytes : 0U);
	return hpx::dataflow(context.executor(),
	                     hpx::unwrapping(std::move(operation)),
	                     std::move(admission));
}

}  // namespace implementation

template <GraphExecutor Executor,
          GraphObserver Observer,
          typename Function,
          typename... Arguments>
	requires implementation::ExpectedResult<
			implementation::LeafBody<Function, Arguments...>>
[[nodiscard]] auto submit_leaf(GraphContext<Executor, Observer> const& context,
                               NodeId node,
                               SemanticNode semantic,
                               GraphEventMetrics metrics,
                               Function&& function,
                               Arguments&&... arguments) {
	return implementation::submit_leaf_impl(
			context, node, semantic, metrics,
			implementation::PreserveGraphEventMetrics{metrics},
			std::forward<Function>(function), std::forward<Arguments>(arguments)...);
}

template <GraphExecutor Executor,
          GraphObserver Observer,
          typename Function,
          typename... Arguments>
	requires implementation::ExpectedResult<
			implementation::LeafBody<Function, Arguments...>>
[[nodiscard]] auto submit_leaf(GraphContext<Executor, Observer> const& context,
                               NodeId node,
                               SemanticNode semantic,
                               std::size_t weight,
                               Function&& function,
                               Arguments&&... arguments) {
	return submit_leaf(
			context, node, semantic, transient_resource_metrics(weight),
			std::forward<Function>(function), std::forward<Arguments>(arguments)...);
}

template <GraphExecutor Executor,
          GraphObserver Observer,
          typename CompletionMetrics,
          typename Function,
          typename... Arguments>
	requires implementation::ExpectedResult<
							 implementation::LeafBody<Function, Arguments...>> &&
	         implementation::CompletionMetricsProjection<
							 CompletionMetrics,
							 implementation::LeafBody<Function, Arguments...>>
[[nodiscard]] auto submit_leaf_with_completion_metrics(
		GraphContext<Executor, Observer> const& context,
		NodeId node,
		SemanticNode semantic,
		GraphEventMetrics metrics,
		CompletionMetrics&& completion_metrics,
		Function&& function,
		Arguments&&... arguments) {
	return implementation::submit_leaf_impl(
			context, node, semantic, metrics,
			std::forward<CompletionMetrics>(completion_metrics),
			std::forward<Function>(function), std::forward<Arguments>(arguments)...);
}

template <GraphExecutor Executor,
          GraphObserver Observer,
          typename PredecessorValue,
          typename Error,
          typename CompletionMetrics,
          typename Function>
	requires std::invocable<std::decay_t<Function>&, PredecessorValue&&> &&
	         implementation::ExpectedResult<
							 std::invoke_result_t<std::decay_t<Function>&,
							                      PredecessorValue&&>> &&
	         std::same_as<
							 Error,
							 typename implementation::ExpectedTraits<std::remove_cvref_t<
									 std::invoke_result_t<std::decay_t<Function>&,
									                      PredecessorValue&&>>>::error_type> &&
	         implementation::CompletionMetricsProjection<
							 CompletionMetrics,
							 std::invoke_result_t<std::decay_t<Function>&,
							                      PredecessorValue&&>>
[[nodiscard]] auto dataflow_leaf_with_completion_metrics(
		GraphContext<Executor, Observer> const& context,
		NodeId node,
		SemanticNode semantic,
		GraphEventMetrics metrics,
		IndexedNodeTask<PredecessorValue, Error> predecessor,
		CompletionMetrics&& completion_metrics,
		Function&& function) {
	using Body =
			std::invoke_result_t<std::decay_t<Function>&, PredecessorValue&&>;
	using Value = typename implementation::ExpectedTraits<Body>::value_type;
	using Result = NodeResult<Value, Error>;
	auto const predecessor_node = predecessor.node;

	auto activity = context.begin_activity();
	context.observe(GraphEventKind::edge, node, semantic, GraphEventOutcome::none,
	                predecessor_node);
	auto continuation =
			[context, node, predecessor_node, semantic, metrics,
			 activity = std::move(activity),
			 completion_metrics =
			     std::decay_t<CompletionMetrics>{
							 std::forward<CompletionMetrics>(completion_metrics)},
			 function = std::decay_t<Function>{std::forward<Function>(function)}](
					NodeTask<PredecessorValue, Error> completed) mutable
			-> NodeTask<Value, Error> {
		[[maybe_unused]] auto activity_completion = std::move(activity);
		auto ready = [&]() -> NodeResult<PredecessorValue, Error> {
			try {
				return completed.get();
			} catch (...) {
				return std::unexpected(IndexedFailure<Error>{
						predecessor_node, implementation::classify_current_exception()});
			}
		}();
		if (!ready) {
			context.observe(GraphEventKind::task_skip, node, semantic,
			                GraphEventOutcome::dependency_failure, predecessor_node);
			return hpx::make_ready_future(
					Result{std::unexpected(std::move(ready.error()))});
		}
		return submit_leaf_with_completion_metrics(
				context, node, semantic, metrics, std::move(completion_metrics),
				[function = std::move(function), value = std::move(*ready)]() mutable
						-> Body { return std::invoke(function, std::move(value)); });
	};
	auto nested = hpx::dataflow(context.executor(), std::move(continuation),
	                            std::move(predecessor.task));
	return NodeTask<Value, Error>{std::move(nested)};
}

template <GraphExecutor Executor,
          GraphObserver Observer,
          typename PredecessorValue,
          typename Error,
          typename Function>
	requires std::invocable<std::decay_t<Function>&, PredecessorValue&&> &&
	         implementation::ExpectedResult<
							 std::invoke_result_t<std::decay_t<Function>&,
							                      PredecessorValue&&>> &&
	         std::same_as<
							 Error,
							 typename implementation::ExpectedTraits<std::remove_cvref_t<
									 std::invoke_result_t<std::decay_t<Function>&,
									                      PredecessorValue&&>>>::error_type>
[[nodiscard]] auto dataflow_leaf(
		GraphContext<Executor, Observer> const& context,
		NodeId node,
		SemanticNode semantic,
		GraphEventMetrics metrics,
		IndexedNodeTask<PredecessorValue, Error> predecessor,
		Function&& function) {
	return dataflow_leaf_with_completion_metrics(
			context, node, semantic, metrics, std::move(predecessor),
			implementation::PreserveGraphEventMetrics{metrics},
			std::forward<Function>(function));
}

template <GraphExecutor Executor,
          GraphObserver Observer,
          typename PredecessorValue,
          typename Error,
          typename Function>
	requires std::invocable<std::decay_t<Function>&, PredecessorValue&&> &&
	         implementation::ExpectedResult<
							 std::invoke_result_t<std::decay_t<Function>&,
							                      PredecessorValue&&>> &&
	         std::same_as<
							 Error,
							 typename implementation::ExpectedTraits<std::remove_cvref_t<
									 std::invoke_result_t<std::decay_t<Function>&,
									                      PredecessorValue&&>>>::error_type>
[[nodiscard]] auto dataflow_leaf(
		GraphContext<Executor, Observer> const& context,
		NodeId node,
		SemanticNode semantic,
		std::size_t weight,
		IndexedNodeTask<PredecessorValue, Error> predecessor,
		Function&& function) {
	return dataflow_leaf(
			context, node, semantic, transient_resource_metrics(weight),
			std::move(predecessor), std::forward<Function>(function));
}

template <GraphExecutor Executor,
          GraphObserver Observer,
          typename PredecessorValue,
          typename Error,
          typename Planner>
	requires std::invocable<std::decay_t<Planner>&, PredecessorValue&&> &&
	         implementation::NodeTaskType<
							 std::invoke_result_t<std::decay_t<Planner>&,
							                      PredecessorValue&&>> &&
	         std::same_as<
							 Error,
							 typename implementation::NodeTaskTraits<std::remove_cvref_t<
									 std::invoke_result_t<std::decay_t<Planner>&,
									                      PredecessorValue&&>>>::error_type>
[[nodiscard]] auto dataflow_subgraph(
		GraphContext<Executor, Observer> const& context,
		NodeId planner_node,
		SemanticNode semantic,
		IndexedNodeTask<PredecessorValue, Error> predecessor,
		Planner&& planner) {
	using Task = std::remove_cvref_t<
			std::invoke_result_t<std::decay_t<Planner>&, PredecessorValue&&>>;
	using Value = typename implementation::NodeTaskTraits<Task>::value_type;
	using Result = NodeResult<Value, Error>;
	auto const predecessor_node = predecessor.node;

	auto activity = context.begin_activity();
	// The planner may only validate integer resource state and submit
	// descendants; it does not inherit a leaf fenv scope or transient-workspace
	// lease.
	context.observe(GraphEventKind::edge, planner_node, semantic,
	                GraphEventOutcome::none, predecessor_node);
	auto continuation =
			[context, planner_node, predecessor_node, semantic,
			 activity = std::move(activity),
			 planner = std::decay_t<Planner>{std::forward<Planner>(planner)}](
					NodeTask<PredecessorValue, Error> completed) mutable
			-> NodeTask<Value, Error> {
		[[maybe_unused]] auto activity_completion = std::move(activity);
		auto ready = [&]() -> NodeResult<PredecessorValue, Error> {
			try {
				return completed.get();
			} catch (...) {
				return std::unexpected(IndexedFailure<Error>{
						predecessor_node, implementation::classify_current_exception()});
			}
		}();
		if (!ready) {
			context.observe(GraphEventKind::task_skip, planner_node, semantic,
			                GraphEventOutcome::dependency_failure, predecessor_node);
			return hpx::make_ready_future(
					Result{std::unexpected(std::move(ready.error()))});
		}

		context.observe(GraphEventKind::task_submit, planner_node, semantic);
		context.observe(GraphEventKind::task_start, planner_node, semantic);
		try {
			auto child = std::invoke(planner, std::move(*ready));
			if (!child.valid()) {
				context.observe(GraphEventKind::task_finish, planner_node, semantic,
				                GraphEventOutcome::infrastructure_failure);
				return hpx::make_ready_future(
						Result{std::unexpected(IndexedFailure<Error>{
								planner_node,
								InfrastructureFailure{
										.kind =
												InfrastructureFailureKind::unexpected_exception}})});
			}
			context.observe(GraphEventKind::task_finish, planner_node, semantic,
			                GraphEventOutcome::success);
			return child;
		} catch (...) {
			context.observe(GraphEventKind::task_finish, planner_node, semantic,
			                GraphEventOutcome::infrastructure_failure);
			return hpx::make_ready_future(
					Result{std::unexpected(IndexedFailure<Error>{
							planner_node, implementation::classify_current_exception()})});
		}
	};
	auto nested = hpx::dataflow(context.executor(), std::move(continuation),
	                            std::move(predecessor.task));
	return NodeTask<Value, Error>{std::move(nested)};
}

template <GraphExecutor Executor,
          GraphObserver Observer,
          typename Value,
          typename FromError,
          typename Mapper>
	requires std::invocable<std::decay_t<Mapper>&, FromError&&>
[[nodiscard]] auto map_indexed_error(
		GraphContext<Executor, Observer> const& context,
		IndexedNodeTask<Value, FromError> source,
		Mapper&& mapper) {
	using ToError = std::remove_cvref_t<
			std::invoke_result_t<std::decay_t<Mapper>&, FromError&&>>;
	using Result = NodeResult<Value, ToError>;
	auto const source_node = source.node;
	auto activity = context.begin_activity();
	auto mapped = hpx::dataflow(
			context.executor(),
			[source_node, activity = std::move(activity),
			 mapper = std::decay_t<Mapper>{std::forward<Mapper>(mapper)}](
					NodeTask<Value, FromError> completed) mutable -> Result {
				[[maybe_unused]] auto activity_completion = std::move(activity);
				try {
					auto ready = completed.get();
					if (ready) {
						if constexpr (std::is_void_v<Value>) {
							return {};
						} else {
							return std::move(*ready);
						}
					}

					auto const failure_node = ready.error().node;
					if (auto* body = ready.error().body_error(); body != nullptr) {
						try {
							return std::unexpected(IndexedFailure<ToError>{
									failure_node, std::invoke(mapper, std::move(*body))});
						} catch (...) {
							return std::unexpected(IndexedFailure<ToError>{
									failure_node, implementation::classify_current_exception()});
						}
					}
					return std::unexpected(IndexedFailure<ToError>{
							failure_node, std::move(*ready.error().infrastructure_error())});
				} catch (...) {
					return std::unexpected(IndexedFailure<ToError>{
							source_node, implementation::classify_current_exception()});
				}
			},
			std::move(source.task));
	return IndexedNodeTask<Value, ToError>{source_node, std::move(mapped)};
}

template <GraphExecutor Executor,
          GraphObserver Observer,
          typename Value,
          typename Error>
[[nodiscard]] auto share_immutable(
		GraphContext<Executor, Observer> const& context,
		IndexedNodeTask<Value, Error> source)
		-> SharedIndexedNodeTask<Value, Error> {
	auto const source_node = source.node;
	auto activity = context.begin_activity();
	auto shared = hpx::dataflow(
			context.executor(),
			[source_node,
			 activity = std::move(activity)](NodeTask<Value, Error> completed) mutable
					-> SharedNodeResult<Value, Error> {
				[[maybe_unused]] auto activity_completion = std::move(activity);
				try {
					auto ready = completed.get();
					if (!ready) {
						return std::unexpected(std::move(ready.error()));
					}
					return std::make_shared<Value const>(std::move(*ready));
				} catch (...) {
					return std::unexpected(IndexedFailure<Error>{
							source_node, implementation::classify_current_exception()});
				}
			},
			std::move(source.task));
	return {source_node, std::move(shared).share()};
}

template <GraphExecutor Executor,
          GraphObserver Observer,
          typename PredecessorValue,
          typename Error,
          typename Function>
	requires std::copy_constructible<Error> &&
	         std::invocable<std::decay_t<Function>&, PredecessorValue const&> &&
	         implementation::ExpectedResult<
							 std::invoke_result_t<std::decay_t<Function>&,
							                      PredecessorValue const&>> &&
	         std::same_as<
							 Error,
							 typename implementation::ExpectedTraits<std::remove_cvref_t<
									 std::invoke_result_t<std::decay_t<Function>&,
									                      PredecessorValue const&>>>::error_type>
[[nodiscard]] auto dataflow_shared_leaf(
		GraphContext<Executor, Observer> const& context,
		NodeId node,
		SemanticNode semantic,
		std::size_t weight,
		SharedIndexedNodeTask<PredecessorValue, Error> predecessor,
		Function&& function) {
	using Body =
			std::invoke_result_t<std::decay_t<Function>&, PredecessorValue const&>;
	using Value = typename implementation::ExpectedTraits<Body>::value_type;
	using Result = NodeResult<Value, Error>;
	auto const predecessor_node = predecessor.node;

	auto activity = context.begin_activity();
	context.observe(GraphEventKind::edge, node, semantic, GraphEventOutcome::none,
	                predecessor_node);
	auto continuation =
			[context, node, predecessor_node, semantic, weight,
			 activity = std::move(activity),
			 function = std::decay_t<Function>{std::forward<Function>(function)}](
					hpx::shared_future<SharedNodeResult<PredecessorValue, Error>>
							completed) mutable -> NodeTask<Value, Error> {
		[[maybe_unused]] auto activity_completion = std::move(activity);
		auto exceptional_failure = InfrastructureFailure{
				.kind = InfrastructureFailureKind::unexpected_exception};
		auto ready = [&]() -> SharedNodeResult<PredecessorValue, Error> const* {
			try {
				return &completed.get();
			} catch (...) {
				exceptional_failure = implementation::classify_current_exception();
				return nullptr;
			}
		}();
		if (ready == nullptr) {
			context.observe(GraphEventKind::task_skip, node, semantic,
			                GraphEventOutcome::dependency_failure, predecessor_node);
			return hpx::make_ready_future(Result{std::unexpected(
					IndexedFailure<Error>{predecessor_node, exceptional_failure})});
		}
		if (!ready->has_value()) {
			context.observe(GraphEventKind::task_skip, node, semantic,
			                GraphEventOutcome::dependency_failure, predecessor_node);
			return hpx::make_ready_future(Result{std::unexpected(ready->error())});
		}
		auto immutable_value = **ready;
		return submit_leaf(
				context, node, semantic, weight,
				[function = std::move(function),
				 immutable_value = std::move(immutable_value)]() mutable -> Body {
					return std::invoke(function, *immutable_value);
				});
	};
	auto nested = hpx::dataflow(context.executor(), std::move(continuation),
	                            std::move(predecessor.task));
	return NodeTask<Value, Error>{std::move(nested)};
}

template <GraphExecutor Executor,
          GraphObserver Observer,
          typename Value,
          typename Error>
[[nodiscard]] auto join_indexed(
		GraphContext<Executor, Observer> const& context,
		NodeId join_node,
		SemanticNode semantic,
		std::vector<IndexedNodeTask<Value, Error>> tasks)
		-> NodeTask<std::vector<Value>, Error> {
	auto activity = context.begin_activity();
	std::ranges::sort(tasks, {}, &IndexedNodeTask<Value, Error>::node);
	auto futures = std::vector<NodeTask<Value, Error>>{};
	auto nodes = std::vector<NodeId>{};
	futures.reserve(tasks.size());
	nodes.reserve(tasks.size());
	for (auto& entry : tasks) {
		context.observe(GraphEventKind::edge, join_node, semantic,
		                GraphEventOutcome::none, entry.node);
		nodes.push_back(entry.node);
		futures.push_back(std::move(entry.task));
	}
	context.observe(GraphEventKind::task_submit, join_node, semantic);
	auto all = hpx::when_all(std::move(futures));
	return hpx::dataflow(
			context.executor(),
			hpx::unwrapping([context, join_node, semantic,
			                 activity = std::move(activity),
			                 nodes = std::move(nodes)](auto completed) mutable
			                    -> NodeResult<std::vector<Value>, Error> {
				[[maybe_unused]] auto activity_completion = std::move(activity);
				context.observe(GraphEventKind::task_start, join_node, semantic);
				try {
					auto results = std::vector<NodeResult<Value, Error>>{};
					results.reserve(completed.size());
					for (auto index = std::size_t{}; index < completed.size(); ++index) {
						try {
							results.push_back(completed[index].get());
						} catch (...) {
							results.emplace_back(std::unexpected(IndexedFailure<Error>{
									nodes[index], implementation::classify_current_exception()}));
						}
					}

					auto selected = std::optional<std::size_t>{};
					for (auto index = std::size_t{}; index < results.size(); ++index) {
						if (!results[index] &&
						    (!selected || results[index].error().node <
						                      results[*selected].error().node)) {
							selected = index;
						}
					}
					if (selected) {
						context.observe(GraphEventKind::task_finish, join_node, semantic,
						                GraphEventOutcome::dependency_failure);
						return std::unexpected(std::move(results[*selected].error()));
					}

					auto values = std::vector<Value>{};
					values.reserve(results.size());
					std::ranges::transform(
							results, std::back_inserter(values),
							[](auto& result) { return std::move(*result); });
					context.observe(GraphEventKind::task_finish, join_node, semantic,
					                GraphEventOutcome::success);
					return values;
				} catch (...) {
					context.observe(GraphEventKind::task_finish, join_node, semantic,
					                GraphEventOutcome::infrastructure_failure);
					return std::unexpected(IndexedFailure<Error>{
							join_node, implementation::classify_current_exception()});
				}
			}),
			std::move(all));
}

struct BlockSpec final {
	std::size_t begin{};
	std::size_t end{};
	auto operator<=>(BlockSpec const&) const = default;
};

[[nodiscard]] inline auto make_blocks(std::size_t count, std::size_t grain)
		-> std::expected<std::vector<BlockSpec>, InfrastructureFailure> {
	if (grain == 0) {
		return std::unexpected(InfrastructureFailure{
				.kind = InfrastructureFailureKind::invalid_block_policy});
	}
	auto blocks = std::vector<BlockSpec>{};
	blocks.reserve(count / grain + static_cast<std::size_t>(count % grain != 0));
	for (auto begin = std::size_t{}; begin < count;) {
		auto const length = std::min(grain, count - begin);
		blocks.push_back(BlockSpec{.begin = begin, .end = begin + length});
		begin += length;
	}
	return blocks;
}

[[nodiscard]] inline auto valid_block_specs(
		BlockSpec domain,
		std::vector<BlockSpec> const& blocks) noexcept -> bool {
	if (domain.begin > domain.end) {
		return false;
	}
	if (blocks.empty()) {
		return domain.begin == domain.end;
	}
	if (domain.begin == domain.end || blocks.front().begin != domain.begin ||
	    blocks.back().end != domain.end) {
		return false;
	}
	for (auto index = std::size_t{}; index < blocks.size(); ++index) {
		if (blocks[index].begin >= blocks[index].end) {
			return false;
		}
		if (index != 0 && blocks[index - 1].end != blocks[index].begin) {
			return false;
		}
	}
	return true;
}

namespace implementation {

// A sender is used only inside a recoverably scheduled graph chunk. In
// particular, just/bulk/then introduces no suspension into a leaf fenv scope.
// Normalize both terminal channels before HPX make_future (whose stopped
// receiver terminates). The public API has no cancellation token.
template <typename Error, typename Sender>
[[nodiscard]] auto block_sender_future(Sender&& sender, NodeId node)
		-> NodeTask<std::monostate, Error> {
	namespace ex = hpx::execution::experimental;
	using Result = NodeResult<std::monostate, Error>;
	auto normalized = ex::upon_stopped(
			ex::upon_error(
					std::forward<Sender>(sender),
					[node](auto&& error) noexcept -> Result {
						auto failure = InfrastructureFailure{
								.kind = InfrastructureFailureKind::unexpected_exception};
						if constexpr (std::same_as<std::remove_cvref_t<decltype(error)>,
						                           std::exception_ptr>) {
							if (error) {
								try {
									std::rethrow_exception(error);
								} catch (...) {
									failure = classify_current_exception();
								}
							}
						}
						return std::unexpected(IndexedFailure<Error>{node, failure});
					}),
			[node]() noexcept -> Result {
				return std::unexpected(IndexedFailure<Error>{
						node,
						InfrastructureFailure{
								.kind = InfrastructureFailureKind::unexpected_exception}});
			});
	return ex::make_future(std::move(normalized));
}

struct BlockSubmission final {
	template <typename Executor, typename Function>
	[[nodiscard]] auto operator()(Executor const& executor,
	                              Function&& function) const {
		return hpx::async(executor, std::forward<Function>(function));
	}
};

struct BlockContinuations final {
	template <typename Function, typename Task>
	[[nodiscard]] auto collect(Function&& function, Task&& task) const {
		// launch::sync may defer to an HPX worker on a non-HPX thread. This
		// bookkeeping must also work at a sequenced boundary without a runtime.
		return hpx::dataflow(hpx::execution::sequenced_executor{},
		                     std::forward<Function>(function),
		                     std::forward<Task>(task));
	}

	template <typename Function, typename Task, typename Idle>
	[[nodiscard]] auto publish(Function&& function,
	                           Task&& task,
	                           Idle&& idle) const {
		return hpx::dataflow(hpx::execution::sequenced_executor{},
		                     std::forward<Function>(function),
		                     std::forward<Task>(task), std::forward<Idle>(idle));
	}
};

template <GraphExecutor Executor,
          GraphObserver Observer,
          typename Function,
          typename Submission = BlockSubmission,
          typename Continuations = BlockContinuations>
[[nodiscard]] auto submit_inline_bulk_blocks(
		GraphContext<Executor, Observer> const& context,
		StageId stage,
		std::size_t first_index,
		SemanticNode leaf_semantic,
		NodeId join_node,
		SemanticNode join_semantic,
		std::vector<BlockSpec> const& blocks,
		std::vector<GraphEventMetrics> const& metrics,
		std::shared_ptr<Function const> function,
		Submission submission = {},
		Continuations continuations = {}) {
	using Body = std::invoke_result_t<Function const&, BlockSpec>;
	using Value = typename ExpectedTraits<Body>::value_type;
	using Error = typename ExpectedTraits<Body>::error_type;
	using Result = NodeResult<std::vector<Value>, Error>;
	using ChunkResult = NodeResult<std::monostate, Error>;
	if (!context.weiss_blocks().valid()) {
		return hpx::make_ready_future(Result{std::unexpected(IndexedFailure<Error>{
				join_node,
				InfrastructureFailure{
						.kind = InfrastructureFailureKind::invalid_block_policy}})});
	}
	auto make_operation = [&](std::size_t index) {
		auto operation = make_leaf_operation(
				context, NodeId{stage, first_index + index}, leaf_semantic,
				metrics[index], PreserveGraphEventMetrics{metrics[index]},
				[function, block = blocks[index]]() -> Body {
					return std::invoke(*function, block);
				});
		// Only zero-weight Weiss batches reach this boundary. Admission is ready
		// before launch, outside every floating environment scope.
		return [operation = std::move(operation),
		        admission = context.gate().acquire(0).get()]() mutable {
			return operation(std::move(admission));
		};
	};
	using Operation = decltype(make_operation(std::size_t{}));
	struct State final {
		// Reverse destruction releases all numerical captures before either idle
		// notification. Readiness of chunk futures alone is insufficient.
		GraphActivityCounter::Lease batch_activity;
		GraphActivityCounter::Lease graph_activity;
		std::vector<Operation> operations;
		std::vector<std::optional<NodeResult<Value, Error>>> outcomes;
	};
	auto batch = GraphActivityCounter{};
	auto ownership = std::make_shared<State>(State{
			.batch_activity = batch.acquire(),
			.graph_activity = context.begin_activity(),
			.operations = {},
			.outcomes =
					std::vector<std::optional<NodeResult<Value, Error>>>(blocks.size())});
	auto drained = batch.idle();
	auto chunks = std::vector<NodeTask<std::monostate, Error>>{};
	auto starts = std::vector<std::size_t>{};
	try {
		ownership->operations.reserve(blocks.size());
		for (auto index = std::size_t{}; index < blocks.size(); ++index) {
			ownership->operations.emplace_back(make_operation(index));
			context.observe(GraphEventKind::edge, join_node, join_semantic,
			                GraphEventOutcome::none,
			                NodeId{stage, first_index + index});
		}
		function.reset();
		auto const grain =
				context.weiss_blocks().dispatch == execution::BlockDispatch::bulk
		        ? std::max(blocks.size(), std::size_t{1})
		        : context.weiss_blocks().blocks_per_chunk;
		auto const count = blocks.size() / grain +
		                   static_cast<std::size_t>(blocks.size() % grain != 0);
		chunks.reserve(count);
		starts.reserve(count);
		context.observe(GraphEventKind::task_submit, join_node, join_semantic);
		for (auto begin = std::size_t{}; begin < blocks.size();) {
			auto const end = begin + std::min(grain, blocks.size() - begin);
			starts.push_back(begin);
			chunks.push_back(std::invoke(
					submission, context.executor(),
					[ownership, begin, end, stage, first_index]() -> ChunkResult {
						namespace ex = hpx::execution::experimental;
						auto sender =
								ex::then(ex::bulk(ex::just(), end - begin,
								                  [ownership, begin](std::size_t offset) {
																		auto const index = begin + offset;
																		ownership->outcomes[index].emplace(
																				ownership->operations[index]());
																	}),
								         []() -> ChunkResult { return std::monostate{}; });
						return block_sender_future<Error>(
											 std::move(sender), NodeId{stage, first_index + begin})
						    .get();
					}));
			begin = end;
		}
		auto all = hpx::when_all(std::move(chunks));
		auto collected = continuations.collect(
				[context, join_node, join_semantic, stage, first_index, ownership,
				 starts = std::move(starts)](auto completed) mutable -> Result {
					context.observe(GraphEventKind::task_start, join_node, join_semantic);
					auto result = [&]() -> Result {
						try {
							auto futures = completed.get();
							for (auto index = std::size_t{}; index < futures.size();
							     ++index) {
								auto chunk = [&]() -> ChunkResult {
									try {
										return futures[index].get();
									} catch (...) {
										return std::unexpected(IndexedFailure<Error>{
												NodeId{stage, first_index + starts[index]},
												classify_current_exception()});
									}
								}();
								if (!chunk)
									ownership->outcomes[starts[index]].emplace(
											std::unexpected(std::move(chunk.error())));
							}
							auto values = std::vector<Value>{};
							values.reserve(ownership->outcomes.size());
							for (auto index = std::size_t{};
							     index < ownership->outcomes.size(); ++index) {
								auto& outcome = ownership->outcomes[index];
								if (!outcome)
									return std::unexpected(IndexedFailure<Error>{
											NodeId{stage, first_index + index},
											InfrastructureFailure{.kind = InfrastructureFailureKind::
											                          unexpected_exception}});
								if (!*outcome)
									return std::unexpected(std::move(outcome->error()));
								values.push_back(std::move(**outcome));
							}
							return values;
						} catch (...) {
							return std::unexpected(IndexedFailure<Error>{
									join_node, classify_current_exception()});
						}
					}();
					context.observe(GraphEventKind::task_finish, join_node, join_semantic,
					                result ? GraphEventOutcome::success
					                       : GraphEventOutcome::dependency_failure);
					ownership.reset();
					return result;
				},
				std::move(all));
		ownership.reset();
		return continuations.publish(
				[activity = context.begin_activity()](auto completed,
				                                      auto idle) mutable -> Result {
					[[maybe_unused]] auto completion = std::move(activity);
					idle.get();
					return completed.get();
				},
				std::move(collected), drained);
	} catch (...) {
		auto const failure = classify_current_exception();
		// No fenv scope spans these waits. Futures may be deferred on the
		// sequenced executor; explicitly wait before releasing their ownership.
		for (auto& chunk : chunks)
			if (chunk.valid())
				chunk.wait();
		chunks.clear();
		ownership.reset();
		drained.get();
		return hpx::make_ready_future(
				Result{std::unexpected(IndexedFailure<Error>{join_node, failure})});
	}
}

}  // namespace implementation

template <bool UseWeissPolicy = false,
          GraphExecutor Executor,
          GraphObserver Observer,
          typename MetricsFunction,
          typename Function>
	requires std::invocable<std::decay_t<MetricsFunction> const&, BlockSpec> &&
	         std::same_as<
							 std::invoke_result_t<std::decay_t<MetricsFunction> const&,
							                      BlockSpec>,
							 GraphEventMetrics> &&
	         std::invocable<std::decay_t<Function> const&, BlockSpec> &&
	         implementation::ExpectedResult<
							 std::invoke_result_t<std::decay_t<Function> const&, BlockSpec>>
[[nodiscard]] auto submit_block_specs_with_metrics(
		GraphContext<Executor, Observer> const& context,
		StageId stage,
		std::size_t first_index,
		SemanticNode leaf_semantic,
		NodeId join_node,
		SemanticNode join_semantic,
		BlockSpec domain,
		std::vector<BlockSpec> blocks,
		MetricsFunction&& metrics_function,
		Function&& function) {
	using Body = std::invoke_result_t<std::decay_t<Function> const&, BlockSpec>;
	using Value = typename implementation::ExpectedTraits<Body>::value_type;
	using Error = typename implementation::ExpectedTraits<Body>::error_type;
	using Result = NodeResult<std::vector<Value>, Error>;

	if (!valid_block_specs(domain, blocks)) {
		return hpx::make_ready_future(Result{std::unexpected(IndexedFailure<Error>{
				join_node,
				InfrastructureFailure{
						.kind = InfrastructureFailureKind::invalid_block_policy}})});
	}
	if (!blocks.empty() &&
	    blocks.size() - 1 >
	        std::numeric_limits<std::size_t>::max() - first_index) {
		return hpx::make_ready_future(Result{std::unexpected(IndexedFailure<Error>{
				join_node, InfrastructureFailure{
											 .kind = InfrastructureFailureKind::index_overflow}})});
	}

	try {
		// Freeze task metrics before submission so scheduling cannot change either
		// deterministic work attribution or scratch admission.
		auto const owned_metrics = std::decay_t<MetricsFunction>{
				std::forward<MetricsFunction>(metrics_function)};
		auto metrics = std::vector<GraphEventMetrics>{};
		metrics.reserve(blocks.size());
		std::ranges::transform(blocks, std::back_inserter(metrics),
		                       [&owned_metrics](BlockSpec block) {
														 return std::invoke(owned_metrics, block);
													 });

		auto owned_function = std::make_shared<std::decay_t<Function> const>(
				std::forward<Function>(function));
		if constexpr (UseWeissPolicy) {
			if (context.weiss_blocks().dispatch !=
			        execution::BlockDispatch::individual &&
			    (leaf_semantic == SemanticNode::weiss_pointwise ||
			     leaf_semantic == SemanticNode::weiss_residual) &&
			    std::ranges::all_of(metrics, [](GraphEventMetrics const& value) {
						return !value.has_resource_bytes || value.resource_bytes == 0;
					})) {
				return implementation::submit_inline_bulk_blocks(
						context, stage, first_index, leaf_semantic, join_node,
						join_semantic, blocks, metrics, std::move(owned_function));
			}
		}
		auto tasks = std::vector<IndexedNodeTask<Value, Error>>{};
		tasks.reserve(blocks.size());
		for (auto index = std::size_t{}; index < blocks.size(); ++index) {
			auto const id = NodeId{.stage = stage, .index = first_index + index};
			auto const block = blocks[index];
			tasks.emplace_back(
					id, submit_leaf(context, id, leaf_semantic, metrics[index],
					                [owned_function, block]() -> Body {
														return std::invoke(*owned_function, block);
													}));
		}
		return join_indexed(context, join_node, join_semantic, std::move(tasks));
	} catch (...) {
		return hpx::make_ready_future(Result{std::unexpected(IndexedFailure<Error>{
				join_node, implementation::classify_current_exception()})});
	}
}

template <bool UseWeissPolicy = false,
          GraphExecutor Executor,
          GraphObserver Observer,
          typename TransientBytesFunction,
          typename Function>
	requires std::invocable<std::decay_t<TransientBytesFunction> const&,
	                        BlockSpec> &&
	         std::same_as<
							 std::invoke_result_t<std::decay_t<TransientBytesFunction> const&,
							                      BlockSpec>,
							 std::size_t> &&
	         std::invocable<std::decay_t<Function> const&, BlockSpec> &&
	         implementation::ExpectedResult<
							 std::invoke_result_t<std::decay_t<Function> const&, BlockSpec>>
[[nodiscard]] auto submit_block_specs(
		GraphContext<Executor, Observer> const& context,
		StageId stage,
		std::size_t first_index,
		SemanticNode leaf_semantic,
		NodeId join_node,
		SemanticNode join_semantic,
		BlockSpec domain,
		std::vector<BlockSpec> blocks,
		TransientBytesFunction&& transient_bytes_function,
		Function&& function) {
	auto metrics =
			[transient_bytes_function =
			     std::decay_t<TransientBytesFunction>{
							 std::forward<TransientBytesFunction>(transient_bytes_function)}](
					BlockSpec block) -> GraphEventMetrics {
		return transient_resource_metrics(
				std::invoke(transient_bytes_function, block));
	};
	return submit_block_specs_with_metrics<UseWeissPolicy>(
			context, stage, first_index, leaf_semantic, join_node, join_semantic,
			domain, std::move(blocks), std::move(metrics),
			std::forward<Function>(function));
}

// Only these named Weiss entry points instantiate the optional sender path.
// Generic block submission retains individual leaves even in a context carrying
// a Weiss policy; numerical stage identity alone never selects another backend.
template <typename... Arguments>
[[nodiscard]] auto submit_weiss_block_specs(Arguments&&... arguments) {
	return submit_block_specs<true>(std::forward<Arguments>(arguments)...);
}

template <typename... Arguments>
[[nodiscard]] auto submit_weiss_block_specs_with_metrics(
		Arguments&&... arguments) {
	return submit_block_specs_with_metrics<true>(
			std::forward<Arguments>(arguments)...);
}

template <GraphExecutor Executor,
          GraphObserver Observer,
          typename WeightFunction,
          typename Function>
	requires std::invocable<std::decay_t<WeightFunction> const&, BlockSpec> &&
	         std::same_as<
							 std::invoke_result_t<std::decay_t<WeightFunction> const&,
							                      BlockSpec>,
							 std::size_t> &&
	         std::invocable<std::decay_t<Function> const&, BlockSpec> &&
	         implementation::ExpectedResult<
							 std::invoke_result_t<std::decay_t<Function> const&, BlockSpec>>
[[nodiscard]] auto submit_blocks(
		GraphContext<Executor, Observer> const& context,
		StageId stage,
		std::size_t first_index,
		SemanticNode leaf_semantic,
		NodeId join_node,
		SemanticNode join_semantic,
		std::size_t count,
		std::size_t grain,
		WeightFunction&& weight_function,
		Function&& function) {
	using Body = std::invoke_result_t<std::decay_t<Function> const&, BlockSpec>;
	using Value = typename implementation::ExpectedTraits<Body>::value_type;
	using Error = typename implementation::ExpectedTraits<Body>::error_type;
	using Result = NodeResult<std::vector<Value>, Error>;

	auto blocks = make_blocks(count, grain);
	if (!blocks) {
		return hpx::make_ready_future(Result{
				std::unexpected(IndexedFailure<Error>{join_node, blocks.error()})});
	}
	if (!blocks->empty() &&
	    blocks->size() - 1 >
	        std::numeric_limits<std::size_t>::max() - first_index) {
		return hpx::make_ready_future(Result{std::unexpected(IndexedFailure<Error>{
				join_node, InfrastructureFailure{
											 .kind = InfrastructureFailureKind::index_overflow}})});
	}
	return submit_block_specs(
			context, stage, first_index, leaf_semantic, join_node, join_semantic,
			BlockSpec{.begin = 0, .end = count}, std::move(*blocks),
			std::forward<WeightFunction>(weight_function),
			std::forward<Function>(function));
}

}  // namespace qsp_tools::detail::graph_execution
/** @endcond */

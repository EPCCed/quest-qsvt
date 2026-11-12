#pragma once

#include "detail/graph_execution.hpp"

#include <atomic>
#include <exception>
#include <expected>
#include <memory>
#include <mutex>
#include <optional>
#include <type_traits>
#include <utility>

/** @cond INTERNAL */
namespace qsp_tools::detail::graph_execution::publication {

class ConstructionGuard final {
 public:
	explicit ConstructionGuard(
			implementation::GraphActivityCounter::Lease lease) noexcept
			: lease_{std::move(lease)} {}
	ConstructionGuard(ConstructionGuard const&) = delete;
	auto operator=(ConstructionGuard const&) -> ConstructionGuard& = delete;

	auto complete() noexcept -> void {
		if (!completed_.exchange(true, std::memory_order_acq_rel)) {
			lease_.complete();
		}
	}

 private:
	implementation::GraphActivityCounter::Lease lease_;
	std::atomic_bool completed_{};
};

// The concrete policy supplies component error projection and any already-owned
// evidence to attach after drainage. Its state is kept with the root outcome.
template <typename Result, typename Policy>
struct RootState final : Policy {
	explicit RootState(Policy policy) : Policy{std::move(policy)} {}

	auto record(NodeId root, GraphEventOutcome outcome, Result result) -> void {
		auto lock = std::scoped_lock{mutex};
		if (!value) {
			root_node = root;
			root_outcome = outcome;
			value.emplace(std::move(result));
		}
	}

	std::mutex mutex;
	NodeId root_node{.stage = StageId::validation, .index = 0};
	GraphEventOutcome root_outcome{GraphEventOutcome::infrastructure_failure};
	std::optional<Result> value;
	hpx::promise<Result> promise;
};

template <typename Result, typename Policy, typename Cause>
auto record_root_failure(
		std::shared_ptr<RootState<Result, Policy>> const& state,
		std::shared_ptr<ConstructionGuard> const& construction,
		NodeId root,
		Cause cause,
		GraphEventOutcome outcome = GraphEventOutcome::infrastructure_failure)
		-> void {
	state->record(
			root, outcome,
			Result{std::unexpected(state->failure(root, std::move(cause)))});
	// This may synchronously publish the result. Record before releasing it.
	construction->complete();
}

template <typename Result, typename Policy>
struct PendingRootSeal final {
	hpx::future<Result> public_result;
	std::shared_ptr<RootState<Result, Policy>> state;
	std::shared_ptr<ConstructionGuard> construction;

	template <typename Cause>
	auto record_failure(NodeId root,
	                    Cause cause,
	                    GraphEventOutcome outcome =
	                        GraphEventOutcome::infrastructure_failure) -> void {
		record_root_failure(state, construction, root, std::move(cause), outcome);
	}
};

template <typename Result,
          GraphExecutor Executor,
          GraphObserver Observer,
          typename Policy>
[[nodiscard]] auto make_root_seal(
		GraphContext<Executor, Observer> const& context,
		NodeId fallback,
		Policy policy) -> PendingRootSeal<Result, Policy> {
	auto state = std::make_shared<RootState<Result, Policy>>(std::move(policy));
	auto public_result = state->promise.get_future();
	auto construction =
			std::make_shared<ConstructionGuard>(context.begin_activity());
	auto idle = context.when_idle();
	try {
		auto sink = std::move(idle).then(
				hpx::launch::sync, [context, state, fallback](
															 hpx::shared_future<void> quiescent) noexcept {
					auto root = fallback;
					auto outcome = GraphEventOutcome::infrastructure_failure;
					auto result = [&]() -> Result {
						try {
							quiescent.get();
							auto lock = std::scoped_lock{state->mutex};
							if (!state->value) {
								return std::unexpected(state->failure(
										fallback,
										InfrastructureFailure{
												.kind =
														InfrastructureFailureKind::unexpected_exception}));
							}
							root = state->root_node;
							outcome = state->root_outcome;
							return std::move(*state->value);
						} catch (...) {
							auto recorded = fallback;
							{
								auto lock = std::scoped_lock{state->mutex};
								if (state->value) {
									recorded = state->root_node;
								}
							}
							root = state->quiescence_failure_root(fallback, recorded);
							outcome = GraphEventOutcome::infrastructure_failure;
							return std::unexpected(state->failure(
									root, implementation::classify_current_exception()));
						}
					}();
					static_assert(noexcept(state->after_drain(result)));
					state->after_drain(result);
					context.finish(root, outcome);
					try {
						state->promise.set_value(std::move(result));
					} catch (...) {
						// A single-producer terminal promise violation is not a
						// recoverable component failure.
						std::terminate();
					}
				});
		static_cast<void>(sink);
	} catch (...) {
		construction->complete();
		context.finish(fallback, GraphEventOutcome::infrastructure_failure);
		throw;
	}
	return {.public_result = std::move(public_result),
	        .state = std::move(state),
	        .construction = std::move(construction)};
}

struct NoRootRelease {
	auto release() noexcept -> void {}
};

template <typename Value, typename Error>
struct ValueProjection final : NoRootRelease {
	[[nodiscard]] auto operator()(Value value) const
			-> std::expected<Value, Error> {
		return std::move(value);
	}
};

template <typename Error>
struct ValueProjection<void, Error> final : NoRootRelease {
	[[nodiscard]] auto operator()() const -> std::expected<void, Error> {
		return {};
	}
};

struct RootContinuationRegistration final {
	template <typename Policy, typename Continuation, typename Task>
	[[nodiscard]] auto operator()(Policy const&,
	                              Continuation&& continuation,
	                              Task&& task) const {
		return std::forward<Task>(task).then(
				hpx::launch::sync, std::forward<Continuation>(continuation));
	}
};

// Projection owns component-specific cleanup. Both its input and its explicit
// release complete before recording the result and ending construction. The
// caller retains construction during registration, including rejected
// callbacks.
template <typename Value,
          typename BodyError,
          typename Result,
          typename Policy,
          typename Projection,
          typename Registration = RootContinuationRegistration>
auto bind_root(IndexedNodeTask<Value, BodyError> root,
               std::shared_ptr<RootState<Result, Policy>> const& state,
               std::shared_ptr<ConstructionGuard> const& construction,
               Projection projection,
               Registration registration = {}) -> void {
	static_assert(noexcept(projection.release()));
	auto const root_node = root.node;
	auto weak = std::weak_ptr<RootState<Result, Policy>>{state};
	auto sink = registration(
			hpx::launch::sync,
			[weak, root_node, construction, projection = std::move(projection)](
					NodeTask<Value, BodyError> completed) mutable noexcept {
				auto shared = weak.lock();
				if (shared) {
					auto outcome = GraphEventOutcome::success;
					try {
						auto result = [&]() -> Result {
							auto ready = completed.get();
							if (!ready) {
								outcome = ready.error().body_error() != nullptr
								              ? GraphEventOutcome::body_failure
								              : GraphEventOutcome::infrastructure_failure;
								return std::unexpected(
										shared->failure(std::move(ready.error())));
							}
							auto projected = [&]() -> Result {
								if constexpr (std::is_void_v<Value>) {
									return projection();
								} else {
									return projection(std::move(*ready));
								}
							}();
							if (!projected) {
								outcome = GraphEventOutcome::body_failure;
							}
							return projected;
						}();
						projection.release();
						shared->record(root_node, outcome, std::move(result));
					} catch (...) {
						projection.release();
						shared->record(
								root_node, GraphEventOutcome::infrastructure_failure,
								Result{std::unexpected(shared->failure(
										root_node, implementation::classify_current_exception()))});
					}
				} else {
					projection.release();
				}
				construction->complete();
			},
			std::move(root.task));
	static_cast<void>(sink);
}

}  // namespace qsp_tools::detail::graph_execution::publication
/** @endcond */

#pragma once

#include "detail/graph_execution.hpp"

#include <concepts>
#include <type_traits>

namespace qsp_tools::execution {

/** Inline executor used by the supported deterministic single-worker path. */
using SequencedExecutor = hpx::execution::sequenced_executor;

/** Stock HPX executor used by the supported caller-owned scheduled path. */
using ScheduledExecutor = hpx::execution::experimental::scheduler_executor<
		hpx::execution::experimental::thread_pool_scheduler>;

/** Executor types supported by the installed QSP synthesis entry points. */
template <typename Executor>
concept QSPExecutor =
		(std::same_as<std::remove_cvref_t<Executor>, SequencedExecutor> ||
		 std::same_as<std::remove_cvref_t<Executor>, ScheduledExecutor>) &&
		std::copy_constructible<std::remove_cvref_t<Executor>> &&
		hpx::traits::is_two_way_executor_v<std::remove_cvref_t<Executor>>;

/**
 * Construct the supported scheduled executor for a caller-owned HPX pool.
 *
 * The caller must keep the pool and its runtime alive until every submitted QSP
 * future is ready. The project-selected large-stack policy is retained for
 * evidence-bearing numerical leaves.
 */
[[nodiscard]] inline auto make_scheduled_executor(
		hpx::threads::thread_pool_base& pool) -> ScheduledExecutor {
	return qsp_tools::detail::graph_execution::make_scheduled_executor(pool);
}

}  // namespace qsp_tools::execution

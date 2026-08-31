#pragma once

#include <detail/graph_execution.hpp>

#include <concepts>
#include <cstddef>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

#include <hpx/modules/executors.hpp>

namespace hpx {
class manage_runtime;
}

namespace qsvt::cli_driver {

/** Requested QSP workers; `std::nullopt` denotes automatic selection. */
using QspWorkerRequest = std::optional<std::size_t>;

/** Resolved worker policy recorded by the build-tree drivers. */
struct QspWorkerEvidence final {
	QspWorkerRequest requested;
	std::size_t available{};
	std::size_t effective{};
	bool distributed{};

	auto operator==(QspWorkerEvidence const&) const -> bool = default;
};

/** Parse `auto` or a complete positive base-10 `std::size_t`. */
[[nodiscard]] auto parse_qsp_worker_request(std::string_view input)
		-> std::expected<QspWorkerRequest, std::string>;

/** Resolve a parsed request against local processing-unit and MPI policy. */
[[nodiscard]] auto resolve_qsp_worker_request(QspWorkerRequest request,
                                              std::size_t available,
                                              bool distributed)
		-> std::expected<QspWorkerEvidence, std::string>;

/** Return processing units currently available to this process. */
[[nodiscard]] auto qsp_available_worker_count() noexcept -> std::size_t;

/**
 * Build-tree owner for one closed, statically dispatched QSP executor.
 *
 * Effective single-worker execution remains sequenced and does not start HPX.
 * Parallel execution starts one local stock HPX runtime lazily on first use.
 */
class QspExecutionOwner final {
 public:
	using SequencedExecutor = hpx::execution::sequenced_executor;
	using ScheduledExecutor =
			qsp_tools::detail::graph_execution::ScheduledExecutor;
	using Executor = std::variant<SequencedExecutor, ScheduledExecutor>;

	[[nodiscard]] static auto create(QspWorkerEvidence evidence)
			-> std::expected<QspExecutionOwner, std::string>;

	QspExecutionOwner(QspExecutionOwner const&) = delete;
	auto operator=(QspExecutionOwner const&) -> QspExecutionOwner& = delete;
	QspExecutionOwner(QspExecutionOwner&& other) noexcept;
	auto operator=(QspExecutionOwner&& other) noexcept -> QspExecutionOwner&;
	~QspExecutionOwner() noexcept;

	/** Make the selected executor ready, starting HPX only when required. */
	[[nodiscard]] auto ensure_started() -> std::expected<void, std::string>;

	/** Whether this owner currently has a live HPX runtime. */
	[[nodiscard]] auto started() const noexcept -> bool;

	[[nodiscard]] auto evidence() const noexcept -> QspWorkerEvidence const&;
	[[nodiscard]] auto scheduled() const noexcept -> bool;
	[[nodiscard]] auto scheduler_policy() const noexcept -> std::string_view;
	[[nodiscard]] auto scheduler_pool() const noexcept -> std::string_view;

	/**
	 * Invoke `function` with the concrete selected executor.
	 *
	 * Runtime acquisition is an outer error channel so callers do not translate
	 * an HPX lifecycle failure into a numerical pipeline failure or catalog
	 * retry.
	 */
	template <typename Function>
		requires std::same_as<
				std::invoke_result_t<Function&, SequencedExecutor const&>,
				std::invoke_result_t<Function&, ScheduledExecutor const&>>
	[[nodiscard]] auto visit(Function&& function) -> std::expected<
			std::invoke_result_t<Function&, SequencedExecutor const&>,
			std::string> {
		using Result = std::invoke_result_t<Function&, SequencedExecutor const&>;

		auto ready = ensure_started();
		if (!ready) {
			return std::unexpected(std::move(ready.error()));
		}

		if constexpr (std::is_void_v<Result>) {
			std::visit([&](auto const& executor) { std::invoke(function, executor); },
			           executor_);
			return {};
		} else {
			return std::visit(
					[&](auto const& executor) -> Result {
						return std::invoke(function, executor);
					},
					executor_);
		}
	}

	/** Stop a live runtime after releasing every runtime-bound executor. */
	[[nodiscard]] auto finish() noexcept -> std::expected<void, std::string>;

 private:
	explicit QspExecutionOwner(QspWorkerEvidence evidence) noexcept;

	QspWorkerEvidence evidence_{};
	Executor executor_{SequencedExecutor{}};
	std::unique_ptr<hpx::manage_runtime> runtime_;
	bool ready_{};
	bool started_{};
	bool finished_{};
};

}  // namespace qsvt::cli_driver

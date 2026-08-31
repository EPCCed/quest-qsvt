#pragma once

#include <detail/graph_execution.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace qsvt::cli_driver::profiling {

inline constexpr auto schema_version = std::uint32_t{1};

/** Reproducibility metadata attached to one trusted local profile artifact. */
struct ProfileRequest final {
	std::string configuration;
	std::filesystem::path output;
	std::string build_id;
	std::string run_id;
	std::string case_id;
	std::string scope;
	std::string backend;
	std::string attempt;
	std::optional<std::size_t> requested_workers;
	std::size_t effective_workers{1};
	std::size_t mpi_rank{};
	std::size_t mpi_size{1};
	/** Exact HPX scheduler policy and pool selected for this run. */
	std::string scheduler_policy;
	std::string scheduler_pool;
};

/** Six public HPX local-scheduler totals, nullable as one coherent capability.
 */
struct SchedulerTotals final {
	std::optional<std::int64_t> executed_threads;
	std::optional<std::int64_t> executed_thread_phases;
	std::optional<std::int64_t> stolen_from_pending;
	std::optional<std::int64_t> stolen_from_staged;
	std::optional<std::int64_t> stolen_to_pending;
	std::optional<std::int64_t> stolen_to_staged;

	[[nodiscard]] auto available() const noexcept -> bool;
	auto operator==(SchedulerTotals const&) const -> bool = default;
};

/** Cumulative-window deltas captured around a complete joined graph/retry body.
 */
struct SchedulerWindow final {
	SchedulerTotals before;
	SchedulerTotals after;
	SchedulerTotals delta;
	auto operator==(SchedulerWindow const&) const -> bool = default;
};

/** Context in which restoration of the caller floating environment failed. */
enum class FloatingEnvironmentRestoreContext : std::uint8_t {
	observer,
	session,
	cleanup,
};

/** Correctness-preserving response to an unrecoverable restore failure. */
enum class FloatingEnvironmentRestoreFailureAction : std::uint8_t {
	return_error,
	fail_stop,
};

/**
 * Observer and noexcept cleanup cannot propagate failure without allowing the
 * graph to continue in an unknown numerical environment. Direct session calls
 * instead return an explicit error before yielding control to the caller.
 */
[[nodiscard]] constexpr auto floating_environment_restore_failure_action(
		FloatingEnvironmentRestoreContext context) noexcept
		-> FloatingEnvironmentRestoreFailureAction {
	return context == FloatingEnvironmentRestoreContext::session
						 ? FloatingEnvironmentRestoreFailureAction::return_error
						 : FloatingEnvironmentRestoreFailureAction::fail_stop;
}

/** Capture scheduler totals only when a local scheduled HPX runtime is live. */
[[nodiscard]] auto capture_scheduler_totals(bool scheduled) noexcept
		-> SchedulerTotals;

/** Close a cumulative scheduler window without resetting HPX counters. */
[[nodiscard]] auto close_scheduler_window(SchedulerTotals before,
                                          bool scheduled) noexcept
		-> SchedulerWindow;

/** Derive a distinct profile filename for an MPI rank. */
[[nodiscard]] auto ranked_output_path(std::filesystem::path output,
                                      std::size_t rank,
                                      std::size_t size)
		-> std::expected<std::filesystem::path, std::string>;

class CaliperObserver final {
 public:
	CaliperObserver() = default;

	/**
	 * Emit one schema-v1 point event. Profiler failures never escape; an
	 * unrecoverable caller-fenv restore failure follows the fail-stop policy.
	 */
	auto operator()(qsp_tools::detail::graph_execution::GraphEvent event)
			const noexcept -> void;

 private:
	struct State;
	explicit CaliperObserver(std::shared_ptr<State> state) noexcept;
	std::shared_ptr<State> state_;

	friend class ProfileSession;
};

/** Metadata returned after a successful non-empty artifact flush. */
struct ProfileArtifact final {
	std::filesystem::path path;
	std::uintmax_t bytes{};
	std::string sha256;
	ProfileRequest request;
	SchedulerWindow scheduler;
	std::string scheduler_counter_source;
	std::string scheduler_counter_window;
	std::string hpx_version;
	std::string caliper_version;
};

/** Explicit Caliper manager lifecycle for one QSP graph/profile artifact. */
class ProfileSession final {
 public:
	[[nodiscard]] static auto start(ProfileRequest request)
			-> std::expected<ProfileSession, std::string>;

	ProfileSession(ProfileSession const&) = delete;
	auto operator=(ProfileSession const&) -> ProfileSession& = delete;
	ProfileSession(ProfileSession&&) noexcept;
	auto operator=(ProfileSession&&) noexcept -> ProfileSession&;
	~ProfileSession() noexcept;

	[[nodiscard]] auto observer() const noexcept -> CaliperObserver;
	[[nodiscard]] auto output_path() const noexcept
			-> std::filesystem::path const&;

	/** Flush after graph join, attach scheduler metadata, and stop profiling. */
	[[nodiscard]] auto finish(SchedulerWindow scheduler)
			-> std::expected<ProfileArtifact, std::string>;

 private:
	struct Impl;
	explicit ProfileSession(std::unique_ptr<Impl> impl) noexcept;
	std::unique_ptr<Impl> impl_;
};

}  // namespace qsvt::cli_driver::profiling

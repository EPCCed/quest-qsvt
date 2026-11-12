#pragma once

#include "detail/graph_execution.hpp"

#include <complex>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <expected>
#include <vector>

// Build-tree experiment contract. This is not an installed executor API.
namespace hpx_feature_trial {
namespace graph = qsp_tools::detail::graph_execution;
enum class Mode { individual, bulk, chunk_default, chunk_sized, sender };
enum class Terminal { value, error, stopped };
enum class FailureKind { nonfinite, stopped, infrastructure };
struct Failure final {
	FailureKind kind{};
	std::size_t index{};
};
using Values = std::vector<std::complex<double>>;
using Result = std::expected<Values, Failure>;
struct BlockObservation final {
	graph::BlockSpec block;
	std::uint64_t begin_ns{};
	std::uint64_t end_ns{};
	std::uintptr_t thread_id{};
	int observed_rounding{};
	std::optional<bool> worker_environment_restored;
};
struct Profile final {
	Result result;
	std::vector<BlockObservation> blocks;
};

// Synchronous experiment boundary: all work and owned storage are drained
// before return. The caller owns the executor and runtime.
[[nodiscard]] auto run(Mode mode, graph::ScheduledExecutor const& executor,
                       Values input) -> Result;
// Separate untimed observation run; run() does not collect observations.
[[nodiscard]] auto profile(Mode mode, graph::ScheduledExecutor const& executor,
                           Values input) -> Profile;
[[nodiscard]] auto terminal_outcome(Terminal terminal) -> Result;
}  // namespace hpx_feature_trial

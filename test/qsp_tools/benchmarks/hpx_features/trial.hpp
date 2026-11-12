#pragma once

#include "detail/graph_execution.hpp"

#include <complex>
#include <cstddef>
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

// Synchronous experiment boundary: all work and owned storage are drained
// before return. The caller owns the executor and runtime.
[[nodiscard]] auto run(Mode mode, graph::ScheduledExecutor const& executor,
                       Values input) -> Result;
[[nodiscard]] auto terminal_outcome(Terminal terminal) -> Result;
}  // namespace hpx_feature_trial

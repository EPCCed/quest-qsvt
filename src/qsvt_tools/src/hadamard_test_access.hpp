#pragma once

#include <hadamard.hpp>

namespace qsvt_tools::hadamard::testing {

/** Internal fault seam used only by tests of staged error propagation. */
struct PreparedOverlapTestAccess final {
	[[nodiscard]] static auto inject_malformed_staged_target_slice(
			PreparedOverlap&) noexcept -> bool;
};

}  // namespace qsvt_tools::hadamard::testing

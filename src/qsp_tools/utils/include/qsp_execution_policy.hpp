#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>

namespace qsp_tools::execution {

/** Scheduling of independent Weiss blocks; numerical partitions stay fixed. */
enum class BlockDispatch : std::uint8_t { individual, bulk, chunked };

/** Explicit batching policy for the synchronous blocks of Weiss completion. */
struct BlockExecution final {
	/** Individual graph leaves remain the default. Bulk uses one inline batch. */
	BlockDispatch dispatch{BlockDispatch::individual};
	/** Maximum original blocks per scheduled chunk in chunked mode. */
	std::size_t blocks_per_chunk{1};

	auto operator<=>(BlockExecution const&) const = default;

	/** Whether the dispatch and its positive chunk size are supported. */
	[[nodiscard]] constexpr auto valid() const noexcept -> bool {
		return blocks_per_chunk != 0 && (dispatch == BlockDispatch::individual ||
		                                 dispatch == BlockDispatch::bulk ||
		                                 dispatch == BlockDispatch::chunked);
	}
};

}  // namespace qsp_tools::execution

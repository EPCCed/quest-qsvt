#pragma once

#include "application_traits.hpp"

#include <backend/quest_executor.hpp>

#include <circuit/numeric_environment.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace qsvt_tools::backend::quest::detail {

struct ExecutionBuffers final {
	std::vector<int> targets;
	std::vector<int> controls;
	std::vector<int> states;
	std::vector<int> structural_controls;
	std::vector<int> structural_states;
};

struct PreparedSliceIssue final {
	std::size_t offset{};
	std::size_t count{};
	std::size_t available{};
	auto operator==(PreparedSliceIssue const&) const -> bool = default;
};

template <class Value>
[[nodiscard]] constexpr auto checked_prepared_slice(std::span<Value> values,
                                                    Slice32 slice) noexcept
		-> std::expected<std::span<Value>, PreparedSliceIssue> {
	auto const offset = static_cast<std::size_t>(slice.offset);
	auto const count = static_cast<std::size_t>(slice.count);
	if (offset > values.size() || count > values.size() - offset) {
		return std::unexpected(PreparedSliceIssue{
				.offset = offset,
				.count = count,
				.available = values.size(),
		});
	}
	return values.subspan(offset, count);
}

enum class PreparationPass : std::uint8_t { materialize, certify };

struct PreparationContext final {
	LoweredProgram const& program;
	NativeMatrixCache<QuestNativeApi> const& cache;
	CoordinateCoverCache const& coordinate_covers;
	ExecutionBuffers& buffers;
	NumericEnvironmentFingerprint fingerprint;
	double epsilon{};
	PreparationPass pass{PreparationPass::materialize};
};

struct ApplicationContext final {
	Qureg qureg{};
	NativeExecutionRef execution;
	std::span<NativeResourceRef const> bindings;
	NativeMatrixCache<QuestNativeApi> const& cache;
	CoordinateCoverCache const& coordinate_covers;
	StructuredScratchPool<QuestNativeApi>& scratch;
	CoordinateWorkspace& coordinate;
	ExecutionBuffers& buffers;
	NumericEnvironmentFingerprint fingerprint;
	double epsilon{};
	ExecutionStats& stats;
};

[[nodiscard]] constexpr auto with_scratch_use(ExecutionStats stats,
                                              ScratchUseStats use) noexcept
		-> ExecutionStats {
	stats.scratch_refills += use.refills;
	stats.scratch_syncs += use.syncs;
	return stats;
}

}  // namespace qsvt_tools::backend::quest::detail

#pragma once

#include "arena.hpp"
#include "circuit_access.hpp"
#include "frozen_graph.hpp"

#include <circuit/stats.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

namespace qsvt_tools::circuit {

struct RecordingError;

}  // namespace qsvt_tools::circuit

namespace qsvt_tools::circuit::detail::testing {

struct StatsCheckedLimits {
	std::size_t count_limit{std::numeric_limits<std::size_t>::max()};
	std::size_t byte_limit{std::numeric_limits<std::size_t>::max()};
	std::size_t logical_gate_limit{std::numeric_limits<std::size_t>::max()};
};

struct CheckedStatsAddProbe {
	std::size_t count_value{};
	std::size_t byte_value{};
	bool overflow{};
	bool complete{true};
};

void set_stats_checked_limits(StatsCheckedLimits limits) noexcept;
void reset_stats_checked_limits() noexcept;
[[nodiscard]] auto stats_checked_limits() noexcept -> StatsCheckedLimits const&;
[[nodiscard]] auto probe_checked_stats_add(std::size_t first,
                                           std::size_t second) noexcept
		-> CheckedStatsAddProbe;
[[nodiscard]] auto probe_checked_stats_add(std::size_t count_first,
                                           std::size_t count_second,
                                           std::size_t byte_first,
                                           std::size_t byte_second) noexcept
		-> CheckedStatsAddProbe;

class ScopedStatsCheckedLimits final {
 public:
	explicit ScopedStatsCheckedLimits(StatsCheckedLimits limits) noexcept
			: previous_(stats_checked_limits()) {
		set_stats_checked_limits(std::move(limits));
	}
	~ScopedStatsCheckedLimits() {
		set_stats_checked_limits(std::move(previous_));
	}
	ScopedStatsCheckedLimits(ScopedStatsCheckedLimits const&) = delete;
	auto operator=(ScopedStatsCheckedLimits const&)
			-> ScopedStatsCheckedLimits& = delete;
	ScopedStatsCheckedLimits(ScopedStatsCheckedLimits&&) = delete;
	auto operator=(ScopedStatsCheckedLimits&&)
			-> ScopedStatsCheckedLimits& = delete;

 private:
	StatsCheckedLimits previous_;
};

struct RecordingCheckedLimits {
	std::size_t instruction_limit{std::numeric_limits<std::size_t>::max()};
};

void set_recording_checked_limits(RecordingCheckedLimits limits) noexcept;
void reset_recording_checked_limits() noexcept;
[[nodiscard]] auto recording_checked_limits() noexcept
		-> RecordingCheckedLimits const&;

class ScopedRecordingCheckedLimits final {
 public:
	explicit ScopedRecordingCheckedLimits(RecordingCheckedLimits limits) noexcept
			: previous_(recording_checked_limits()) {
		set_recording_checked_limits(std::move(limits));
	}
	~ScopedRecordingCheckedLimits() {
		set_recording_checked_limits(std::move(previous_));
	}
	ScopedRecordingCheckedLimits(ScopedRecordingCheckedLimits const&) = delete;
	auto operator=(ScopedRecordingCheckedLimits const&)
			-> ScopedRecordingCheckedLimits& = delete;
	ScopedRecordingCheckedLimits(ScopedRecordingCheckedLimits&&) = delete;
	auto operator=(ScopedRecordingCheckedLimits&&)
			-> ScopedRecordingCheckedLimits& = delete;

 private:
	RecordingCheckedLimits previous_;
};

enum class RecordingMalformedGraph : std::uint8_t {
	null_segment,
	invalid_root,
	invalid_node,
	invalid_import_slot,
	null_import,
	invalid_node_kind,
	invalid_targets_slice,
	invalid_scalars_slice,
	invalid_payload_indices_slice,
	invalid_edges_slice,
	invalid_controls_slice,
	invalid_gate_ordinal,
	invalid_payload_index,
	local_cycle,
	shift_overflow,
	target_out_of_range,
	control_out_of_range,
	control_conflict,
	control_target_overlap,
};

[[nodiscard]] auto make_recording_malformed_circuit(
		RecordingMalformedGraph malformed) -> UnitaryCircuit;
[[nodiscard]] auto probe_invalid_child_recording_error() -> RecordingError;

struct RetainedStorageSnapshot {
	std::size_t unique_segment_count{};
	std::size_t unique_physical_node_count{};
	std::size_t physical_node_bytes{};
	std::size_t edge_count{};
	std::size_t edge_bytes{};
	std::size_t qubit_operand_count{};
	std::size_t qubit_operand_bytes{};
	std::size_t control_count{};
	std::size_t control_bytes{};
	std::size_t scalar_count{};
	std::size_t scalar_bytes{};
	std::size_t payload_index_count{};
	std::size_t payload_index_bytes{};
	std::size_t payload_table_entry_count{};
	std::size_t payload_table_bytes{};
	std::size_t import_handle_count{};
	std::size_t import_handle_bytes{};
	std::size_t graph_capacity_bytes{};
};

template <CircuitCapabilities Caps>
[[nodiscard]] auto inspect_retained_storage(Circuit<Caps> const& circuit)
		-> RetainedStorageSnapshot {
	auto const& graph = CircuitAccess::graph(circuit);
	auto snapshot = RetainedStorageSnapshot{};
	snapshot.graph_capacity_bytes =
			sizeof(FrozenGraph) +
			graph->summary().used_qubits.capacity() * sizeof(Qubit) +
			graph->summary().target_qubits.capacity() * sizeof(Qubit) +
			graph->summary().root_guards.capacity() * sizeof(Control);

	auto retained = std::vector<ArenaSegment const*>{};
	auto pending = std::vector<ArenaSegment const*>{graph->segment().get()};
	while (!pending.empty()) {
		auto const* segment = pending.back();
		pending.pop_back();
		if (std::ranges::find(retained, segment) != retained.end()) {
			continue;
		}
		retained.push_back(segment);
		for (auto const& imported : segment->imports) {
			pending.push_back(imported.get());
		}
	}

	snapshot.unique_segment_count = retained.size();
	for (auto const* segment : retained) {
		snapshot.unique_physical_node_count += segment->nodes.size();
		snapshot.physical_node_bytes += segment->nodes.size() * sizeof(NodeRecord);
		snapshot.edge_count += segment->edges.size();
		snapshot.edge_bytes += segment->edges.size() * sizeof(NodeRef);
		snapshot.qubit_operand_count += segment->qubits.size();
		snapshot.qubit_operand_bytes += segment->qubits.size() * sizeof(Qubit);
		snapshot.control_count += segment->controls.size();
		snapshot.control_bytes += segment->controls.size() * sizeof(Control);
		snapshot.scalar_count += segment->scalars.size();
		snapshot.scalar_bytes += segment->scalars.size() * sizeof(double);
		snapshot.payload_index_count += segment->payload_indices.size();
		snapshot.payload_index_bytes +=
				segment->payload_indices.size() * sizeof(std::uint32_t);
		snapshot.payload_table_entry_count += segment->payloads.size();
		snapshot.payload_table_bytes +=
				segment->payloads.size() * sizeof(PayloadValue);
		snapshot.import_handle_count += segment->imports.size();
		snapshot.import_handle_bytes +=
				segment->imports.size() * sizeof(SegmentHandle);
		snapshot.graph_capacity_bytes +=
				sizeof(ArenaSegment) + segment->nodes.capacity() * sizeof(NodeRecord) +
				segment->edges.capacity() * sizeof(NodeRef) +
				segment->qubits.capacity() * sizeof(Qubit) +
				segment->controls.capacity() * sizeof(Control) +
				segment->scalars.capacity() * sizeof(double) +
				segment->payload_indices.capacity() * sizeof(std::uint32_t) +
				segment->payloads.capacity() * sizeof(PayloadValue) +
				segment->imports.capacity() * sizeof(SegmentHandle);
	}
	return snapshot;
}

[[nodiscard]] auto make_selected_subroot_circuit() -> UnitaryCircuit;
[[nodiscard]] auto make_invalid_reference_circuit() -> UnitaryCircuit;
[[nodiscard]] auto make_local_cycle_circuit() -> UnitaryCircuit;

}  // namespace qsvt_tools::circuit::detail::testing

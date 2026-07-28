#pragma once

#include <circuit/circuit.hpp>
#include <circuit/ir_family.hpp>

#include <cstddef>
#include <iterator>
#include <ranges>
#include <span>
#include <vector>

namespace qsvt_tools::circuit {

/**
 * Persistent circuit storage measured over the retained segment closure.
 *
 * Payload values report logical backing bytes. Payload object/control-block
 * shells, allocator metadata, the root Circuit handle, native/prepared
 * resources, simulator state vectors, and process RSS are intentionally
 * excluded. FrozenGraph and ArenaSegment shells are included in
 * graph_capacity_bytes.
 */
struct CircuitStorageStats {
	std::size_t unique_segment_count{};
	std::size_t unique_physical_node_count{};
	std::size_t physical_node_bytes{};
	std::size_t logical_gate_count{};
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
	std::size_t unique_unitary_payload_count{};
	std::size_t unique_unitary_payload_bytes{};
	std::size_t unique_isometry_payload_count{};
	std::size_t unique_isometry_payload_bytes{};
	std::size_t unique_diagonal_payload_count{};
	std::size_t unique_diagonal_payload_bytes{};
	std::size_t unique_pauli_payload_count{};
	std::size_t unique_pauli_payload_bytes{};
	std::size_t unique_dense_projector_payload_count{};
	std::size_t unique_dense_projector_payload_bytes{};
	std::size_t unique_projector_payload_count{};
	std::size_t unique_projector_payload_bytes{};
	std::size_t total_unique_payload_bytes{};
	std::size_t total_unique_persistent_host_bytes{};
	bool overflow{};
	bool complete{true};
};

namespace detail {

[[nodiscard]] auto storage_stats_semantic_v1(void const* graph)
		-> CircuitStorageStats;
[[nodiscard]] auto storage_stats_semantic_v1(
		std::span<void const* const> graphs) -> CircuitStorageStats;

}  // namespace detail

template <CircuitCapabilities Caps>
auto storage_stats(Circuit<Caps> const& circuit) -> CircuitStorageStats {
	return detail::storage_stats_semantic_v1(circuit.graph_.get());
}

// Identity-deduplicated storage retained jointly by several circuit roots.
// Physical graphs, segments, and payloads are counted once by identity. The
// logical gate count is the sum over supplied roots because each root remains
// an execution stage. Root Circuit handles are excluded, as for one root.
template <CircuitCapabilities Caps>
auto storage_stats(std::span<Circuit<Caps> const> circuits)
		-> CircuitStorageStats {
	auto graphs = std::vector<void const*>{};
	graphs.reserve(circuits.size());
	std::ranges::transform(
			circuits, std::back_inserter(graphs), [](auto const& circuit) {
				return static_cast<void const*>(circuit.graph_.get());
			});
	return detail::storage_stats_semantic_v1(graphs);
}

}  // namespace qsvt_tools::circuit

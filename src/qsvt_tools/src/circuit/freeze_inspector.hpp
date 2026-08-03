#pragma once

#include "arena.hpp"
#include "circuit_access.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>
#include <vector>

namespace qsvt_tools::circuit::detail::testing {

struct ReferenceSnapshot {
	std::uint32_t segment{};
	std::uint32_t node{};
	auto operator==(ReferenceSnapshot const&) const -> bool = default;
};

struct NodeSnapshot {
	std::uint32_t id{};
	NodeKind kind{NodeKind::empty};
	std::vector<ReferenceSnapshot> references;
	std::vector<Control> controls;
	std::int64_t offset{};
};

struct PoolSnapshot {
	std::uint64_t planned{};
	std::uint64_t emitted{};
	std::uint64_t capacity{};
	std::uint32_t reserve_calls{};
};

struct GraphToken final {
	FrozenGraph const* value{};
	auto operator<=>(GraphToken const&) const = default;
};

struct SegmentToken final {
	ArenaSegment const* value{};
	auto operator<=>(SegmentToken const&) const = default;
};

struct FreezeSnapshot {
	GraphToken graph_identity{};
	SegmentToken segment_identity{};
	std::uint32_t root_node{};
	std::uint64_t planned_nodes{};
	std::uint64_t emitted_nodes{};
	std::uint64_t node_capacity{};
	std::uint32_t node_reserve_calls{};
	std::uint64_t planned_imports{};
	std::uint64_t emitted_imports{};
	std::uint64_t import_capacity{};
	std::uint32_t import_reserve_calls{};
	std::array<PoolSnapshot, 6> pools{};
	std::vector<NodeSnapshot> nodes;
};

struct FreezePlannerSummaryStats {
	std::uint64_t topology_child_references{};
	std::uint64_t topology_children_with_summaries{};
	std::uint64_t topology_child_summary_traces{};
	std::uint64_t sequence_summary_trace_high_water{};
	std::uint64_t sequence_summary_trace_copy_work{};
	std::uint64_t result_summary_trace_high_water{};
	std::uint64_t memo_summary_traces{};
	std::uint64_t retained_summary_trace_high_water{};
	std::uint64_t retained_summary_traces_before_compaction{};
	auto operator==(FreezePlannerSummaryStats const&) const -> bool = default;
};

inline constexpr auto maximum_node_count =
		std::uint64_t{std::numeric_limits<std::uint32_t>::max()} + 1U;
inline constexpr auto maximum_slice_count =
		std::uint64_t{std::numeric_limits<std::uint32_t>::max()};
inline constexpr auto maximum_byte_count =
		std::uint64_t{std::numeric_limits<std::size_t>::max()};

struct CheckedCountLimits {
	std::uint64_t nodes{maximum_node_count};
	std::uint64_t imports{maximum_slice_count};
	std::array<std::uint64_t, 6> pool_elements{
			maximum_slice_count, maximum_slice_count, maximum_slice_count,
			maximum_slice_count, maximum_slice_count, maximum_slice_count};
	std::array<std::uint64_t, 6> pool_bytes{
			maximum_byte_count, maximum_byte_count, maximum_byte_count,
			maximum_byte_count, maximum_byte_count, maximum_byte_count};
};

void set_checked_count_limits(CheckedCountLimits limits) noexcept;
void reset_checked_count_limits() noexcept;
[[nodiscard]] auto checked_count_limits() noexcept -> CheckedCountLimits const&;
void set_freeze_planner_summary_stats(FreezePlannerSummaryStats stats) noexcept;
[[nodiscard]] auto freeze_planner_summary_stats() noexcept
		-> FreezePlannerSummaryStats const&;

class ScopedCheckedCountLimits final {
 public:
	explicit ScopedCheckedCountLimits(CheckedCountLimits limits) noexcept
			: previous_(checked_count_limits()) {
		set_checked_count_limits(std::move(limits));
	}
	~ScopedCheckedCountLimits() {
		set_checked_count_limits(std::move(previous_));
	}
	ScopedCheckedCountLimits(ScopedCheckedCountLimits const&) = delete;
	auto operator=(ScopedCheckedCountLimits const&)
			-> ScopedCheckedCountLimits& = delete;
	ScopedCheckedCountLimits(ScopedCheckedCountLimits&&) = delete;
	auto operator=(ScopedCheckedCountLimits&&)
			-> ScopedCheckedCountLimits& = delete;

 private:
	CheckedCountLimits previous_;
};

[[nodiscard]] constexpr auto pool_element_size(std::size_t ordinal) noexcept
		-> std::size_t {
	constexpr std::array sizes{sizeof(NodeRef),       sizeof(Qubit),
	                           sizeof(Control),       sizeof(double),
	                           sizeof(std::uint32_t), sizeof(PayloadValue)};
	return sizes[ordinal];
}

[[nodiscard]] inline auto live_segment_count() noexcept -> std::uint64_t {
	return ArenaSegment::live_segment_count();
}

template <CircuitCapabilities Caps>
[[nodiscard]] auto has_graph(Circuit<Caps> const& circuit) noexcept -> bool {
	return static_cast<bool>(CircuitAccess::graph(circuit));
}

template <CircuitCapabilities Caps>
[[nodiscard]] auto inspect(Circuit<Caps> const& circuit) -> FreezeSnapshot {
	auto const& graph = CircuitAccess::graph(circuit);
	auto const* segment = graph->segment().get();
	auto snapshot = FreezeSnapshot{
			.graph_identity = GraphToken{graph.get()},
			.segment_identity = SegmentToken{segment},
			.root_node = graph->root().value,
			.planned_nodes = segment->accounting.planned_nodes,
			.emitted_nodes = segment->nodes.size(),
			.node_capacity = segment->nodes.capacity(),
			.node_reserve_calls = segment->accounting.node_reserve_calls,
			.planned_imports = segment->accounting.planned_imports,
			.emitted_imports = segment->imports.size(),
			.import_capacity = segment->imports.capacity(),
			.import_reserve_calls = segment->accounting.import_reserve_calls,
			.pools = {},
			.nodes = {},
	};

	auto const emitted = std::array<std::uint64_t, 6>{
			segment->edges.size(),           segment->qubits.size(),
			segment->controls.size(),        segment->scalars.size(),
			segment->payload_indices.size(), segment->payloads.size()};
	auto const capacities = std::array<std::uint64_t, 6>{
			segment->edges.capacity(),           segment->qubits.capacity(),
			segment->controls.capacity(),        segment->scalars.capacity(),
			segment->payload_indices.capacity(), segment->payloads.capacity()};
	for (std::size_t ordinal = 0; ordinal < snapshot.pools.size(); ++ordinal) {
		snapshot.pools[ordinal] = PoolSnapshot{
				.planned = segment->accounting.planned[ordinal],
				.emitted = emitted[ordinal],
				.capacity = capacities[ordinal],
				.reserve_calls = segment->accounting.reserve_calls[ordinal]};
	}

	snapshot.nodes.reserve(segment->nodes.size());
	for (std::size_t index = 0; index < segment->nodes.size(); ++index) {
		auto const& record = segment->nodes[index];
		auto node = NodeSnapshot{.id = static_cast<std::uint32_t>(index),
		                         .kind = record.kind,
		                         .references = {},
		                         .controls = {},
		                         .offset = record.offset};
		auto append_reference = [&node](NodeRef reference) {
			node.references.push_back(
					ReferenceSnapshot{reference.segment.value, reference.node.value});
		};
		switch (record.kind) {
			case NodeKind::sequence:
				for (std::uint32_t offset = 0; offset < record.edges.count; ++offset) {
					append_reference(segment->edges[record.edges.offset + offset]);
				}
				break;
			case NodeKind::adjoint:
			case NodeKind::control:
			case NodeKind::shift:
				append_reference(record.child);
				break;
			case NodeKind::empty:
			case NodeKind::gate:
				break;
		}
		if (record.kind == NodeKind::control) {
			node.controls.assign(segment->controls.begin() + record.controls.offset,
			                     segment->controls.begin() + record.controls.offset +
			                         record.controls.count);
		}
		snapshot.nodes.push_back(std::move(node));
	}
	return snapshot;
}

template <CircuitCapabilities Caps>
[[nodiscard]] auto inspect_payloads(Circuit<Caps> const& circuit) noexcept
		-> std::span<PayloadValue const> {
	auto const& graph = CircuitAccess::graph(circuit);
	if (!graph || !graph->segment()) {
		return {};
	}
	return graph->segment()->payloads;
}

}  // namespace qsvt_tools::circuit::detail::testing

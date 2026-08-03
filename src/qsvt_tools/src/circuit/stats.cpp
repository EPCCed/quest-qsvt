#include "content_identity.hpp"
#include "semantic_view.hpp"
#include "stats_test_fixture.hpp"

#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <circuit/stats.hpp>
#include <gates/gates.hpp>

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <limits>
#include <memory>
#include <span>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace qsvt_tools::circuit::detail {
namespace testing {
namespace {

thread_local auto active_stats_limits = StatsCheckedLimits{};

auto make_malformed_reference(NodeId target) -> UnitaryCircuit {
	auto segment = SegmentHandle{new ArenaSegment{}};
	segment->edges.reserve(1U);
	segment->nodes.reserve(1U);
	segment->edges.push_back(NodeRef{SegmentSlot{0U}, target});
	segment->nodes.push_back(NodeRecord{
			.kind = NodeKind::sequence,
			.edges = Slice32{.offset = 0U, .count = 1U},
	});
	auto graph =
			std::make_shared<FrozenGraph const>(RegisterShape{0U}, std::move(segment),
	                                        NodeId{0U}, SemanticSummary{}, false);
	return CircuitAccess::make<unitary_capabilities>(std::move(graph));
}

}  // namespace

void set_stats_checked_limits(StatsCheckedLimits limits) noexcept {
	active_stats_limits = std::move(limits);
}

void reset_stats_checked_limits() noexcept {
	active_stats_limits = StatsCheckedLimits{};
}

auto stats_checked_limits() noexcept -> StatsCheckedLimits const& {
	return active_stats_limits;
}

auto make_selected_subroot_circuit() -> UnitaryCircuit {
	auto base = freeze(
			sequence(gate(gates::PauliX{Qubit{0U}}), gate(gates::PauliZ{Qubit{1U}})),
			RegisterShape{2U});
	if (!base) {
		std::terminate();
	}
	auto const& original = CircuitAccess::graph(*base);
	auto graph = std::make_shared<FrozenGraph const>(
			RegisterShape{2U}, original->segment(), NodeId{0U},
			SemanticSummary{
					.used_qubits = {Qubit{0U}},
					.target_qubits = {Qubit{0U}},
					.root_guards = {},
			},
			false);
	return CircuitAccess::make<unitary_capabilities>(std::move(graph));
}

auto make_invalid_reference_circuit() -> UnitaryCircuit {
	return make_malformed_reference(NodeId{1U});
}

auto make_local_cycle_circuit() -> UnitaryCircuit {
	return make_malformed_reference(NodeId{0U});
}

}  // namespace testing
namespace {

constexpr auto maximum_size = std::numeric_limits<std::size_t>::max();

struct PhysicalNodeIdentity {
	ArenaSegment const* segment{};
	std::uint32_t node{};
	auto operator==(PhysicalNodeIdentity const&) const -> bool = default;
};

struct PhysicalNodeHash {
	auto operator()(PhysicalNodeIdentity identity) const noexcept -> std::size_t {
		auto const first = std::hash<ArenaSegment const*>{}(identity.segment);
		auto const second = std::hash<std::uint32_t>{}(identity.node);
		return first ^ (second + 0x9e3779b9U + (first << 6U) + (first >> 2U));
	}
};

class CheckedStats final {
 public:
	explicit CheckedStats(CircuitStorageStats& stats) noexcept : stats_(stats) {}

	void incomplete() noexcept { stats_.complete = false; }

	void add_count(std::size_t& field, std::size_t value) noexcept {
		add(field, value, testing::stats_checked_limits().count_limit);
	}

	void add_bytes(std::size_t& field, std::size_t value) noexcept {
		add(field, value, testing::stats_checked_limits().byte_limit);
	}

	void add_count_bytes(std::size_t& count_field,
	                     std::size_t& byte_field,
	                     std::size_t count,
	                     std::size_t element_size) noexcept {
		add_count(count_field, count);
		add_product(byte_field, count, element_size);
	}

	void add_product(std::size_t& field,
	                 std::size_t count,
	                 std::size_t element_size) noexcept {
		auto const limit = testing::stats_checked_limits().byte_limit;
		if (element_size != 0U && count > maximum_size / element_size) {
			overflow(field);
			return;
		}
		auto const product = count * element_size;
		if (product > limit) {
			overflow(field);
			return;
		}
		add(field, product, limit);
	}

 private:
	// Each entry names a distinct size_t subobject of stats_. Its complete object
	// cannot contain more such subobjects than this byte-derived upper bound.
	static constexpr auto saturated_field_capacity =
			sizeof(CircuitStorageStats) / sizeof(std::size_t);

	[[nodiscard]] auto is_saturated(std::size_t const* field) const noexcept
			-> bool {
		for (std::size_t index = 0; index < saturated_field_count_; ++index) {
			if (saturated_fields_[index] == field) {
				return true;
			}
		}
		return false;
	}

	void add(std::size_t& field, std::size_t value, std::size_t limit) noexcept {
		if (is_saturated(&field)) {
			return;
		}
		if (value > maximum_size - field || field > limit ||
		    value > limit - field) {
			overflow(field);
			return;
		}
		field += value;
	}

	void overflow(std::size_t& field) noexcept {
		if (!is_saturated(&field)) {
			if (saturated_field_count_ == saturated_fields_.size()) {
				std::terminate();
			}
			saturated_fields_[saturated_field_count_] = &field;
			++saturated_field_count_;
		}
		field = maximum_size;
		stats_.overflow = true;
		stats_.complete = false;
	}

	CircuitStorageStats& stats_;
	std::array<std::size_t const*, saturated_field_capacity> saturated_fields_{};
	std::size_t saturated_field_count_{};
};

class PayloadAccounting final {
 public:
	PayloadAccounting(CircuitStorageStats& stats, CheckedStats& checked) noexcept
			: stats_(stats), checked_(checked) {}

	void add(PayloadValue const& payload) {
		std::visit([this](auto const& handle) { add_handle(handle); }, payload);
	}

 private:
	template <class Handle>
	using ContentPointer = decltype(PayloadContentAccess::content_address(
			std::declval<Handle const&>()));

	template <class Handle>
	using PhysicalContentSet = std::unordered_set<ContentPointer<Handle>>;

	template <class Handle>
	void add_content(Handle const& handle,
	                 std::size_t& count,
	                 std::size_t& bytes,
	                 ExactContentIndex<Handle>& exact_contents,
	                 PhysicalContentSet<Handle>& physical_contents,
	                 bool numerical) {
		if (!handle) {
			checked_.incomplete();
			return;
		}
		auto const indexed = exact_contents.intern(
				handle,
				[](Handle const& descriptor, Handle const&) { return descriptor; });
		if (!indexed.first_descriptor) {
			return;
		}
		checked_.add_count(stats_.payload_descriptor_evidence_count, 1U);
		checked_.add_bytes(stats_.payload_descriptor_evidence_bytes,
		                   sizeof(typename Handle::element_type));

		auto const content = PayloadContentAccess::content_address(handle);
		if (physical_contents.insert(content).second) {
			checked_.add_bytes(stats_.physically_retained_payload_content_bytes,
			                   handle->bytes());
			if (numerical) {
				checked_.add_count(stats_.physically_retained_numerical_content_count,
				                   1U);
				checked_.add_bytes(stats_.physically_retained_numerical_content_bytes,
				                   handle->bytes());
			}
		}

		if (!indexed.first_content) {
			return;
		}
		checked_.add_count(count, 1U);
		checked_.add_bytes(bytes, handle->bytes());
	}

	void add_handle(UnitaryHandle const& handle) {
		add_content(handle, stats_.unique_unitary_payload_count,
		            stats_.unique_unitary_payload_bytes, unitaries_,
		            physical_unitaries_, true);
	}

	void add_handle(IsometryHandle const& handle) {
		add_content(handle, stats_.unique_isometry_payload_count,
		            stats_.unique_isometry_payload_bytes, isometries_,
		            physical_isometries_, true);
	}

	void add_handle(DiagonalHandle const& handle) {
		add_content(handle, stats_.unique_diagonal_payload_count,
		            stats_.unique_diagonal_payload_bytes, diagonals_,
		            physical_diagonals_, true);
	}

	void add_handle(PauliHandle const& handle) {
		add_content(handle, stats_.unique_pauli_payload_count,
		            stats_.unique_pauli_payload_bytes, paulis_, physical_paulis_,
		            false);
	}

	void add_handle(DenseProjectorHandle const& handle) {
		add_content(handle, stats_.unique_dense_projector_payload_count,
		            stats_.unique_dense_projector_payload_bytes, dense_projectors_,
		            physical_dense_projectors_, true);
	}

	void add_handle(ProjectorHandle const& handle) {
		if (!handle) {
			checked_.incomplete();
			return;
		}
		auto const indexed = projectors_.intern(
				handle, [](ProjectorHandle const& descriptor, ProjectorHandle const&) {
					return descriptor;
				});
		if (!indexed.first_descriptor) {
			return;
		}
		checked_.add_count(stats_.payload_descriptor_evidence_count, 1U);
		auto const descriptor_bytes = std::visit(
				[]<class ProjectorType>(ProjectorType const&) constexpr {
					if constexpr (std::same_as<ProjectorType, CoordinateProjector>) {
						return sizeof(detail::CoordinateProjectorDescriptor);
					} else {
						return sizeof(detail::ProjectorDescriptor);
					}
				},
				*handle);
		checked_.add_bytes(stats_.payload_descriptor_evidence_bytes,
		                   descriptor_bytes);
		auto const exact = !indexed.first_content;
		if (indexed.first_content) {
			checked_.add_count(stats_.unique_projector_payload_count, 1U);
		}
		std::visit(
				[this, exact, &handle](auto const& projector) {
					using projector_type = std::remove_cvref_t<decltype(projector)>;
					if constexpr (std::same_as<projector_type, CoordinateProjector>) {
						auto const content =
								PayloadContentAccess::content_address(handle);
						if (physical_coordinate_projectors_.insert(content).second) {
							checked_.add_product(
									stats_.physically_retained_payload_content_bytes,
									projector.basis_indices.capacity(), sizeof(std::size_t));
						}
						if (!exact) {
							checked_.add_product(stats_.unique_projector_payload_bytes,
					                         projector.basis_indices.size(),
					                         sizeof(std::size_t));
						}
					} else if constexpr (std::same_as<projector_type,
			                                      IsometryProjector>) {
						add_handle(projector.isometry);
					} else {
						static_assert(std::same_as<projector_type, DenseProjector>);
						add_handle(projector.projector);
					}
				},
				*handle);
	}

	CircuitStorageStats& stats_;
	CheckedStats& checked_;
	ExactContentIndex<UnitaryHandle> unitaries_;
	ExactContentIndex<IsometryHandle> isometries_;
	ExactContentIndex<DiagonalHandle> diagonals_;
	ExactContentIndex<PauliHandle> paulis_;
	ExactContentIndex<DenseProjectorHandle> dense_projectors_;
	ExactContentIndex<ProjectorHandle> projectors_;
	PhysicalContentSet<UnitaryHandle> physical_unitaries_;
	PhysicalContentSet<IsometryHandle> physical_isometries_;
	PhysicalContentSet<DiagonalHandle> physical_diagonals_;
	PhysicalContentSet<PauliHandle> physical_paulis_;
	PhysicalContentSet<DenseProjectorHandle> physical_dense_projectors_;
	std::unordered_set<CoordinateProjectorDescriptor const*>
			physical_coordinate_projectors_;
};

struct LogicalMemoCount {
	std::size_t value{};
	bool saturated{};
};

auto checked_logical_add(LogicalMemoCount left,
                         LogicalMemoCount right,
                         LogicalGateCount& result) noexcept
		-> LogicalMemoCount {
	auto const limit = testing::stats_checked_limits().logical_gate_limit;
	if (left.saturated || right.saturated ||
	    right.value > maximum_size - left.value || left.value > limit ||
	    right.value > limit - left.value) {
		result.overflow = true;
		result.complete = false;
		return LogicalMemoCount{.value = maximum_size, .saturated = true};
	}
	return LogicalMemoCount{.value = left.value + right.value};
}

}  // namespace

namespace testing {

auto probe_checked_stats_add(std::size_t count_first,
                             std::size_t count_second,
                             std::size_t byte_first,
                             std::size_t byte_second) noexcept
		-> CheckedStatsAddProbe {
	auto stats = CircuitStorageStats{};
	auto checked = CheckedStats{stats};
	checked.add_count(stats.unique_segment_count, count_first);
	checked.add_bytes(stats.graph_capacity_bytes, byte_first);
	checked.add_count(stats.unique_segment_count, count_second);
	checked.add_bytes(stats.graph_capacity_bytes, byte_second);
	return CheckedStatsAddProbe{
			.count_value = stats.unique_segment_count,
			.byte_value = stats.graph_capacity_bytes,
			.overflow = stats.overflow,
			.complete = stats.complete,
	};
}

auto probe_checked_stats_add(std::size_t first, std::size_t second) noexcept
		-> CheckedStatsAddProbe {
	return probe_checked_stats_add(first, second, first, second);
}

}  // namespace testing

auto logical_gate_count_checked(FrozenGraph const& graph) -> LogicalGateCount {
	auto result = LogicalGateCount{};
	auto const view = SemanticView{graph};
	auto root = view.root();
	if (!root) {
		result.complete = false;
		return result;
	}

	enum class VisitState : std::uint8_t { gray, black };
	struct Memo {
		VisitState state{VisitState::gray};
		LogicalMemoCount gates{};
	};
	enum class FrameKind : std::uint8_t { enter, leave };
	struct Frame {
		SemanticCursor cursor{};
		FrameKind kind{FrameKind::enter};
	};

	auto memo =
			std::unordered_map<PhysicalNodeIdentity, Memo, PhysicalNodeHash>{};
	auto pending = std::vector<Frame>{Frame{.cursor = *root}};
	auto valid = true;
	while (!pending.empty() && valid) {
		auto const frame = pending.back();
		pending.pop_back();
		auto const identity =
				PhysicalNodeIdentity{frame.cursor.segment, frame.cursor.node.value};
		if (frame.kind == FrameKind::enter) {
			auto found = memo.find(identity);
			if (found != memo.end()) {
				if (found->second.state == VisitState::gray) {
					valid = false;
				}
				continue;
			}
			memo.emplace(identity, Memo{});
			auto node = view.node(frame.cursor);
			if (!node) {
				valid = false;
				continue;
			}
			pending.push_back(
					Frame{.cursor = frame.cursor, .kind = FrameKind::leave});
			for (auto index = node->child_count(); index > 0U; --index) {
				auto child = view.child(frame.cursor, index - 1U);
				if (!child) {
					valid = false;
					break;
				}
				pending.push_back(Frame{.cursor = *child});
			}
			continue;
		}

		auto node = view.node(frame.cursor);
		if (!node) {
			valid = false;
			continue;
		}
		auto gates = LogicalMemoCount{};
		if (node->kind == NodeKind::gate) {
			gates = checked_logical_add(gates, LogicalMemoCount{.value = 1U}, result);
		}
		for (std::size_t index = 0; index < node->child_count(); ++index) {
			auto child = view.child(frame.cursor, index);
			if (!child) {
				valid = false;
				break;
			}
			auto const child_identity =
					PhysicalNodeIdentity{child->segment, child->node.value};
			auto const child_memo = memo.find(child_identity);
			if (child_memo == memo.end() ||
			    child_memo->second.state != VisitState::black) {
				valid = false;
				break;
			}
			gates = checked_logical_add(gates, child_memo->second.gates, result);
		}
		if (!valid) {
			continue;
		}
		auto& current = memo.at(identity);
		current.gates = gates;
		current.state = VisitState::black;
	}

	if (!valid) {
		result.complete = false;
		return result;
	}
	auto const root_identity =
			PhysicalNodeIdentity{root->segment, root->node.value};
	auto const found = memo.find(root_identity);
	if (found == memo.end() || found->second.state != VisitState::black) {
		result.complete = false;
		return result;
	}
	result.value = found->second.gates.value;
	return result;
}

auto storage_stats_semantic(void const* graph_pointer) -> CircuitStorageStats {
	auto const graph_pointers = std::array{graph_pointer};
	return storage_stats_semantic(graph_pointers);
}

auto storage_stats_semantic(std::span<void const* const> graph_pointers)
		-> CircuitStorageStats {
	auto stats = CircuitStorageStats{};
	auto checked = CheckedStats{stats};
	auto retained_graphs = std::unordered_set<FrozenGraph const*>{};
	auto retained = std::unordered_set<ArenaSegment const*>{};
	auto pending = std::vector<ArenaSegment const*>{};
	auto payloads = PayloadAccounting{stats, checked};
	auto logical = LogicalGateCount{};
	auto logical_total = LogicalMemoCount{};
	auto const* validation_graph = static_cast<FrozenGraph const*>(nullptr);
	for (auto const* graph_pointer : graph_pointers) {
		if (graph_pointer == nullptr) {
			checked.incomplete();
			continue;
		}
		auto const* graph = static_cast<FrozenGraph const*>(graph_pointer);
		validation_graph = graph;
		auto const root_logical = logical_gate_count_checked(*graph);
		logical_total = checked_logical_add(
				logical_total,
				LogicalMemoCount{.value = root_logical.value,
		                     .saturated = root_logical.overflow},
				logical);
		logical.complete = logical.complete && root_logical.complete;
		logical.overflow = logical.overflow || root_logical.overflow;
		if (!retained_graphs.insert(graph).second) {
			continue;
		}
		checked.add_bytes(stats.graph_capacity_bytes, sizeof(FrozenGraph));
		checked.add_product(stats.graph_capacity_bytes,
		                    graph->summary().used_qubits.capacity(), sizeof(Qubit));
		checked.add_product(stats.graph_capacity_bytes,
		                    graph->summary().target_qubits.capacity(),
		                    sizeof(Qubit));
		checked.add_product(stats.graph_capacity_bytes,
		                    graph->summary().root_guards.capacity(),
		                    sizeof(Control));
		pending.push_back(graph->segment().get());
	}
	stats.logical_gate_count = logical_total.value;
	stats.overflow = stats.overflow || logical.overflow;
	stats.complete = stats.complete && logical.complete && !stats.overflow;

	if (validation_graph == nullptr) {
		return stats;
	}
	auto const view = SemanticView{*validation_graph};
	while (!pending.empty()) {
		auto const* segment = pending.back();
		pending.pop_back();
		if (segment == nullptr) {
			checked.incomplete();
			continue;
		}
		if (!retained.insert(segment).second) {
			continue;
		}

		checked.add_count(stats.unique_segment_count, 1U);
		checked.add_count_bytes(stats.unique_physical_node_count,
		                        stats.physical_node_bytes, segment->nodes.size(),
		                        sizeof(NodeRecord));
		checked.add_count_bytes(stats.edge_count, stats.edge_bytes,
		                        segment->edges.size(), sizeof(NodeRef));
		checked.add_count_bytes(stats.qubit_operand_count,
		                        stats.qubit_operand_bytes, segment->qubits.size(),
		                        sizeof(Qubit));
		checked.add_count_bytes(stats.control_count, stats.control_bytes,
		                        segment->controls.size(), sizeof(Control));
		checked.add_count_bytes(stats.scalar_count, stats.scalar_bytes,
		                        segment->scalars.size(), sizeof(double));
		checked.add_count_bytes(
				stats.payload_index_count, stats.payload_index_bytes,
				segment->payload_indices.size(), sizeof(std::uint32_t));
		checked.add_count_bytes(stats.payload_table_entry_count,
		                        stats.payload_table_bytes, segment->payloads.size(),
		                        sizeof(PayloadValue));
		checked.add_count_bytes(stats.import_handle_count,
		                        stats.import_handle_bytes, segment->imports.size(),
		                        sizeof(SegmentHandle));

		checked.add_bytes(stats.graph_capacity_bytes, sizeof(ArenaSegment));
		checked.add_product(stats.graph_capacity_bytes, segment->nodes.capacity(),
		                    sizeof(NodeRecord));
		checked.add_product(stats.graph_capacity_bytes, segment->edges.capacity(),
		                    sizeof(NodeRef));
		checked.add_product(stats.graph_capacity_bytes, segment->qubits.capacity(),
		                    sizeof(Qubit));
		checked.add_product(stats.graph_capacity_bytes,
		                    segment->controls.capacity(), sizeof(Control));
		checked.add_product(stats.graph_capacity_bytes, segment->scalars.capacity(),
		                    sizeof(double));
		checked.add_product(stats.graph_capacity_bytes,
		                    segment->payload_indices.capacity(),
		                    sizeof(std::uint32_t));
		checked.add_product(stats.graph_capacity_bytes,
		                    segment->payloads.capacity(), sizeof(PayloadValue));
		checked.add_product(stats.graph_capacity_bytes, segment->imports.capacity(),
		                    sizeof(SegmentHandle));

		for (auto const& imported : segment->imports) {
			if (!imported) {
				checked.incomplete();
				continue;
			}
			pending.push_back(imported.get());
		}
		for (auto const& payload : segment->payloads) {
			payloads.add(payload);
		}
		for (std::size_t index = 0; index < segment->nodes.size(); ++index) {
			auto const cursor =
					SemanticCursor{segment, NodeId{static_cast<std::uint32_t>(index)}};
			auto node = view.node(cursor);
			if (!node) {
				checked.incomplete();
				continue;
			}
			for (std::size_t child_index = 0; child_index < node->child_count();
			     ++child_index) {
				if (!view.child(cursor, child_index)) {
					checked.incomplete();
				}
			}
		}
	}

	checked.add_bytes(stats.total_unique_payload_bytes,
	                  stats.unique_unitary_payload_bytes);
	checked.add_bytes(stats.total_unique_payload_bytes,
	                  stats.unique_isometry_payload_bytes);
	checked.add_bytes(stats.total_unique_payload_bytes,
	                  stats.unique_diagonal_payload_bytes);
	checked.add_bytes(stats.total_unique_payload_bytes,
	                  stats.unique_pauli_payload_bytes);
	checked.add_bytes(stats.total_unique_payload_bytes,
	                  stats.unique_dense_projector_payload_bytes);
	checked.add_bytes(stats.total_unique_payload_bytes,
	                  stats.unique_projector_payload_bytes);
	checked.add_bytes(stats.total_unique_persistent_host_bytes,
	                  stats.graph_capacity_bytes);
	checked.add_bytes(stats.total_unique_persistent_host_bytes,
	                  stats.physically_retained_payload_content_bytes);
	checked.add_bytes(stats.total_unique_persistent_host_bytes,
	                  stats.payload_descriptor_evidence_bytes);
	return stats;
}

}  // namespace qsvt_tools::circuit::detail

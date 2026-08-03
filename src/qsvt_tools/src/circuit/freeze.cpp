#include <circuit/freeze.hpp>

#include "arena.hpp"
#include "content_identity.hpp"
#include "freeze_inspector.hpp"
#include "frozen_graph.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace qsvt_tools::circuit::detail {
namespace {

struct QubitTrace {
	std::int64_t coordinate{};
	std::uint32_t original{};
	std::int64_t offset{};
	ExpressionPath path;
	std::string_view gate;
};

struct GuardTrace {
	QubitTrace qubit;
	bool on{};
};

struct TracedSummary {
	std::vector<QubitTrace> used;
	std::vector<QubitTrace> targets;
	std::vector<GuardTrace> guards;
};

auto summary_trace_count(TracedSummary const& summary) noexcept
		-> std::uint64_t {
	return summary.used.size() + summary.targets.size() + summary.guards.size();
}

struct TopologyRef {
	bool imported{};
	bool barrier{};
	std::uint64_t local{};
	std::shared_ptr<FrozenGraph const> graph;
	bool empty{};
};

struct PlannedResult {
	TopologyRef topology;
	TracedSummary summary;
};

template <typename Type>
concept CarriesTracedSummary = requires(Type value) { value.summary; };

static_assert(!CarriesTracedSummary<TopologyRef>);
static_assert(CarriesTracedSummary<PlannedResult>);

struct PlannedNode {
	NodeKind kind{NodeKind::empty};
	ErasedGate gate;
	std::vector<TopologyRef> children;
	std::vector<Control> controls;
	std::int64_t offset{};
};

struct SequenceFrame {
	std::size_t expected_child_count{};
	std::size_t completed_child_count{};
	std::size_t logical_child_count{};
	std::vector<TopologyRef> children;
	TracedSummary summary;
	std::set<std::int64_t> used_coordinates;
	std::set<std::int64_t> target_coordinates;
};

struct SharedMemo {
	SharedExpressionToken identity{};
	PlannedResult result;
	ExpressionPath first_child_path;
};

struct ImportedRootMemo {
	ArenaSegment const* segment{};
	NodeId root{};
	std::shared_ptr<FrozenGraph const> graph;
	TracedSummary summary;
	ExpressionPath first_path;
};

auto qubit_less(QubitTrace const& left, QubitTrace const& right) -> bool {
	return left.coordinate < right.coordinate;
}

auto guard_less(GuardTrace const& left, GuardTrace const& right) -> bool {
	return std::pair{left.qubit.coordinate, left.on} <
	       std::pair{right.qubit.coordinate, right.on};
}

void sort_unique_qubits(std::vector<QubitTrace>& values) {
	std::ranges::stable_sort(values, qubit_less);
	values.erase(std::ranges::unique(values, {}, &QubitTrace::coordinate).begin(),
	             values.end());
}

void sort_unique_guards(std::vector<GuardTrace>& guards) {
	std::ranges::stable_sort(guards, guard_less);
	guards.erase(std::ranges::unique(guards, {},
	                                 [](GuardTrace const& guard) {
																		 return std::pair{guard.qubit.coordinate,
		                                                  guard.on};
																	 })
	                 .begin(),
	             guards.end());
}

auto semantic_summary(TracedSummary const& traced) -> SemanticSummary {
	auto summary = SemanticSummary{};
	std::ranges::transform(
			traced.used, std::back_inserter(summary.used_qubits),
			[](QubitTrace const& trace) {
				return Qubit{static_cast<std::uint32_t>(trace.coordinate)};
			});
	std::ranges::transform(
			traced.targets, std::back_inserter(summary.target_qubits),
			[](QubitTrace const& trace) {
				return Qubit{static_cast<std::uint32_t>(trace.coordinate)};
			});
	std::ranges::transform(
			traced.guards, std::back_inserter(summary.root_guards),
			[](GuardTrace const& guard) {
				return Control{
						Qubit{static_cast<std::uint32_t>(guard.qubit.coordinate)},
						guard.on};
			});
	return summary;
}

auto replace_prefix(ExpressionPath path,
                    ExpressionPath const& old_prefix,
                    ExpressionPath const& new_prefix) -> ExpressionPath {
	if (path.elements.size() < old_prefix.elements.size() ||
	    !std::ranges::equal(
					old_prefix.elements,
					std::span{path.elements}.first(old_prefix.elements.size()))) {
		return path;
	}
	auto rebased = new_prefix.elements;
	rebased.insert(rebased.end(),
	               path.elements.begin() +
	                   static_cast<std::ptrdiff_t>(old_prefix.elements.size()),
	               path.elements.end());
	path.elements = std::move(rebased);
	return path;
}

void rebase_summary(TracedSummary& summary,
                    ExpressionPath const& old_prefix,
                    ExpressionPath const& new_prefix) {
	for (auto& trace : summary.used) {
		trace.path = replace_prefix(std::move(trace.path), old_prefix, new_prefix);
	}
	for (auto& trace : summary.targets) {
		trace.path = replace_prefix(std::move(trace.path), old_prefix, new_prefix);
	}
	for (auto& guard : summary.guards) {
		guard.qubit.path =
				replace_prefix(std::move(guard.qubit.path), old_prefix, new_prefix);
	}
}

auto error(FreezeErrorCode code,
           ExpressionPath path,
           std::string_view gate = {},
           std::array<std::int64_t, 4> context = {},
           std::uint8_t context_size = 0U) -> FreezeError {
	return FreezeError{.code = code,
	                   .path = std::move(path),
	                   .gate = gate,
	                   .context = context,
	                   .context_size = context_size,
	                   .cause = std::nullopt};
}

auto context_value(std::uint64_t value) noexcept -> std::int64_t {
	constexpr auto maximum =
			static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
	return static_cast<std::int64_t>(std::min(value, maximum));
}

auto checked_add(std::int64_t left, std::int64_t right) noexcept
		-> std::optional<std::int64_t> {
	if ((right > 0 && left > std::numeric_limits<std::int64_t>::max() - right) ||
	    (right < 0 && left < std::numeric_limits<std::int64_t>::min() - right)) {
		return std::nullopt;
	}
	return left + right;
}

auto saturated_add(std::int64_t left, std::int64_t right) noexcept
		-> std::int64_t {
	if (auto const result = checked_add(left, right)) {
		return *result;
	}
	return right < 0 ? std::numeric_limits<std::int64_t>::min()
	                 : std::numeric_limits<std::int64_t>::max();
}

class PayloadSourceIndex final {
 public:
	[[nodiscard]] auto insert(PayloadValue const& payload, std::size_t ordinal)
			-> bool {
		return std::visit(
				[this, ordinal](auto const& handle) {
					return selected(handle).try_emplace(handle.get(), ordinal).second;
				},
				payload);
	}

	[[nodiscard]] auto find(PayloadValue const& payload) const
			-> std::optional<std::size_t> {
		return std::visit(
				[this](auto const& handle) -> std::optional<std::size_t> {
					auto const& index = selected(handle);
					auto const found = index.find(handle.get());
					return found == index.end()
			               ? std::nullopt
			               : std::optional<std::size_t>{found->second};
				},
				payload);
	}

 private:
	template <class Handle>
	using Index = std::unordered_map<DescriptorPointer<Handle>, std::size_t>;

	template <class Handle>
	[[nodiscard]] auto selected(Handle const&) -> Index<Handle>& {
		if constexpr (std::same_as<Handle, UnitaryHandle>) {
			return unitaries_;
		} else if constexpr (std::same_as<Handle, IsometryHandle>) {
			return isometries_;
		} else if constexpr (std::same_as<Handle, DiagonalHandle>) {
			return diagonals_;
		} else if constexpr (std::same_as<Handle, PauliHandle>) {
			return paulis_;
		} else if constexpr (std::same_as<Handle, DenseProjectorHandle>) {
			return dense_projectors_;
		} else {
			static_assert(std::same_as<Handle, ProjectorHandle>);
			return projectors_;
		}
	}

	template <class Handle>
	[[nodiscard]] auto selected(Handle const&) const -> Index<Handle> const& {
		if constexpr (std::same_as<Handle, UnitaryHandle>) {
			return unitaries_;
		} else if constexpr (std::same_as<Handle, IsometryHandle>) {
			return isometries_;
		} else if constexpr (std::same_as<Handle, DiagonalHandle>) {
			return diagonals_;
		} else if constexpr (std::same_as<Handle, PauliHandle>) {
			return paulis_;
		} else if constexpr (std::same_as<Handle, DenseProjectorHandle>) {
			return dense_projectors_;
		} else {
			static_assert(std::same_as<Handle, ProjectorHandle>);
			return projectors_;
		}
	}

	Index<UnitaryHandle> unitaries_;
	Index<IsometryHandle> isometries_;
	Index<DiagonalHandle> diagonals_;
	Index<PauliHandle> paulis_;
	Index<DenseProjectorHandle> dense_projectors_;
	Index<ProjectorHandle> projectors_;
};

struct StoragePlan final {
	std::uint64_t node_count{};
	std::array<std::uint64_t, 6> pool_counts{};
	std::vector<std::shared_ptr<FrozenGraph const>> imports;
	std::unordered_map<ArenaSegment const*, std::size_t> import_indices;
	std::vector<PayloadValue> payload_sources;
	PayloadSourceIndex payload_source_indices;
	std::vector<PayloadValue> payloads;
};

class ContentPool final {
 public:
	[[nodiscard]] auto intern_numerical_payload(PayloadValue payload)
			-> PayloadValue {
		return std::visit(
				[this](auto const& handle) -> PayloadValue {
					using handle_type = std::remove_cvref_t<decltype(handle)>;
					if constexpr (std::same_as<handle_type, UnitaryHandle> ||
			                  std::same_as<handle_type, IsometryHandle> ||
			                  std::same_as<handle_type, DiagonalHandle> ||
			                  std::same_as<handle_type, DenseProjectorHandle>) {
						return this->intern(handle);
					} else {
						return handle;
					}
				},
				std::move(payload));
	}

	[[nodiscard]] auto intern_projector_payload(PayloadValue payload)
			-> PayloadValue {
		if (!std::holds_alternative<ProjectorHandle>(payload)) {
			return payload;
		}
		auto const& descriptor = std::get<ProjectorHandle>(payload);
		if (!descriptor) {
			return descriptor;
		}
		return std::visit(
				[this, &descriptor](auto const& projector) -> PayloadValue {
					using projector_type = std::remove_cvref_t<decltype(projector)>;
					if constexpr (std::same_as<projector_type, CoordinateProjector>) {
						return intern_numerical(descriptor, coordinate_projectors_);
					} else if constexpr (std::same_as<projector_type,
			                                      IsometryProjector>) {
						return PayloadContentAccess::share_nested_content(
								descriptor,
								retained_descriptor(projector.isometry, isometries_));
					} else if constexpr (std::same_as<projector_type, DenseProjector>) {
						return PayloadContentAccess::share_nested_content(
								descriptor,
								retained_descriptor(projector.projector, dense_projectors_));
					} else {
						return descriptor;
					}
				},
				*descriptor);
	}

 private:
	template <class Handle>
	[[nodiscard]] static auto retained_descriptor(
			Handle const& source,
			ExactContentIndex<Handle> const& index) -> Handle {
		auto const* retained = index.retained_alias(source);
		assert(retained != nullptr);
		return retained == nullptr ? source : *retained;
	}

	template <class Handle>
	[[nodiscard]] auto intern_numerical(Handle const& handle,
	                                    ExactContentIndex<Handle>& canonical)
			-> Handle {
		auto const indexed = canonical.intern(
				handle, [](Handle const& descriptor, Handle const& retained) {
					return PayloadContentAccess::share_content(descriptor, retained);
				});
		return indexed.retained;
	}

	[[nodiscard]] auto intern(UnitaryHandle const& handle) -> UnitaryHandle {
		return intern_numerical(handle, unitaries_);
	}
	[[nodiscard]] auto intern(IsometryHandle const& handle) -> IsometryHandle {
		return intern_numerical(handle, isometries_);
	}
	[[nodiscard]] auto intern(DiagonalHandle const& handle) -> DiagonalHandle {
		return intern_numerical(handle, diagonals_);
	}
	[[nodiscard]] auto intern(DenseProjectorHandle const& handle)
			-> DenseProjectorHandle {
		return intern_numerical(handle, dense_projectors_);
	}
	ExactContentIndex<UnitaryHandle> unitaries_;
	ExactContentIndex<IsometryHandle> isometries_;
	ExactContentIndex<DiagonalHandle> diagonals_;
	ExactContentIndex<DenseProjectorHandle> dense_projectors_;
	ExactContentIndex<ProjectorHandle> coordinate_projectors_;
};

auto checked_pool_add(StoragePlan& plan,
                      std::size_t ordinal,
                      std::size_t amount) -> std::expected<void, FreezeError> {
	static_assert(sizeof(std::size_t) <= sizeof(std::uint64_t));
	auto const converted = static_cast<std::uint64_t>(amount);
	if (converted >
	    std::numeric_limits<std::uint64_t>::max() - plan.pool_counts[ordinal]) {
		return std::unexpected(error(FreezeErrorCode::pool_offset_overflow, {}, {},
		                             {static_cast<std::int64_t>(ordinal),
		                              std::numeric_limits<std::int64_t>::max()},
		                             2U));
	}
	plan.pool_counts[ordinal] += converted;
	return {};
}

auto make_storage_plan(std::vector<PlannedNode> const& planned)
		-> std::expected<StoragePlan, FreezeError> {
	auto plan = StoragePlan{.node_count = planned.size(),
	                        .pool_counts = {},
	                        .imports = {},
	                        .import_indices = {},
	                        .payload_sources = {},
	                        .payload_source_indices = {},
	                        .payloads = {}};
	auto add_import = [&plan](TopologyRef const& reference) {
		if (!reference.imported) {
			return;
		}
		auto const identity = reference.graph->segment().get();
		if (plan.import_indices.try_emplace(identity, plan.imports.size()).second) {
			plan.imports.push_back(reference.graph);
		}
	};

	for (auto const& node : planned) {
		switch (node.kind) {
			case NodeKind::gate:
				if (auto counted = checked_pool_add(plan, 1U, node.gate.targets.size());
				    !counted) {
					return std::unexpected(counted.error());
				}
				if (auto counted = checked_pool_add(plan, 3U, node.gate.scalars.size());
				    !counted) {
					return std::unexpected(counted.error());
				}
				if (auto counted =
				        checked_pool_add(plan, 4U, node.gate.payloads.size());
				    !counted) {
					return std::unexpected(counted.error());
				}
				for (auto const& payload : node.gate.payloads) {
					if (plan.payload_source_indices.insert(payload,
					                                       plan.payload_sources.size())) {
						plan.payload_sources.push_back(payload);
					}
				}
				break;
			case NodeKind::sequence:
				if (auto counted = checked_pool_add(plan, 0U, node.children.size());
				    !counted) {
					return std::unexpected(counted.error());
				}
				break;
			case NodeKind::control:
				if (auto counted = checked_pool_add(plan, 2U, node.controls.size());
				    !counted) {
					return std::unexpected(counted.error());
				}
				break;
			default:
				break;
		}
		for (auto const& child : node.children) {
			add_import(child);
		}
	}
	auto content_pool = ContentPool{};
	plan.payloads = plan.payload_sources;
	std::ranges::transform(
			plan.payloads, plan.payloads.begin(),
			[&content_pool](PayloadValue payload) {
				return content_pool.intern_numerical_payload(std::move(payload));
			});
	std::ranges::transform(
			plan.payloads, plan.payloads.begin(),
			[&content_pool](PayloadValue payload) {
				return content_pool.intern_projector_payload(std::move(payload));
			});
	plan.pool_counts[5] = plan.payloads.size();

	auto const& limits = testing::checked_count_limits();
	auto const node_limit = std::min(limits.nodes, testing::maximum_node_count);
	if (plan.node_count > node_limit) {
		return std::unexpected(error(FreezeErrorCode::node_id_overflow, {}, {},
		                             {context_value(plan.node_count)}, 1U));
	}
	auto const import_count = plan.imports.size();
	auto const import_limit =
			std::min(limits.imports, testing::maximum_slice_count);
	if (import_count > import_limit) {
		return std::unexpected(error(FreezeErrorCode::segment_slot_overflow, {}, {},
		                             {context_value(import_count)}, 1U));
	}
	for (std::size_t ordinal = 0; ordinal < plan.pool_counts.size(); ++ordinal) {
		auto const count = plan.pool_counts[ordinal];
		auto const element_limit =
				std::min(limits.pool_elements[ordinal], testing::maximum_slice_count);
		if (count > element_limit) {
			return std::unexpected(error(
					FreezeErrorCode::pool_offset_overflow, {}, {},
					{static_cast<std::int64_t>(ordinal), context_value(count)}, 2U));
		}
		auto const element_size = testing::pool_element_size(ordinal);
		auto const byte_limit =
				std::min(limits.pool_bytes[ordinal], testing::maximum_byte_count);
		if (count > byte_limit / element_size) {
			return std::unexpected(
					error(FreezeErrorCode::byte_count_overflow, {}, {},
			          {static_cast<std::int64_t>(ordinal), context_value(count),
			           static_cast<std::int64_t>(element_size)},
			          3U));
		}
	}
	return plan;
}

class Emitter final {
 public:
	Emitter(std::vector<PlannedNode> const& planned, StoragePlan plan)
			: planned_(planned),
				plan_(std::move(plan)),
				segment_(new ArenaSegment{}) {}

	void reserve() {
		segment_->accounting.planned_nodes = plan_.node_count;
		segment_->accounting.planned_imports = plan_.imports.size();
		segment_->accounting.planned = plan_.pool_counts;
		segment_->nodes.reserve(static_cast<std::size_t>(plan_.node_count));
		segment_->edges.reserve(static_cast<std::size_t>(plan_.pool_counts[0]));
		segment_->qubits.reserve(static_cast<std::size_t>(plan_.pool_counts[1]));
		segment_->controls.reserve(static_cast<std::size_t>(plan_.pool_counts[2]));
		segment_->scalars.reserve(static_cast<std::size_t>(plan_.pool_counts[3]));
		segment_->payload_indices.reserve(
				static_cast<std::size_t>(plan_.pool_counts[4]));
		segment_->payloads.reserve(static_cast<std::size_t>(plan_.pool_counts[5]));
		segment_->imports.reserve(plan_.imports.size());
		segment_->accounting.reserve_calls.fill(1U);
		segment_->accounting.node_reserve_calls = 1U;
		segment_->accounting.import_reserve_calls = 1U;
		for (auto const& graph : plan_.imports) {
			segment_->imports.push_back(graph->segment());
		}
		segment_->payloads.insert(segment_->payloads.end(), plan_.payloads.begin(),
		                          plan_.payloads.end());
	}

	void emit() {
		for (auto const& node : planned_) {
			auto record = NodeRecord{.kind = node.kind};
			switch (node.kind) {
				case NodeKind::gate:
					record.gate_ordinal = node.gate.ordinal;
					record.targets = append_slice(segment_->qubits, node.gate.targets);
					record.scalars = append_slice(segment_->scalars, node.gate.scalars);
					record.payload_indices = payload_slice(node.gate.payloads);
					break;
				case NodeKind::sequence: {
					auto references = std::vector<NodeRef>{};
					references.reserve(node.children.size());
					std::ranges::transform(
							node.children, std::back_inserter(references),
							[this](auto const& child) { return reference(child); });
					record.edges = append_slice(segment_->edges, references);
					break;
				}
				case NodeKind::adjoint:
					record.child = reference(node.children.front());
					break;
				case NodeKind::control:
					record.child = reference(node.children.front());
					record.controls = append_slice(segment_->controls, node.controls);
					break;
				case NodeKind::shift:
					record.child = reference(node.children.front());
					record.offset = node.offset;
					break;
				case NodeKind::empty:
					break;
			}
			segment_->nodes.push_back(record);
		}
	}

	[[nodiscard]] auto segment() && -> SegmentHandle {
		return std::move(segment_);
	}

 private:
	[[nodiscard]] auto reference(TopologyRef const& reference) const -> NodeRef {
		if (!reference.imported) {
			assert(reference.local <= std::numeric_limits<std::uint32_t>::max());
			return NodeRef{SegmentSlot{0U},
			               NodeId{static_cast<std::uint32_t>(reference.local)}};
		}
		auto const identity = reference.graph->segment().get();
		auto const found = plan_.import_indices.find(identity);
		assert(found != plan_.import_indices.end());
		auto const distance =
				found == plan_.import_indices.end() ? std::size_t{} : found->second;
		assert(static_cast<std::uint64_t>(distance) <
		       std::numeric_limits<std::uint32_t>::max());
		auto const index = static_cast<std::uint32_t>(distance);
		return NodeRef{SegmentSlot{index + 1U}, reference.graph->root()};
	}

	template <class Pool, class Values>
	auto append_slice(Pool& pool, Values const& values) -> Slice32 {
		assert(pool.size() <= std::numeric_limits<std::uint32_t>::max());
		assert(values.size() <= std::numeric_limits<std::uint32_t>::max());
		assert(values.size() <=
		       std::numeric_limits<std::uint32_t>::max() - pool.size());
		auto const offset = static_cast<std::uint32_t>(pool.size());
		pool.insert(pool.end(), values.begin(), values.end());
		return Slice32{offset, static_cast<std::uint32_t>(values.size())};
	}

	auto payload_slice(std::vector<ErasedPayload> const& payloads) -> Slice32 {
		assert(segment_->payload_indices.size() <=
		       std::numeric_limits<std::uint32_t>::max());
		assert(payloads.size() <= std::numeric_limits<std::uint32_t>::max());
		assert(payloads.size() <= std::numeric_limits<std::uint32_t>::max() -
		                              segment_->payload_indices.size());
		auto const offset =
				static_cast<std::uint32_t>(segment_->payload_indices.size());
		for (auto const& payload : payloads) {
			auto const found = plan_.payload_source_indices.find(payload);
			assert(found.has_value());
			segment_->payload_indices.push_back(
					static_cast<std::uint32_t>(found.value_or(0U)));
		}
		return Slice32{offset, static_cast<std::uint32_t>(payloads.size())};
	}

	std::vector<PlannedNode> const& planned_;
	StoragePlan const plan_;
	SegmentHandle segment_;
};

}  // namespace

class FreezePlanner::Impl final {
 public:
	explicit Impl(RegisterShape shape) : shape_(shape) {
		testing::set_freeze_planner_summary_stats({});
	}

	auto gate(ErasedGate gate, ExpressionPath path)
			-> std::expected<void, FreezeError> {
		if (gate.validation_error) {
			auto failure =
					error(FreezeErrorCode::invalid_gate, std::move(path), gate.name);
			failure.cause = gate.validation_error;
			return std::unexpected(std::move(failure));
		}
		for (auto const target : gate.targets) {
			auto const trace =
					QubitTrace{.coordinate = static_cast<std::int64_t>(target.value),
			               .original = target.value,
			               .offset = 0,
			               .path = path,
			               .gate = gate.name};
			if (auto valid = validate_trace(trace, current_offset_); !valid) {
				return valid;
			}
		}
		auto summary = TracedSummary{};
		for (auto const target : gate.targets) {
			auto trace =
					QubitTrace{.coordinate = static_cast<std::int64_t>(target.value),
			               .original = target.value,
			               .offset = 0,
			               .path = path,
			               .gate = gate.name};
			summary.used.push_back(trace);
			summary.targets.push_back(std::move(trace));
		}
		sort_unique_qubits(summary.used);
		sort_unique_qubits(summary.targets);
		auto topology = append(PlannedNode{.kind = NodeKind::gate,
		                                   .gate = std::move(gate),
		                                   .children = {},
		                                   .controls = {},
		                                   .offset = {}},
		                       false);
		push_result(PlannedResult{.topology = std::move(topology),
		                          .summary = std::move(summary)});
		return {};
	}

	void begin_sequence(std::size_t child_count) {
		sequence_frames_.emplace_back();
		auto& frame = sequence_frames_.back();
		frame.expected_child_count = child_count;
		frame.children.reserve(child_count);
		auto const summary_capacity =
				std::min(child_count, static_cast<std::size_t>(shape_.qubits));
		frame.summary.used.reserve(summary_capacity);
		frame.summary.targets.reserve(summary_capacity);
	}

	void end_sequence_child() {
		assert(!sequence_frames_.empty());
		assert(!results_.empty());
		auto child = pop_result();
		auto& frame = sequence_frames_.back();
		++frame.completed_child_count;
		assert(frame.completed_child_count <= frame.expected_child_count);
		if (child.topology.empty) {
			return;
		}

		fold_sequence_summary(frame, std::move(child.summary));
		append_sequence_topology(frame, std::move(child.topology));
	}

	auto end_sequence(ExpressionPath) -> std::expected<void, FreezeError> {
		assert(!sequence_frames_.empty());
		auto frame = std::move(sequence_frames_.back());
		sequence_frames_.pop_back();
		assert(frame.completed_child_count == frame.expected_child_count);
		live_sequence_summary_traces_ -= summary_trace_count(frame.summary);
		sort_unique_qubits(frame.summary.used);
		sort_unique_qubits(frame.summary.targets);
		sort_unique_guards(frame.summary.guards);

		if (frame.logical_child_count == 0U) {
			push_result(empty_result());
			return {};
		}
		if (frame.logical_child_count == 1U) {
			assert(frame.children.size() == 1U);
			push_result(PlannedResult{.topology = std::move(frame.children.front()),
			                          .summary = std::move(frame.summary)});
			return {};
		}

		auto topology = append(PlannedNode{.kind = NodeKind::sequence,
		                                   .gate = {},
		                                   .children = std::move(frame.children),
		                                   .controls = {},
		                                   .offset = {}},
		                       false);
		push_result(PlannedResult{.topology = std::move(topology),
		                          .summary = std::move(frame.summary)});
		return {};
	}

	auto adjoint(ExpressionPath) -> std::expected<void, FreezeError> {
		auto child = pop_result();
		if (child.topology.empty) {
			push_result(empty_result());
			return {};
		}
		if (!child.topology.imported && !child.topology.barrier &&
		    nodes_[child.topology.local].kind == NodeKind::adjoint) {
			auto topology = nodes_[child.topology.local].children.front();
			push_result(PlannedResult{.topology = std::move(topology),
			                          .summary = std::move(child.summary)});
			return {};
		}
		auto summary = std::move(child.summary);
		auto children = std::vector<TopologyRef>{};
		children.push_back(std::move(child.topology));
		auto topology = append(PlannedNode{.kind = NodeKind::adjoint,
		                                   .gate = {},
		                                   .children = std::move(children),
		                                   .controls = {},
		                                   .offset = 0},
		                       false);
		push_result(PlannedResult{.topology = std::move(topology),
		                          .summary = std::move(summary)});
		return {};
	}

	auto begin_control(std::span<Control const> controls, ExpressionPath path)
			-> std::expected<void, FreezeError> {
		for (auto const control : controls) {
			auto const trace = QubitTrace{
					.coordinate = static_cast<std::int64_t>(control.qubit.value),
					.original = control.qubit.value,
					.offset = 0,
					.path = path,
					.gate = {}};
			if (auto valid = validate_trace(trace, current_offset_); !valid) {
				return valid;
			}
		}
		return {};
	}

	auto end_control(std::span<Control const> controls, ExpressionPath path)
			-> std::expected<void, FreezeError> {
		auto child = pop_result();
		if (child.topology.empty) {
			push_result(empty_result());
			return {};
		}
		if (controls.empty()) {
			push_result(std::move(child));
			return {};
		}
		for (auto const control : controls) {
			auto const resolved = checked_add(
					static_cast<std::int64_t>(control.qubit.value), current_offset_);
			assert(resolved);
			if (std::ranges::any_of(
							child.summary.targets, [control](QubitTrace const& target) {
								return target.coordinate ==
				               static_cast<std::int64_t>(control.qubit.value);
							})) {
				return std::unexpected(error(FreezeErrorCode::control_target_overlap,
				                             std::move(path), {}, {*resolved}, 1U));
			}
			if (std::ranges::any_of(
							child.summary.guards, [control](GuardTrace const& guard) {
								return guard.qubit.coordinate ==
				                   static_cast<std::int64_t>(control.qubit.value) &&
				               guard.on != control.on;
							})) {
				return std::unexpected(error(FreezeErrorCode::conflicting_control,
				                             std::move(path), {}, {*resolved}, 1U));
			}
		}
		auto summary = std::move(child.summary);
		for (auto const control : controls) {
			auto trace = QubitTrace{
					.coordinate = static_cast<std::int64_t>(control.qubit.value),
					.original = control.qubit.value,
					.offset = 0,
					.path = path,
					.gate = {}};
			summary.used.push_back(trace);
			summary.guards.push_back(GuardTrace{std::move(trace), control.on});
		}
		sort_unique_qubits(summary.used);
		sort_unique_guards(summary.guards);

		auto canonical_controls =
				std::vector<Control>{controls.begin(), controls.end()};
		auto topology = std::move(child.topology);
		if (!topology.imported && !topology.barrier &&
		    nodes_[topology.local].kind == NodeKind::control) {
			auto const& nested = nodes_[topology.local];
			canonical_controls.insert(canonical_controls.end(),
			                          nested.controls.begin(), nested.controls.end());
			std::ranges::sort(canonical_controls, {}, [](Control const& control) {
				return std::pair{control.qubit.value, control.on};
			});
			canonical_controls.erase(std::ranges::unique(canonical_controls).begin(),
			                         canonical_controls.end());
			topology = nested.children.front();
		}
		auto children = std::vector<TopologyRef>{};
		children.push_back(std::move(topology));
		auto controlled =
				append(PlannedNode{.kind = NodeKind::control,
		                       .gate = {},
		                       .children = std::move(children),
		                       .controls = std::move(canonical_controls),
		                       .offset = 0},
		           false);
		push_result(PlannedResult{.topology = std::move(controlled),
		                          .summary = std::move(summary)});
		return {};
	}

	auto begin_shift(QubitOffset offset, ExpressionPath path)
			-> std::expected<void, FreezeError> {
		auto const delta = static_cast<std::int64_t>(offset.value);
		auto const accumulated = checked_add(current_offset_, delta);
		if (!accumulated) {
			return std::unexpected(error(
					delta < 0 ? FreezeErrorCode::negative_shift
										: FreezeErrorCode::qubit_overflow,
					std::move(path), {}, {0, saturated_add(current_offset_, delta)}, 2U));
		}
		current_offset_ = *accumulated;
		return {};
	}

	auto end_shift(QubitOffset offset, ExpressionPath path)
			-> std::expected<void, FreezeError> {
		auto const delta = static_cast<std::int64_t>(offset.value);
		auto const parent_offset = checked_add(current_offset_, -delta);
		if (!parent_offset) {
			return std::unexpected(
					error(offset.value > 0 ? FreezeErrorCode::negative_shift
			                           : FreezeErrorCode::qubit_overflow,
			          path, {}, {0, saturated_add(current_offset_, -delta)}, 2U));
		}
		auto child = pop_result();
		current_offset_ = *parent_offset;
		if (child.topology.empty) {
			push_result(empty_result());
			return {};
		}
		auto shifted = shift_summary(std::move(child.summary), delta, path);
		if (!shifted) {
			return std::unexpected(shifted.error());
		}
		if (delta == 0) {
			child.summary = std::move(shifted).value();
			push_result(std::move(child));
			return {};
		}

		auto canonical_offset = delta;
		auto topology = std::move(child.topology);
		if (!topology.imported && !topology.barrier &&
		    nodes_[topology.local].kind == NodeKind::shift) {
			auto const& nested = nodes_[topology.local];
			auto const combined = checked_add(nested.offset, delta);
			if (!combined) {
				return std::unexpected(error(
						delta < 0 ? FreezeErrorCode::negative_shift
											: FreezeErrorCode::qubit_overflow,
						std::move(path), {}, {0, saturated_add(nested.offset, delta)}, 2U));
			}
			canonical_offset = *combined;
			topology = nested.children.front();
			if (canonical_offset == 0) {
				push_result(PlannedResult{
						.topology = std::move(topology),
						.summary = std::move(shifted).value(),
				});
				return {};
			}
		}
		auto children = std::vector<TopologyRef>{};
		children.push_back(std::move(topology));
		auto shifted_topology = append(PlannedNode{.kind = NodeKind::shift,
		                                           .gate = {},
		                                           .children = std::move(children),
		                                           .controls = {},
		                                           .offset = canonical_offset},
		                               false);
		push_result(PlannedResult{.topology = std::move(shifted_topology),
		                          .summary = std::move(shifted).value()});
		return {};
	}

	auto begin_shared(SharedExpressionToken identity, ExpressionPath path)
			-> std::expected<bool, FreezeError> {
		auto const found =
				std::ranges::find(shared_, identity, &SharedMemo::identity);
		if (found == shared_.end()) {
			return true;
		}
		auto result = found->result;
		auto const new_child_path = child_path(std::move(path), 0U);
		rebase_summary(result.summary, found->first_child_path, new_child_path);
		if (auto valid = validate_summary(result.summary, current_offset_);
		    !valid) {
			return std::unexpected(valid.error());
		}
		push_result(std::move(result));
		return false;
	}

	auto end_shared(SharedExpressionToken identity, ExpressionPath path)
			-> std::expected<void, FreezeError> {
		results_.back().topology.barrier = true;
		memo_summary_traces_ += summary_trace_count(results_.back().summary);
		shared_.push_back(SharedMemo{.identity = identity,
		                             .result = results_.back(),
		                             .first_child_path = child_path(path, 0U)});
		observe_retained_summary_traces();
		return {};
	}

	auto imported(std::shared_ptr<FrozenGraph const> graph, ExpressionPath path)
			-> std::expected<void, FreezeError> {
		auto const segment = graph->segment().get();
		auto const root = graph->root();
		auto const memo = std::ranges::find_if(
				imported_roots_, [segment, root](ImportedRootMemo const& candidate) {
					return candidate.segment == segment && candidate.root == root;
				});
		if (memo != imported_roots_.end()) {
			auto summary = memo->summary;
			rebase_summary(summary, memo->first_path, path);
			if (auto valid = validate_summary(summary, current_offset_); !valid) {
				return valid;
			}
			push_result(PlannedResult{
					.topology = TopologyRef{.imported = true,
			                            .barrier = true,
			                            .local = 0,
			                            .graph = memo->graph,
			                            .empty = memo->graph->empty()},
					.summary = std::move(summary),
			});
			return {};
		}

		auto summary = TracedSummary{};
		for (auto const qubit : graph->summary().used_qubits) {
			summary.used.push_back(
					QubitTrace{.coordinate = static_cast<std::int64_t>(qubit.value),
			               .original = qubit.value,
			               .offset = 0,
			               .path = path,
			               .gate = {}});
		}
		for (auto const qubit : graph->summary().target_qubits) {
			summary.targets.push_back(
					QubitTrace{.coordinate = static_cast<std::int64_t>(qubit.value),
			               .original = qubit.value,
			               .offset = 0,
			               .path = path,
			               .gate = {}});
		}
		for (auto const control : graph->summary().root_guards) {
			summary.guards.push_back(GuardTrace{
					.qubit = QubitTrace{.coordinate = static_cast<std::int64_t>(
																	control.qubit.value),
			                        .original = control.qubit.value,
			                        .offset = 0,
			                        .path = path,
			                        .gate = {}},
					.on = control.on});
		}
		if (auto valid = validate_summary(summary, current_offset_); !valid) {
			return valid;
		}
		auto const is_empty = graph->empty();
		memo_summary_traces_ += summary_trace_count(summary);
		imported_roots_.push_back(ImportedRootMemo{.segment = segment,
		                                           .root = root,
		                                           .graph = graph,
		                                           .summary = summary,
		                                           .first_path = path});
		push_result(PlannedResult{
				.topology = TopologyRef{.imported = true,
		                            .barrier = true,
		                            .local = 0,
		                            .graph = std::move(graph),
		                            .empty = is_empty},
				.summary = std::move(summary),
		});
		return {};
	}

	auto finish()
			-> std::expected<std::shared_ptr<FrozenGraph const>, FreezeError> {
		assert(sequence_frames_.empty());
		auto result = pop_result();
		if (auto valid = validate_summary(result.summary, 0); !valid) {
			return std::unexpected(valid.error());
		}
		summary_stats_.retained_summary_traces_before_compaction =
				summary_trace_count(result.summary) + live_result_summary_traces_ +
				live_sequence_summary_traces_ + memo_summary_traces_;
		auto root = std::move(result.topology);
		compact(root);
		if (root.imported && nodes_.empty()) {
			testing::set_freeze_planner_summary_stats(summary_stats_);
			if (root.graph->shape() == shape_) {
				return root.graph;
			}
			return std::make_shared<FrozenGraph const>(
					shape_, root.graph->segment(), root.graph->root(),
					semantic_summary(result.summary), root.empty);
		}
		if (root.empty && nodes_.empty()) {
			root = append(PlannedNode{.kind = NodeKind::empty,
			                          .gate = {},
			                          .children = {},
			                          .controls = {},
			                          .offset = {}},
			              true);
		}
		auto storage_plan = make_storage_plan(nodes_);
		if (!storage_plan) {
			return std::unexpected(storage_plan.error());
		}
		auto emitter = Emitter{nodes_, std::move(storage_plan).value()};
		emitter.reserve();
		emitter.emit();
		testing::set_freeze_planner_summary_stats(summary_stats_);
		assert(root.local <= std::numeric_limits<std::uint32_t>::max());
		return std::make_shared<FrozenGraph const>(
				shape_, std::move(emitter).segment(),
				NodeId{static_cast<std::uint32_t>(root.local)},
				semantic_summary(result.summary), root.empty);
	}

 private:
	void compact(TopologyRef& root) {
		if (root.imported || root.empty) {
			nodes_.clear();
			return;
		}

		auto reachable = std::vector<unsigned char>(nodes_.size(), 0U);
		auto pending = std::vector<std::uint64_t>{root.local};
		while (!pending.empty()) {
			auto const node_id = pending.back();
			pending.pop_back();
			assert(node_id < nodes_.size());
			if (reachable[node_id] != 0U) {
				continue;
			}
			reachable[node_id] = 1U;
			for (auto const& child : nodes_[node_id].children) {
				if (!child.imported && !child.empty) {
					pending.push_back(child.local);
				}
			}
		}

		constexpr auto unmapped = std::numeric_limits<std::uint64_t>::max();
		auto remap = std::vector<std::uint64_t>(nodes_.size(), unmapped);
		auto compacted = std::vector<PlannedNode>{};
		compacted.reserve(static_cast<std::size_t>(
				std::ranges::count(reachable, static_cast<unsigned char>(1U))));
		for (std::size_t old_id = 0; old_id < nodes_.size(); ++old_id) {
			if (reachable[old_id] == 0U) {
				continue;
			}
			remap[old_id] = compacted.size();
			auto node = std::move(nodes_[old_id]);
			for (auto& child : node.children) {
				if (!child.imported && !child.empty) {
					assert(child.local < remap.size());
					assert(remap[child.local] != unmapped);
					child.local = remap[child.local];
				}
			}
			compacted.push_back(std::move(node));
		}
		assert(root.local < remap.size());
		assert(remap[root.local] != unmapped);
		root.local = remap[root.local];
		nodes_ = std::move(compacted);
	}

	auto append(PlannedNode node, bool empty) -> TopologyRef {
		summary_stats_.topology_child_references += node.children.size();
		auto const index = nodes_.size();
		nodes_.push_back(std::move(node));
		return TopologyRef{.imported = false,
		                   .barrier = false,
		                   .local = index,
		                   .graph = {},
		                   .empty = empty};
	}

	auto empty_ref() -> TopologyRef {
		return TopologyRef{.imported = false,
		                   .barrier = false,
		                   .local = 0,
		                   .graph = {},
		                   .empty = true};
	}

	auto empty_result() -> PlannedResult {
		return PlannedResult{.topology = empty_ref(), .summary = {}};
	}

	void observe_retained_summary_traces(std::uint64_t transient_traces = 0U) {
		summary_stats_.result_summary_trace_high_water =
				std::max(summary_stats_.result_summary_trace_high_water,
		             live_result_summary_traces_);
		summary_stats_.memo_summary_traces = memo_summary_traces_;
		if (!sequence_frames_.empty()) {
			summary_stats_.sequence_summary_trace_high_water =
					std::max(summary_stats_.sequence_summary_trace_high_water,
			             live_sequence_summary_traces_ + live_result_summary_traces_ +
			                 transient_traces);
		}
		summary_stats_.retained_summary_trace_high_water =
				std::max(summary_stats_.retained_summary_trace_high_water,
		             live_sequence_summary_traces_ + live_result_summary_traces_ +
		                 memo_summary_traces_ + transient_traces);
	}

	void push_result(PlannedResult result) {
		live_result_summary_traces_ += summary_trace_count(result.summary);
		results_.push_back(std::move(result));
		observe_retained_summary_traces();
	}

	auto pop_result() -> PlannedResult {
		auto result = std::move(results_.back());
		results_.pop_back();
		live_result_summary_traces_ -= summary_trace_count(result.summary);
		return result;
	}

	auto validate_trace(QubitTrace const& trace, std::int64_t outer_offset) const
			-> std::expected<void, FreezeError> {
		auto const resolved = checked_add(trace.coordinate, outer_offset);
		auto const accumulated_offset = saturated_add(trace.offset, outer_offset);
		if (!resolved) {
			return std::unexpected(error(
					outer_offset < 0 ? FreezeErrorCode::negative_shift
													 : FreezeErrorCode::qubit_overflow,
					trace.path, trace.gate,
					{static_cast<std::int64_t>(trace.original), accumulated_offset}, 2U));
		}
		if (*resolved < 0) {
			return std::unexpected(error(
					FreezeErrorCode::negative_shift, trace.path, trace.gate,
					{static_cast<std::int64_t>(trace.original), accumulated_offset}, 2U));
		}
		if (*resolved > std::numeric_limits<std::uint32_t>::max()) {
			return std::unexpected(error(
					FreezeErrorCode::qubit_overflow, trace.path, trace.gate,
					{static_cast<std::int64_t>(trace.original), accumulated_offset}, 2U));
		}
		if (*resolved >= static_cast<std::int64_t>(shape_.qubits)) {
			return std::unexpected(
					error(FreezeErrorCode::qubit_out_of_register, trace.path, trace.gate,
			          {*resolved, static_cast<std::int64_t>(shape_.qubits)}, 2U));
		}
		return {};
	}

	auto validate_summary(TracedSummary const& summary, std::int64_t offset) const
			-> std::expected<void, FreezeError> {
		for (auto const& trace : summary.used) {
			if (auto valid = validate_trace(trace, offset); !valid) {
				return valid;
			}
		}
		return {};
	}

	auto shift_summary(TracedSummary summary,
	                   std::int64_t offset,
	                   ExpressionPath path) const
			-> std::expected<TracedSummary, FreezeError> {
		auto shift_trace =
				[&](QubitTrace& trace) -> std::expected<void, FreezeError> {
			auto const coordinate = checked_add(trace.coordinate, offset);
			auto const accumulated_offset = checked_add(trace.offset, offset);
			if (!coordinate || !accumulated_offset) {
				return std::unexpected(error(offset < 0
				                                 ? FreezeErrorCode::negative_shift
				                                 : FreezeErrorCode::qubit_overflow,
				                             path, {},
				                             {static_cast<std::int64_t>(trace.original),
				                              saturated_add(trace.offset, offset)},
				                             2U));
			}
			trace.coordinate = *coordinate;
			trace.offset = *accumulated_offset;
			return {};
		};
		for (auto& trace : summary.used) {
			if (auto shifted = shift_trace(trace); !shifted) {
				return std::unexpected(shifted.error());
			}
		}
		for (auto& trace : summary.targets) {
			if (auto shifted = shift_trace(trace); !shifted) {
				return std::unexpected(shifted.error());
			}
		}
		for (auto& guard : summary.guards) {
			if (auto shifted = shift_trace(guard.qubit); !shifted) {
				return std::unexpected(shifted.error());
			}
		}
		sort_unique_qubits(summary.used);
		sort_unique_qubits(summary.targets);
		sort_unique_guards(summary.guards);
		return summary;
	}

	void update_live_sequence_summary_traces(std::uint64_t before,
	                                         std::uint64_t after) {
		if (after >= before) {
			live_sequence_summary_traces_ += after - before;
		} else {
			assert(live_sequence_summary_traces_ >= before - after);
			live_sequence_summary_traces_ -= before - after;
		}
	}

	void fold_sequence_summary(SequenceFrame& frame, TracedSummary child) {
		observe_retained_summary_traces(summary_trace_count(child));
		auto const before = summary_trace_count(frame.summary);
		summary_stats_.sequence_summary_trace_copy_work +=
				child.used.size() + child.targets.size();
		for (auto& trace : child.used) {
			if (frame.used_coordinates.insert(trace.coordinate).second) {
				frame.summary.used.push_back(std::move(trace));
			}
		}
		for (auto& trace : child.targets) {
			if (frame.target_coordinates.insert(trace.coordinate).second) {
				frame.summary.targets.push_back(std::move(trace));
			}
		}
		child.used.clear();
		child.targets.clear();
		auto const before_guards = summary_trace_count(frame.summary);
		update_live_sequence_summary_traces(before, before_guards);

		if (frame.logical_child_count == 0U) {
			summary_stats_.sequence_summary_trace_copy_work += child.guards.size();
			frame.summary.guards = std::move(child.guards);
		} else {
			auto intersection = std::vector<GuardTrace>{};
			intersection.reserve(
					std::min(frame.summary.guards.size(), child.guards.size()));
			std::ranges::set_intersection(frame.summary.guards, child.guards,
			                              std::back_inserter(intersection),
			                              guard_less);
			summary_stats_.sequence_summary_trace_copy_work += intersection.size();
			observe_retained_summary_traces(child.guards.size() +
			                                intersection.size());
			frame.summary.guards = std::move(intersection);
		}

		auto const after = summary_trace_count(frame.summary);
		update_live_sequence_summary_traces(before_guards, after);
		observe_retained_summary_traces();
	}

	void append_flattened_sequence_topology(std::vector<TopologyRef>& destination,
	                                        TopologyRef topology) {
		if (!topology.imported && !topology.barrier &&
		    nodes_[topology.local].kind == NodeKind::sequence) {
			auto const& nested = nodes_[topology.local].children;
			destination.insert(destination.end(), nested.begin(), nested.end());
			return;
		}
		destination.push_back(std::move(topology));
	}

	void append_sequence_topology(SequenceFrame& frame, TopologyRef topology) {
		if (frame.logical_child_count == 0U) {
			frame.children.push_back(std::move(topology));
			frame.logical_child_count = 1U;
			return;
		}

		if (frame.logical_child_count == 1U) {
			auto first = std::move(frame.children.front());
			frame.children.clear();
			append_flattened_sequence_topology(frame.children, std::move(first));
		}
		append_flattened_sequence_topology(frame.children, std::move(topology));
		++frame.logical_child_count;
	}

	RegisterShape shape_;
	std::int64_t current_offset_{};
	std::vector<PlannedNode> nodes_;
	std::vector<PlannedResult> results_;
	std::vector<SequenceFrame> sequence_frames_;
	std::vector<SharedMemo> shared_;
	std::vector<ImportedRootMemo> imported_roots_;
	testing::FreezePlannerSummaryStats summary_stats_{};
	std::uint64_t live_sequence_summary_traces_{};
	std::uint64_t live_result_summary_traces_{};
	std::uint64_t memo_summary_traces_{};
};

FreezePlanner::FreezePlanner(RegisterShape shape)
		: impl_(std::make_unique<Impl>(shape)) {}

FreezePlanner::~FreezePlanner() = default;
FreezePlanner::FreezePlanner(FreezePlanner&&) noexcept = default;
auto FreezePlanner::operator=(FreezePlanner&&) noexcept
		-> FreezePlanner& = default;

auto FreezePlanner::gate(ErasedGate gate, ExpressionPath path)
		-> std::expected<void, FreezeError> {
	return impl_->gate(std::move(gate), std::move(path));
}

void FreezePlanner::begin_sequence(std::size_t child_count) {
	impl_->begin_sequence(child_count);
}

void FreezePlanner::end_sequence_child() {
	impl_->end_sequence_child();
}

auto FreezePlanner::end_sequence(ExpressionPath path)
		-> std::expected<void, FreezeError> {
	return impl_->end_sequence(std::move(path));
}

auto FreezePlanner::adjoint(ExpressionPath path)
		-> std::expected<void, FreezeError> {
	return impl_->adjoint(std::move(path));
}

auto FreezePlanner::begin_control(std::span<Control const> controls,
                                  ExpressionPath path)
		-> std::expected<void, FreezeError> {
	return impl_->begin_control(controls, std::move(path));
}

auto FreezePlanner::end_control(std::span<Control const> controls,
                                ExpressionPath path)
		-> std::expected<void, FreezeError> {
	return impl_->end_control(controls, std::move(path));
}

auto FreezePlanner::begin_shift(QubitOffset offset, ExpressionPath path)
		-> std::expected<void, FreezeError> {
	return impl_->begin_shift(offset, std::move(path));
}

auto FreezePlanner::end_shift(QubitOffset offset, ExpressionPath path)
		-> std::expected<void, FreezeError> {
	return impl_->end_shift(offset, std::move(path));
}

auto FreezePlanner::begin_shared(SharedExpressionToken identity,
                                 ExpressionPath path)
		-> std::expected<bool, FreezeError> {
	return impl_->begin_shared(identity, std::move(path));
}

auto FreezePlanner::end_shared(SharedExpressionToken identity,
                               ExpressionPath path)
		-> std::expected<void, FreezeError> {
	return impl_->end_shared(identity, std::move(path));
}

auto FreezePlanner::imported(std::shared_ptr<FrozenGraph const> graph,
                             ExpressionPath path)
		-> std::expected<void, FreezeError> {
	return impl_->imported(std::move(graph), std::move(path));
}

auto FreezePlanner::finish()
		-> std::expected<std::shared_ptr<FrozenGraph const>, FreezeError> {
	return impl_->finish();
}

namespace testing {
namespace {

thread_local CheckedCountLimits active_limits{};
thread_local FreezePlannerSummaryStats active_summary_stats{};

}  // namespace

void set_checked_count_limits(CheckedCountLimits limits) noexcept {
	active_limits = std::move(limits);
}

void reset_checked_count_limits() noexcept {
	active_limits = CheckedCountLimits{};
}

auto checked_count_limits() noexcept -> CheckedCountLimits const& {
	return active_limits;
}

void set_freeze_planner_summary_stats(
		FreezePlannerSummaryStats stats) noexcept {
	active_summary_stats = stats;
}

auto freeze_planner_summary_stats() noexcept
		-> FreezePlannerSummaryStats const& {
	return active_summary_stats;
}

}  // namespace testing

auto graph_shape(std::shared_ptr<FrozenGraph const> const& graph) noexcept
		-> RegisterShape {
	return graph->shape();
}

auto graph_empty(std::shared_ptr<FrozenGraph const> const& graph) noexcept
		-> bool {
	return graph->empty();
}

}  // namespace qsvt_tools::circuit::detail

#include <circuit/freeze.hpp>

#include "arena.hpp"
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
#include <span>
#include <string_view>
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

struct PlannedRef {
	bool imported{};
	bool barrier{};
	std::uint64_t local{};
	std::shared_ptr<FrozenGraph const> graph;
	TracedSummary summary;
	bool empty{};
};

struct PlannedNode {
	NodeKind kind{NodeKind::empty};
	ErasedGate gate;
	std::vector<PlannedRef> children;
	std::vector<Control> controls;
	std::int64_t offset{};
};

struct SequenceFrame {
	std::size_t start{};
	std::size_t child_count{};
};

struct SharedMemo {
	std::uintptr_t identity{};
	PlannedRef reference;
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

void sort_unique_qubits(std::vector<QubitTrace>& values) {
	std::ranges::stable_sort(values, qubit_less);
	values.erase(std::ranges::unique(values, {}, &QubitTrace::coordinate).begin(),
	             values.end());
}

void sort_unique_guards(std::vector<GuardTrace>& guards) {
	std::ranges::stable_sort(guards,
	                         [](GuardTrace const& left, GuardTrace const& right) {
														 return std::pair{left.qubit.coordinate, left.on} <
		                                std::pair{right.qubit.coordinate, right.on};
													 });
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

auto payload_identity(PayloadValue const& payload) noexcept
		-> std::pair<std::size_t, void const*> {
	return {
			payload.index(),
			std::visit([](auto const& handle) -> void const* { return handle.get(); },
	               payload)};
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

struct StoragePlan final {
	std::uint64_t node_count{};
	std::array<std::uint64_t, 6> pool_counts{};
	std::vector<std::shared_ptr<FrozenGraph const>> imports;
	std::vector<PayloadValue> payloads;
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
	                        .payloads = {}};
	auto add_import = [&plan](PlannedRef const& reference) {
		if (!reference.imported) {
			return;
		}
		auto const identity = reference.graph->segment().get();
		if (std::ranges::none_of(plan.imports, [identity](auto const& graph) {
					return graph->segment().get() == identity;
				})) {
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
					auto const identity = payload_identity(payload);
					if (std::ranges::none_of(plan.payloads,
					                         [&identity](auto const& value) {
																		 return payload_identity(value) == identity;
																	 })) {
						plan.payloads.push_back(payload);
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
	plan.pool_counts[5] = plan.payloads.size();

	auto const& limits = testing::checked_count_limits();
	auto const node_limit = std::min(limits.nodes, testing::maximum_node_count);
	if (plan.node_count > node_limit) {
		return std::unexpected(error(FreezeErrorCode::node_id_overflow, {}, {},
		                             {context_value(plan.node_count)}, 1U));
	}
	auto const import_count = static_cast<std::uint64_t>(plan.imports.size());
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
	[[nodiscard]] auto reference(PlannedRef const& reference) const -> NodeRef {
		if (!reference.imported) {
			assert(reference.local <= std::numeric_limits<std::uint32_t>::max());
			return NodeRef{SegmentSlot{0U},
			               NodeId{static_cast<std::uint32_t>(reference.local)}};
		}
		auto const identity = reference.graph->segment().get();
		auto const found =
				std::ranges::find_if(plan_.imports, [identity](auto const& graph) {
					return graph->segment().get() == identity;
				});
		assert(found != plan_.imports.end());
		auto const distance = std::ranges::distance(plan_.imports.begin(), found);
		assert(distance >= 0);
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
			auto const identity = payload_identity(payload);
			auto const found = std::ranges::find_if(
					segment_->payloads, [&identity](auto const& candidate) {
						return payload_identity(candidate) == identity;
					});
			assert(found != segment_->payloads.end());
			auto const index = static_cast<std::uint32_t>(
					std::ranges::distance(segment_->payloads.begin(), found));
			segment_->payload_indices.push_back(index);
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
	explicit Impl(RegisterShape shape) : shape_(shape) {}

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
		results_.push_back(append(PlannedNode{.kind = NodeKind::gate,
		                                      .gate = std::move(gate),
		                                      .children = {},
		                                      .controls = {},
		                                      .offset = {}},
		                          std::move(summary), false));
		return {};
	}

	void begin_sequence(std::size_t child_count) {
		sequence_frames_.push_back(
				SequenceFrame{.start = results_.size(), .child_count = child_count});
	}

	auto end_sequence(ExpressionPath) -> std::expected<void, FreezeError> {
		auto const frame = sequence_frames_.back();
		sequence_frames_.pop_back();
		auto children = std::vector<PlannedRef>{};
		children.reserve(frame.child_count);
		for (auto iterator =
		         results_.begin() + static_cast<std::ptrdiff_t>(frame.start);
		     iterator != results_.end(); ++iterator) {
			if (!iterator->empty) {
				children.push_back(std::move(*iterator));
			}
		}
		results_.erase(results_.begin() + static_cast<std::ptrdiff_t>(frame.start),
		               results_.end());

		auto flattened = std::vector<PlannedRef>{};
		flattened.reserve(children.size());
		for (auto& child : children) {
			if (!child.imported && !child.barrier &&
			    nodes_[child.local].kind == NodeKind::sequence) {
				auto const& nested = nodes_[child.local].children;
				flattened.insert(flattened.end(), nested.begin(), nested.end());
			} else {
				flattened.push_back(std::move(child));
			}
		}
		children = std::move(flattened);
		if (children.empty()) {
			results_.push_back(empty_ref());
			return {};
		}
		if (children.size() == 1U) {
			results_.push_back(std::move(children.front()));
			return {};
		}
		auto summary = sequence_summary(children);
		results_.push_back(append(PlannedNode{.kind = NodeKind::sequence,
		                                      .gate = {},
		                                      .children = std::move(children),
		                                      .controls = {},
		                                      .offset = {}},
		                          std::move(summary), false));
		return {};
	}

	auto adjoint(ExpressionPath) -> std::expected<void, FreezeError> {
		auto child = pop_result();
		if (child.empty) {
			results_.push_back(empty_ref());
			return {};
		}
		if (!child.imported && !child.barrier &&
		    nodes_[child.local].kind == NodeKind::adjoint) {
			results_.push_back(nodes_[child.local].children.front());
			return {};
		}
		auto summary = child.summary;
		auto children = std::vector<PlannedRef>{};
		children.push_back(std::move(child));
		results_.push_back(append(PlannedNode{.kind = NodeKind::adjoint,
		                                      .gate = {},
		                                      .children = std::move(children),
		                                      .controls = {},
		                                      .offset = 0},
		                          std::move(summary), false));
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
		if (child.empty) {
			results_.push_back(empty_ref());
			return {};
		}
		if (controls.empty()) {
			results_.push_back(std::move(child));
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
		auto summary = child.summary;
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
		if (!child.imported && !child.barrier &&
		    nodes_[child.local].kind == NodeKind::control) {
			auto const& nested = nodes_[child.local];
			canonical_controls.insert(canonical_controls.end(),
			                          nested.controls.begin(), nested.controls.end());
			std::ranges::sort(canonical_controls, {}, [](Control const& control) {
				return std::pair{control.qubit.value, control.on};
			});
			canonical_controls.erase(std::ranges::unique(canonical_controls).begin(),
			                         canonical_controls.end());
			child = nested.children.front();
		}
		auto children = std::vector<PlannedRef>{};
		children.push_back(std::move(child));
		results_.push_back(
				append(PlannedNode{.kind = NodeKind::control,
		                       .gate = {},
		                       .children = std::move(children),
		                       .controls = std::move(canonical_controls),
		                       .offset = 0},
		           std::move(summary), false));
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
		if (child.empty) {
			results_.push_back(empty_ref());
			return {};
		}
		auto shifted = shift_summary(child.summary, delta, path);
		if (!shifted) {
			return std::unexpected(shifted.error());
		}
		if (delta == 0) {
			child.summary = std::move(shifted).value();
			results_.push_back(std::move(child));
			return {};
		}

		auto canonical_offset = delta;
		if (!child.imported && !child.barrier &&
		    nodes_[child.local].kind == NodeKind::shift) {
			auto const& nested = nodes_[child.local];
			auto const combined = checked_add(nested.offset, delta);
			if (!combined) {
				return std::unexpected(error(
						delta < 0 ? FreezeErrorCode::negative_shift
											: FreezeErrorCode::qubit_overflow,
						std::move(path), {}, {0, saturated_add(nested.offset, delta)}, 2U));
			}
			canonical_offset = *combined;
			child = nested.children.front();
			child.summary = shifted.value();
			if (canonical_offset == 0) {
				results_.push_back(std::move(child));
				return {};
			}
		}
		auto children = std::vector<PlannedRef>{};
		children.push_back(std::move(child));
		results_.push_back(append(PlannedNode{.kind = NodeKind::shift,
		                                      .gate = {},
		                                      .children = std::move(children),
		                                      .controls = {},
		                                      .offset = canonical_offset},
		                          std::move(shifted).value(), false));
		return {};
	}

	auto begin_shared(std::uintptr_t identity, ExpressionPath path)
			-> std::expected<bool, FreezeError> {
		auto const found =
				std::ranges::find(shared_, identity, &SharedMemo::identity);
		if (found == shared_.end()) {
			return true;
		}
		auto reference = found->reference;
		auto const new_child_path = child_path(std::move(path), 0U);
		rebase_summary(reference.summary, found->first_child_path, new_child_path);
		if (auto valid = validate_summary(reference.summary, current_offset_);
		    !valid) {
			return std::unexpected(valid.error());
		}
		results_.push_back(std::move(reference));
		return false;
	}

	auto end_shared(std::uintptr_t identity, ExpressionPath path)
			-> std::expected<void, FreezeError> {
		results_.back().barrier = true;
		shared_.push_back(SharedMemo{.identity = identity,
		                             .reference = results_.back(),
		                             .first_child_path = child_path(path, 0U)});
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
			results_.push_back(PlannedRef{.imported = true,
			                              .barrier = true,
			                              .local = 0,
			                              .graph = memo->graph,
			                              .summary = std::move(summary),
			                              .empty = memo->graph->empty()});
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
		imported_roots_.push_back(ImportedRootMemo{.segment = segment,
		                                           .root = root,
		                                           .graph = graph,
		                                           .summary = summary,
		                                           .first_path = path});
		results_.push_back(PlannedRef{.imported = true,
		                              .barrier = true,
		                              .local = 0,
		                              .graph = std::move(graph),
		                              .summary = std::move(summary),
		                              .empty = is_empty});
		return {};
	}

	auto finish()
			-> std::expected<std::shared_ptr<FrozenGraph const>, FreezeError> {
		auto root = std::move(results_.back());
		if (auto valid = validate_summary(root.summary, 0); !valid) {
			return std::unexpected(valid.error());
		}
		compact(root);
		if (root.imported && nodes_.empty()) {
			if (root.graph->shape() == shape_) {
				return root.graph;
			}
			return std::make_shared<FrozenGraph const>(
					shape_, root.graph->segment(), root.graph->root(),
					semantic_summary(root.summary), root.empty);
		}
		if (root.empty && nodes_.empty()) {
			root = append(PlannedNode{.kind = NodeKind::empty,
			                          .gate = {},
			                          .children = {},
			                          .controls = {},
			                          .offset = {}},
			              {}, true);
		}
		auto storage_plan = make_storage_plan(nodes_);
		if (!storage_plan) {
			return std::unexpected(storage_plan.error());
		}
		auto emitter = Emitter{nodes_, std::move(storage_plan).value()};
		emitter.reserve();
		emitter.emit();
		assert(root.local <= std::numeric_limits<std::uint32_t>::max());
		return std::make_shared<FrozenGraph const>(
				shape_, std::move(emitter).segment(),
				NodeId{static_cast<std::uint32_t>(root.local)},
				semantic_summary(root.summary), root.empty);
	}

 private:
	void compact(PlannedRef& root) {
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
			remap[old_id] = static_cast<std::uint64_t>(compacted.size());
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

	auto append(PlannedNode node, TracedSummary summary, bool empty)
			-> PlannedRef {
		auto const index = static_cast<std::uint64_t>(nodes_.size());
		nodes_.push_back(std::move(node));
		return PlannedRef{.imported = false,
		                  .barrier = false,
		                  .local = index,
		                  .graph = {},
		                  .summary = std::move(summary),
		                  .empty = empty};
	}

	auto empty_ref() -> PlannedRef {
		return PlannedRef{.imported = false,
		                  .barrier = false,
		                  .local = 0,
		                  .graph = {},
		                  .summary = {},
		                  .empty = true};
	}

	auto pop_result() -> PlannedRef {
		auto result = std::move(results_.back());
		results_.pop_back();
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

	auto sequence_summary(std::vector<PlannedRef> const& children)
			-> TracedSummary {
		auto summary = TracedSummary{};
		bool first_nonempty = true;
		for (auto const& child : children) {
			summary.used.insert(summary.used.end(), child.summary.used.begin(),
			                    child.summary.used.end());
			summary.targets.insert(summary.targets.end(),
			                       child.summary.targets.begin(),
			                       child.summary.targets.end());
			if (first_nonempty) {
				summary.guards = child.summary.guards;
				first_nonempty = false;
			} else {
				auto intersection = std::vector<GuardTrace>{};
				for (auto const& candidate : summary.guards) {
					if (std::ranges::any_of(child.summary.guards,
					                        [&candidate](GuardTrace const& guard) {
																		return guard.qubit.coordinate ==
						                                   candidate.qubit.coordinate &&
						                               guard.on == candidate.on;
																	})) {
						intersection.push_back(candidate);
					}
				}
				summary.guards = std::move(intersection);
			}
		}
		sort_unique_qubits(summary.used);
		sort_unique_qubits(summary.targets);
		sort_unique_guards(summary.guards);
		return summary;
	}

	RegisterShape shape_;
	std::int64_t current_offset_{};
	std::vector<PlannedNode> nodes_;
	std::vector<PlannedRef> results_;
	std::vector<SequenceFrame> sequence_frames_;
	std::vector<SharedMemo> shared_;
	std::vector<ImportedRootMemo> imported_roots_;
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

auto FreezePlanner::begin_shared(std::uintptr_t identity, ExpressionPath path)
		-> std::expected<bool, FreezeError> {
	return impl_->begin_shared(identity, std::move(path));
}

auto FreezePlanner::end_shared(std::uintptr_t identity, ExpressionPath path)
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

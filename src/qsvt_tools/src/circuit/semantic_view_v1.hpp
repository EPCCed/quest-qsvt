#pragma once

#include "arena.hpp"
#include "frozen_graph.hpp"

#include <circuit/circuit.hpp>
#include <gates/registry.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace qsvt_tools::circuit::detail {

struct SemanticCircuitViewAccessV1 final {
	[[nodiscard]] static auto graph(SemanticCircuitViewV1 const& view) noexcept
			-> FrozenGraph const& {
		return *static_cast<FrozenGraph const*>(view.owner_.get());
	}
};

enum class SemanticFailureCode : std::uint8_t {
	null_segment,
	invalid_root,
	invalid_node,
	invalid_import_slot,
	invalid_slice,
	invalid_gate_ordinal,
	invalid_payload_index,
	invalid_child_index,
	invalid_node_kind,
};

enum class SemanticField : std::uint8_t {
	none,
	targets,
	scalars,
	payload_indices,
	edges,
	controls,
};

struct SemanticFailure {
	SemanticFailureCode code{};
	SemanticField field{};
	std::uint64_t value{};
};

struct SemanticCursorV1 {
	ArenaSegment const* segment{};
	NodeId node{};
	auto operator==(SemanticCursorV1 const&) const -> bool = default;
};

struct SemanticNodeV1 {
	NodeKind kind{NodeKind::empty};
	std::uint16_t gate_ordinal{};
	std::span<Qubit const> targets{};
	std::span<double const> scalars{};
	std::span<std::uint32_t const> payload_indices{};
	std::span<NodeRef const> edges{};
	std::span<Control const> controls{};
	NodeRef child{};
	std::int64_t offset{};

	[[nodiscard]] auto child_count() const noexcept -> std::size_t {
		switch (kind) {
			case NodeKind::sequence:
				return edges.size();
			case NodeKind::adjoint:
			case NodeKind::control:
			case NodeKind::shift:
				return 1U;
			case NodeKind::empty:
			case NodeKind::gate:
				return 0U;
		}
		return 0U;
	}
};

template <class... Gate>
consteval auto make_runtime_gate_names(boost::mp11::mp_list<Gate...>) {
	return std::array<std::string_view, sizeof...(Gate)>{
			gates::gate_traits<Gate>::name...};
}

inline constexpr auto runtime_gate_names =
		make_runtime_gate_names(gates::gate_registry{});

[[nodiscard]] inline auto runtime_gate_name(std::uint16_t ordinal) noexcept
		-> std::string_view {
	return runtime_gate_names[ordinal];
}

[[nodiscard]] inline auto payload_category_name(
		PayloadValue const& payload) noexcept -> std::string_view {
	static constexpr auto names = std::array<std::string_view, 6>{
			"unitary", "isometry",        "diagonal",
			"pauli",   "dense_projector", "projector"};
	return names[payload.index()];
}

struct TypedPayloadIdentityV1 {
	std::size_t category{};
	void const* address{};
	auto operator==(TypedPayloadIdentityV1 const&) const -> bool = default;
};

[[nodiscard]] inline auto typed_payload_identity(
		PayloadValue const& payload) noexcept -> TypedPayloadIdentityV1 {
	return TypedPayloadIdentityV1{
			.category = payload.index(),
			.address = std::visit(
					[](auto const& handle) -> void const* { return handle.get(); },
					payload),
	};
}

class SemanticViewV1 final {
 public:
	explicit SemanticViewV1(FrozenGraph const& graph) noexcept : graph_(graph) {}

	[[nodiscard]] auto root() const
			-> std::expected<SemanticCursorV1, SemanticFailure> {
		auto const* segment = graph_.segment().get();
		if (segment == nullptr) {
			return std::unexpected(
					SemanticFailure{.code = SemanticFailureCode::null_segment});
		}
		if (graph_.root().value >= segment->nodes.size()) {
			return std::unexpected(
					SemanticFailure{.code = SemanticFailureCode::invalid_root,
			                    .value = graph_.root().value});
		}
		return SemanticCursorV1{segment, graph_.root()};
	}

	[[nodiscard]] auto node(SemanticCursorV1 cursor) const
			-> std::expected<SemanticNodeV1, SemanticFailure> {
		if (cursor.segment == nullptr) {
			return std::unexpected(
					SemanticFailure{.code = SemanticFailureCode::null_segment});
		}
		if (cursor.node.value >= cursor.segment->nodes.size()) {
			return std::unexpected(
					SemanticFailure{.code = SemanticFailureCode::invalid_node,
			                    .value = cursor.node.value});
		}
		auto const& record = cursor.segment->nodes[cursor.node.value];
		if (!valid_kind(record.kind)) {
			return std::unexpected(SemanticFailure{
					.code = SemanticFailureCode::invalid_node_kind,
					.value = static_cast<std::underlying_type_t<NodeKind>>(record.kind)});
		}
		auto targets =
				slice(cursor.segment->qubits, record.targets, SemanticField::targets);
		if (!targets) {
			return std::unexpected(targets.error());
		}
		auto scalars =
				slice(cursor.segment->scalars, record.scalars, SemanticField::scalars);
		if (!scalars) {
			return std::unexpected(scalars.error());
		}
		auto payload_indices =
				slice(cursor.segment->payload_indices, record.payload_indices,
		          SemanticField::payload_indices);
		if (!payload_indices) {
			return std::unexpected(payload_indices.error());
		}
		auto edges =
				slice(cursor.segment->edges, record.edges, SemanticField::edges);
		if (!edges) {
			return std::unexpected(edges.error());
		}
		auto controls = slice(cursor.segment->controls, record.controls,
		                      SemanticField::controls);
		if (!controls) {
			return std::unexpected(controls.error());
		}
		if (record.kind == NodeKind::gate &&
		    record.gate_ordinal >= runtime_gate_names.size()) {
			return std::unexpected(
					SemanticFailure{.code = SemanticFailureCode::invalid_gate_ordinal,
			                    .value = record.gate_ordinal});
		}
		for (auto const payload_index : *payload_indices) {
			if (payload_index >= cursor.segment->payloads.size()) {
				return std::unexpected(
						SemanticFailure{.code = SemanticFailureCode::invalid_payload_index,
				                    .field = SemanticField::payload_indices,
				                    .value = payload_index});
			}
		}
		return SemanticNodeV1{
				.kind = record.kind,
				.gate_ordinal = record.gate_ordinal,
				.targets = *targets,
				.scalars = *scalars,
				.payload_indices = *payload_indices,
				.edges = *edges,
				.controls = *controls,
				.child = record.child,
				.offset = record.offset,
		};
	}

	[[nodiscard]] auto child(SemanticCursorV1 cursor, std::size_t index) const
			-> std::expected<SemanticCursorV1, SemanticFailure> {
		auto semantic_node = node(cursor);
		if (!semantic_node) {
			return std::unexpected(semantic_node.error());
		}
		auto reference = NodeRef{};
		if (semantic_node->kind == NodeKind::sequence) {
			if (index >= semantic_node->edges.size()) {
				return std::unexpected(SemanticFailure{
						.code = SemanticFailureCode::invalid_child_index, .value = index});
			}
			reference = semantic_node->edges[index];
		} else if (semantic_node->kind == NodeKind::adjoint ||
		           semantic_node->kind == NodeKind::control ||
		           semantic_node->kind == NodeKind::shift) {
			if (index != 0U) {
				return std::unexpected(SemanticFailure{
						.code = SemanticFailureCode::invalid_child_index, .value = index});
			}
			reference = semantic_node->child;
		} else {
			return std::unexpected(SemanticFailure{
					.code = SemanticFailureCode::invalid_child_index, .value = index});
		}
		return resolve(cursor.segment, reference);
	}

	[[nodiscard]] auto payload(SemanticCursorV1 cursor, std::size_t index) const
			-> std::expected<std::reference_wrapper<PayloadValue const>,
	                     SemanticFailure> {
		auto semantic_node = node(cursor);
		if (!semantic_node) {
			return std::unexpected(semantic_node.error());
		}
		if (index >= semantic_node->payload_indices.size()) {
			return std::unexpected(
					SemanticFailure{.code = SemanticFailureCode::invalid_payload_index,
			                    .field = SemanticField::payload_indices,
			                    .value = index});
		}
		auto const payload_index = semantic_node->payload_indices[index];
		return std::cref(cursor.segment->payloads[payload_index]);
	}

 private:
	template <class T>
	[[nodiscard]] static auto slice(std::vector<T> const& values,
	                                Slice32 descriptor,
	                                SemanticField field)
			-> std::expected<std::span<T const>, SemanticFailure> {
		auto const offset = static_cast<std::size_t>(descriptor.offset);
		auto const count = static_cast<std::size_t>(descriptor.count);
		if (offset > values.size() || count > values.size() - offset) {
			return std::unexpected(
					SemanticFailure{.code = SemanticFailureCode::invalid_slice,
			                    .field = field,
			                    .value = descriptor.offset});
		}
		return std::span<T const>{values}.subspan(offset, count);
	}

	[[nodiscard]] static auto valid_kind(NodeKind kind) noexcept -> bool {
		switch (kind) {
			case NodeKind::empty:
			case NodeKind::gate:
			case NodeKind::sequence:
			case NodeKind::adjoint:
			case NodeKind::control:
			case NodeKind::shift:
				return true;
		}
		return false;
	}

	[[nodiscard]] static auto resolve(ArenaSegment const* source,
	                                  NodeRef reference)
			-> std::expected<SemanticCursorV1, SemanticFailure> {
		auto const* target = source;
		if (reference.segment.value != 0U) {
			auto const import_index =
					static_cast<std::size_t>(reference.segment.value - 1U);
			if (import_index >= source->imports.size()) {
				return std::unexpected(
						SemanticFailure{.code = SemanticFailureCode::invalid_import_slot,
				                    .value = reference.segment.value});
			}
			target = source->imports[import_index].get();
			if (target == nullptr) {
				return std::unexpected(
						SemanticFailure{.code = SemanticFailureCode::null_segment,
				                    .value = reference.segment.value});
			}
		}
		if (reference.node.value >= target->nodes.size()) {
			return std::unexpected(
					SemanticFailure{.code = SemanticFailureCode::invalid_node,
			                    .value = reference.node.value});
		}
		return SemanticCursorV1{target, reference.node};
	}

	FrozenGraph const& graph_;
};

struct LogicalGateCountV1 {
	std::size_t value{};
	bool overflow{};
	bool complete{true};
};

[[nodiscard]] auto logical_gate_count_checked_v1(FrozenGraph const& graph)
		-> LogicalGateCountV1;

}  // namespace qsvt_tools::circuit::detail

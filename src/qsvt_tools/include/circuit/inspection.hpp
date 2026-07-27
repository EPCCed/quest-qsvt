#pragma once

#include <circuit/ir_family.hpp>
#include <circuit/circuit.hpp>
#include <circuit/values.hpp>

#include <compare>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace qsvt_tools::circuit {

struct NodeKey {
	std::uint64_t value{};
	auto operator<=>(NodeKey const&) const = default;
};

struct PayloadKey {
	std::uint64_t value{};
	auto operator<=>(PayloadKey const&) const = default;
};

enum class NodeCategory : std::uint8_t {
	empty,
	gate,
	sequence,
	adjoint,
	control,
	shift,
};

struct NodeView {
	NodeKey id{};
	NodeCategory category{NodeCategory::empty};
	std::size_t child_count{};
	std::string_view gate_name{};
	std::span<Qubit const> targets{};
	std::span<Control const> controls{};
	std::span<double const> scalars{};
	std::span<PayloadKey const> payload_keys{};
	std::int64_t shift_offset{};
};

namespace detail {

struct InspectionCallback {
	void* context{};
	void (*invoke)(void*, NodeView const&){};
};

void walk_semantic_v1(void const* graph, InspectionCallback callback);
[[nodiscard]] auto required_qubits_semantic_v1(void const* graph) noexcept
		-> std::uint32_t;
[[nodiscard]] auto logical_gate_count_semantic_v1(void const* graph)
		-> std::size_t;
[[nodiscard]] auto format_semantic_v1(void const* graph) -> std::string;

}  // namespace detail

template <CircuitCapabilities Caps, NodeVisitor Visitor>
auto walk(Circuit<Caps> const& circuit, Visitor&& visitor) -> void {
	auto graph = circuit.graph_;
	auto adapter = [&visitor](NodeView const& node) {
		static_cast<void>(std::invoke(visitor, node));
	};
	auto callback = detail::InspectionCallback{
			.context = std::addressof(adapter),
			.invoke =
					[](void* context, NodeView const& node) {
						std::invoke(*static_cast<decltype(adapter)*>(context), node);
					},
	};
	detail::walk_semantic_v1(graph.get(), callback);
}

template <CircuitCapabilities Caps>
auto required_qubits(Circuit<Caps> const& circuit) noexcept -> std::uint32_t {
	return detail::required_qubits_semantic_v1(circuit.graph_.get());
}

template <CircuitCapabilities Caps>
auto logical_gate_count(Circuit<Caps> const& circuit) -> std::size_t {
	return detail::logical_gate_count_semantic_v1(circuit.graph_.get());
}

template <CircuitCapabilities Caps>
auto format_as(Circuit<Caps> const& circuit) -> std::string {
	return detail::format_semantic_v1(circuit.graph_.get());
}

}  // namespace qsvt_tools::circuit

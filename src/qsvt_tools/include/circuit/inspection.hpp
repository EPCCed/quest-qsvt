#pragma once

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

/**
 * Physical node identity assigned for one structural walk.
 *
 * Repeated edges to the same retained node reuse a key within that walk. Keys
 * are traversal-local and must not be compared across separate walk calls.
 */
struct NodeKey {
	std::uint64_t value{};
	auto operator<=>(NodeKey const&) const = default;
};

/**
 * Descriptor-alias identity assigned for one traversal or recording.
 *
 * A key identifies the encountered immutable payload descriptor, including
 * its admission evidence; it is not an exact-content digest or a persistent
 * identifier. Keys from independent walks or recordings are unrelated.
 */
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

/**
 * Borrowed description supplied to a structural-walk callback.
 *
 * `gate_name` and every span are valid only for the current callback
 * invocation. Copy any values needed afterward. `id` and `payload_keys` use
 * the identity domain of the current walk. A walk visits stored nodes in
 * structural preorder without lowering wrappers: imports are transparent,
 * repeated edges produce repeated callbacks, and repeated physical nodes keep
 * their traversal-local `NodeKey`. The source graph owner remains pinned for
 * the complete walk even if a callback reassigns the original `Circuit`
 * handle.
 */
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

void walk_semantic(void const* graph, InspectionCallback callback);
[[nodiscard]] auto required_qubits_semantic(void const* graph) noexcept
		-> std::uint32_t;
[[nodiscard]] auto logical_gate_count_semantic(void const* graph)
		-> std::size_t;
[[nodiscard]] auto format_semantic(void const* graph) -> std::string;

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
	detail::walk_semantic(graph.get(), callback);
}

template <CircuitCapabilities Caps>
auto required_qubits(Circuit<Caps> const& circuit) noexcept -> std::uint32_t {
	return detail::required_qubits_semantic(circuit.graph_.get());
}

template <CircuitCapabilities Caps>
auto logical_gate_count(Circuit<Caps> const& circuit) -> std::size_t {
	return detail::logical_gate_count_semantic(circuit.graph_.get());
}

template <CircuitCapabilities Caps>
auto format_as(Circuit<Caps> const& circuit) -> std::string {
	return detail::format_semantic(circuit.graph_.get());
}

}  // namespace qsvt_tools::circuit

#pragma once

#include <circuit/capabilities.hpp>
#include <circuit/errors.hpp>
#include <circuit/ir_family.hpp>
#include <circuit/values.hpp>

#include <boost/mp11/algorithm.hpp>
#include <boost/mp11/set.hpp>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <type_traits>
#include <utility>

namespace qsvt_tools::circuit {

namespace detail {

class FrozenGraph;
struct CircuitAccess;
struct SemanticCircuitViewAccessV1;
struct frozen_expression_category {};

template <class Caps, class = void>
struct valid_circuit_capabilities : std::false_type {};

template <class Caps>
struct valid_circuit_capabilities<
		Caps,
		std::void_t<boost::mp11::mp_unique<Caps>,
                boost::mp11::mp_set_difference<Caps, unitary_capabilities>>>
		: std::bool_constant<std::is_same_v<Caps, boost::mp11::mp_unique<Caps>> &&
                         boost::mp11::mp_empty<boost::mp11::mp_set_difference<
														 Caps,
														 unitary_capabilities>>::value> {};

[[nodiscard]] auto graph_shape(
		std::shared_ptr<FrozenGraph const> const& graph) noexcept -> RegisterShape;
[[nodiscard]] auto graph_empty(
		std::shared_ptr<FrozenGraph const> const& graph) noexcept -> bool;

}  // namespace detail

template <class Caps>
concept CircuitCapabilities = detail::valid_circuit_capabilities<Caps>::value;

template <CircuitCapabilities Caps = unitary_capabilities>
class Circuit;

/** Opaque owning view used to cross backend implementation boundaries. */
class SemanticCircuitViewV1 final {
 public:
	SemanticCircuitViewV1(SemanticCircuitViewV1 const&) noexcept = default;
	SemanticCircuitViewV1(SemanticCircuitViewV1&& other) noexcept
			: owner_{other.owner_} {}
	auto operator=(SemanticCircuitViewV1 const&) noexcept
			-> SemanticCircuitViewV1& = default;
	auto operator=(SemanticCircuitViewV1&& other) noexcept
			-> SemanticCircuitViewV1& {
		owner_ = other.owner_;
		return *this;
	}

 private:
	explicit SemanticCircuitViewV1(std::shared_ptr<void const> owner) noexcept
			: owner_{std::move(owner)} {}

	std::shared_ptr<void const> owner_;

	friend struct detail::SemanticCircuitViewAccessV1;
	template <CircuitCapabilities Caps>
	friend auto semantic_view_v1(Circuit<Caps> const&) noexcept
			-> SemanticCircuitViewV1;
};

template <CircuitCapabilities Caps>
[[nodiscard]] auto semantic_view_v1(Circuit<Caps> const&) noexcept
		-> SemanticCircuitViewV1;

class Recording;
struct RecordingError;
struct NodeView;
struct CircuitStorageStats;

template <class Visitor>
concept NodeVisitor = std::invocable<Visitor&, NodeView const&>;

template <CircuitCapabilities Caps, NodeVisitor Visitor>
auto walk(Circuit<Caps> const&, Visitor&&) -> void;

template <CircuitCapabilities Caps>
[[nodiscard]] auto required_qubits(Circuit<Caps> const&) noexcept
		-> std::uint32_t;

template <CircuitCapabilities Caps>
[[nodiscard]] auto logical_gate_count(Circuit<Caps> const&) -> std::size_t;

template <CircuitCapabilities Caps>
[[nodiscard]] auto format_as(Circuit<Caps> const&) -> std::string;

template <CircuitCapabilities Caps>
[[nodiscard]] auto storage_stats(Circuit<Caps> const&) -> CircuitStorageStats;

template <CircuitCapabilities Caps>
[[nodiscard]] auto storage_stats(std::span<Circuit<Caps> const>)
		-> CircuitStorageStats;

template <CircuitCapabilities Caps>
[[nodiscard]] auto record(Circuit<Caps> const&)
		-> std::expected<Recording, RecordingError>;

template <Expression E>
[[nodiscard]] auto freeze(E&& expression, RegisterShape shape)
		-> std::expected<Circuit<capabilities_t<E>>, FreezeError>;

template <CircuitCapabilities Caps>
class Circuit final {
 public:
	Circuit(Circuit const&) noexcept = default;
	Circuit(Circuit&& other) noexcept : graph_(other.graph_) {}
	auto operator=(Circuit const&) noexcept -> Circuit& = default;
	auto operator=(Circuit&& other) noexcept -> Circuit& {
		graph_ = other.graph_;
		return *this;
	}

	[[nodiscard]] auto shape() const noexcept -> RegisterShape {
		return detail::graph_shape(graph_);
	}

	[[nodiscard]] auto empty() const noexcept -> bool {
		return detail::graph_empty(graph_);
	}

 private:
	explicit Circuit(std::shared_ptr<detail::FrozenGraph const> graph)
			: graph_(std::move(graph)) {}

	std::shared_ptr<detail::FrozenGraph const> graph_;

	friend struct detail::CircuitAccess;
	template <CircuitCapabilities OtherCaps, NodeVisitor Visitor>
	friend auto walk(Circuit<OtherCaps> const&, Visitor&&) -> void;
	template <CircuitCapabilities OtherCaps>
	friend auto required_qubits(Circuit<OtherCaps> const&) noexcept
			-> std::uint32_t;
	template <CircuitCapabilities OtherCaps>
	friend auto logical_gate_count(Circuit<OtherCaps> const&) -> std::size_t;
	template <CircuitCapabilities OtherCaps>
	friend auto format_as(Circuit<OtherCaps> const&) -> std::string;
	template <CircuitCapabilities OtherCaps>
	friend auto storage_stats(Circuit<OtherCaps> const&) -> CircuitStorageStats;
	template <CircuitCapabilities OtherCaps>
	friend auto storage_stats(std::span<Circuit<OtherCaps> const>)
			-> CircuitStorageStats;
	template <CircuitCapabilities OtherCaps>
	friend auto record(Circuit<OtherCaps> const&)
			-> std::expected<Recording, RecordingError>;
	template <CircuitCapabilities OtherCaps>
	friend auto semantic_view_v1(Circuit<OtherCaps> const&) noexcept
			-> SemanticCircuitViewV1;
	template <Expression E>
	friend auto freeze(E&&, RegisterShape)
			-> std::expected<Circuit<capabilities_t<E>>, FreezeError>;
};

template <CircuitCapabilities Caps>
auto semantic_view_v1(Circuit<Caps> const& circuit) noexcept
		-> SemanticCircuitViewV1 {
	return SemanticCircuitViewV1{circuit.graph_};
}

using UnitaryCircuit = Circuit<unitary_capabilities>;

template <CircuitCapabilities Caps>
struct expression_traits<Circuit<Caps>> {
	using capabilities = Caps;
	using category = detail::frozen_expression_category;
};

}  // namespace qsvt_tools::circuit

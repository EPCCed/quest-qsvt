#pragma once

#include <circuit/capabilities.hpp>
#include <circuit/errors.hpp>
#include <circuit/values.hpp>

#include <boost/mp11/algorithm.hpp>
#include <boost/mp11/set.hpp>
#include <expected>
#include <memory>
#include <type_traits>
#include <utility>

namespace qsvt_tools::circuit {

namespace detail {

class FrozenGraph;
struct CircuitAccess;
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
	template <Expression E>
	friend auto freeze(E&&, RegisterShape)
			-> std::expected<Circuit<capabilities_t<E>>, FreezeError>;
};

using UnitaryCircuit = Circuit<unitary_capabilities>;

template <CircuitCapabilities Caps>
struct expression_traits<Circuit<Caps>> {
	using capabilities = Caps;
	using category = detail::frozen_expression_category;
};

}  // namespace qsvt_tools::circuit

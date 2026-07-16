#pragma once

#include <gates/traits.hpp>

#include <boost/hana/tuple.hpp>
#include <boost/hana/type.hpp>
#include <boost/mp11/algorithm.hpp>
#include <boost/mp11/list.hpp>
#include <boost/mp11/set.hpp>
#include <type_traits>
#include <variant>

namespace qsvt_tools::gates {

using gate_registry = boost::mp11::mp_list<GQSVTRotation,
                                           PauliX,
                                           PauliY,
                                           PauliZ,
                                           Hadamard,
                                           Phase,
                                           TGate,
                                           RotateX,
                                           RotateY,
                                           RotateZ,
                                           AxisRotation,
                                           Swap,
                                           SqrtSwap,
                                           MultiQubitPhaseFlip,
                                           MultiQubitPhaseShift,
                                           PhaseGadget,
                                           PauliString,
                                           PauliGadget,
                                           DiagonalUnitary,
                                           DenseUnitary,
                                           ProjectorPhase,
                                           ProjectorReflection>;

using Gate = boost::mp11::mp_rename<gate_registry, std::variant>;

template <class T>
concept UnitaryGate =
		boost::mp11::mp_contains<gate_registry, std::remove_cvref_t<T>>::value;

template <UnitaryGate G>
struct OrientedGateView {
	G const& gate;
	Orientation orientation;
};

namespace detail {

template <class... G>
constexpr auto make_gate_types(boost::mp11::mp_list<G...>) {
	return boost::hana::make_tuple(boost::hana::type_c<G>...);
}

template <class... G>
consteval auto registry_traits_complete(boost::mp11::mp_list<G...>) -> bool {
	return (CompleteGateTraits<G> && ...);
}

}  // namespace detail

inline constexpr auto gate_types = detail::make_gate_types(gate_registry{});

static_assert(
		std::same_as<boost::mp11::mp_unique<gate_registry>, gate_registry>);
static_assert(detail::registry_traits_complete(gate_registry{}));

}  // namespace qsvt_tools::gates

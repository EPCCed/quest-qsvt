#pragma once

#include <circuit/ir_family.hpp>
#include <circuit/capabilities.hpp>
#include <gates/registry.hpp>

#include <boost/mp11/algorithm.hpp>
#include <boost/mp11/set.hpp>

namespace qsvt_tools::circuit {

template <gates::UnitaryGate G>
class GateExpr;
template <Expression... E>
class StaticSequence;
template <Expression Round>
class DynSeq;
template <Adjointable E>
class AdjointExpr;
template <Controllable E>
class ControlExpr;
template <Relocatable E>
class ShiftExpr;
template <Expression E>
class SharedExpr;
template <class Caps, Expression E>
class WeakenedExpr;

namespace detail {

struct gate_category {};
struct static_sequence_category {};
struct dynamic_sequence_category {};
struct adjoint_category {};
struct control_category {};
struct shift_category {};
struct shared_category {};
struct weakened_category {};

template <class Caps>
using unique_capabilities = boost::mp11::mp_unique<Caps>;

template <class... E>
using sequence_capabilities =
		boost::mp11::mp_set_intersection<unitary_capabilities,
                                     capabilities_t<E>...>;

}  // namespace detail

template <gates::UnitaryGate G>
struct expression_traits<GateExpr<G>> {
	using capabilities =
			detail::unique_capabilities<typename gates::gate_traits<G>::capabilities>;
	using category = detail::gate_category;
};

template <Expression... E>
struct expression_traits<StaticSequence<E...>> {
	using capabilities = detail::sequence_capabilities<E...>;
	using category = detail::static_sequence_category;
};

template <Expression Round>
struct expression_traits<DynSeq<Round>> {
	using capabilities = detail::unique_capabilities<capabilities_t<Round>>;
	using category = detail::dynamic_sequence_category;
};

template <Adjointable E>
struct expression_traits<AdjointExpr<E>> {
	using capabilities = detail::unique_capabilities<capabilities_t<E>>;
	using category = detail::adjoint_category;
};

template <Controllable E>
struct expression_traits<ControlExpr<E>> {
	using capabilities = detail::unique_capabilities<capabilities_t<E>>;
	using category = detail::control_category;
};

template <Relocatable E>
struct expression_traits<ShiftExpr<E>> {
	using capabilities = detail::unique_capabilities<capabilities_t<E>>;
	using category = detail::shift_category;
};

template <Expression E>
struct expression_traits<SharedExpr<E>> {
	using capabilities = detail::unique_capabilities<capabilities_t<E>>;
	using category = detail::shared_category;
};

template <class Caps, Expression E>
	requires CapabilitySubset<Caps, capabilities_t<E>>
struct expression_traits<WeakenedExpr<Caps, E>> {
	using capabilities = detail::unique_capabilities<Caps>;
	using category = detail::weakened_category;
};

}  // namespace qsvt_tools::circuit

#pragma once

#include <circuit/ir_family.hpp>

#include <boost/mp11/algorithm.hpp>
#include <boost/mp11/list.hpp>
#include <boost/mp11/set.hpp>
#include <type_traits>

namespace qsvt_tools::circuit {

struct adjoint_capability {};
struct control_capability {};
struct shift_capability {};

using unitary_capabilities = boost::mp11::
		mp_list<adjoint_capability, control_capability, shift_capability>;

template <class>
struct expression_traits;

template <class T>
using capabilities_t =
		typename expression_traits<std::remove_cvref_t<T>>::capabilities;

template <class T, class Capability>
inline constexpr bool has_capability_v =
		boost::mp11::mp_contains<capabilities_t<T>, Capability>::value;

template <class Subset, class Superset>
concept CapabilitySubset = boost::mp11::mp_empty<
		boost::mp11::mp_set_difference<Subset, Superset>>::value;

template <class T>
concept Expression = requires {
	typename expression_traits<std::remove_cvref_t<T>>::capabilities;
	typename expression_traits<std::remove_cvref_t<T>>::category;
};

template <class T>
concept Adjointable = Expression<T> && has_capability_v<T, adjoint_capability>;

template <class T>
concept Controllable = Expression<T> && has_capability_v<T, control_capability>;

template <class T>
concept Relocatable = Expression<T> && has_capability_v<T, shift_capability>;

}  // namespace qsvt_tools::circuit

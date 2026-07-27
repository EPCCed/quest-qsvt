#pragma once

#include <circuit/ir_family.hpp>
#include <circuit/inspection.hpp>
#include <gates/registry.hpp>

#include <boost/mp11/algorithm.hpp>
#include <boost/mp11/list.hpp>
#include <boost/mp11/set.hpp>
#include <concepts>
#include <expected>
#include <span>
#include <type_traits>

namespace qsvt_tools::circuit {

template <gates::UnitaryGate G>
struct OrientedGateView final {
	gates::Orientation orientation{};
	std::span<double const> scalars{};
	std::span<PayloadKey const> payload_keys{};
};

namespace detail {

template <class>
struct is_unexpected_specialization : std::false_type {};

template <class E>
struct is_unexpected_specialization<std::unexpected<E>> : std::true_type {};

template <class E,
          bool IsUnexpected =
              is_unexpected_specialization<std::remove_cv_t<E>>::value,
          class = void>
struct valid_expected_error : std::false_type {};

template <class E>
struct valid_expected_error<E, false, std::void_t<decltype(sizeof(E))>>
		: std::bool_constant<std::is_object_v<E> && !std::is_array_v<E> &&
                         std::same_as<E, std::remove_cv_t<E>> &&
                         !std::is_abstract_v<E> &&
                         std::is_nothrow_destructible_v<E> &&
                         !is_unexpected_specialization<E>::value> {};

template <class>
struct normalize_type_list;

template <template <class...> class L, class... T>
struct normalize_type_list<L<T...>> {
	using type = boost::mp11::mp_list<T...>;
};

}  // namespace detail

template <class Backend, class G>
concept LowersGate =
		gates::UnitaryGate<G> && requires { typename Backend::error_type; } &&
		detail::valid_expected_error<typename Backend::error_type>::value &&
		requires(Backend& backend,
             OrientedGateView<G> gate,
             std::span<Qubit const> targets,
             std::span<Control const> controls) {
			{
				backend.lower(gate, targets, controls)
			} -> std::same_as<std::expected<void, typename Backend::error_type>>;
		};

namespace detail {

template <class Backend, class... G>
consteval auto coverage_value(boost::mp11::mp_list<G...>) -> bool {
	using Supported =
			typename normalize_type_list<typename Backend::supported_gates>::type;
	if constexpr (!std::same_as<boost::mp11::mp_unique<Supported>, Supported>) {
		return false;
	} else {
		return boost::mp11::mp_empty<boost::mp11::mp_set_difference<
							 gates::gate_registry, Supported>>::value &&
		       boost::mp11::mp_empty<boost::mp11::mp_set_difference<
							 Supported, gates::gate_registry>>::value &&
		       (LowersGate<Backend, G> && ...);
	}
}

template <class Backend, class = void>
struct backend_coverage : std::false_type {};

template <class Backend>
struct backend_coverage<
		Backend,
		std::void_t<
				typename Backend::error_type,
				typename Backend::supported_gates,
				typename normalize_type_list<typename Backend::supported_gates>::type>>
		: std::bool_constant<coverage_value<Backend>(gates::gate_registry{})> {};

}  // namespace detail

template <class Backend>
inline constexpr bool backend_covers_registry_v =
		detail::backend_coverage<Backend>::value;

}  // namespace qsvt_tools::circuit

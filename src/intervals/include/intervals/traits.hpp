#pragma once

#include <boost/hana/tuple.hpp>
#include <boost/hana/type.hpp>
#include <boost/mp11/algorithm.hpp>
#include <boost/mp11/list.hpp>
#include <boost/multiprecision/number.hpp>

#include <concepts>
#include <type_traits>

namespace quest_qsvt::intervals {

enum class endpoint_category {
	production_ieee_floating,
	integral,
	multiprecision,
	unsupported,
};

enum class scalar_category {
	endpoint,
	integral,
	multiprecision,
	interval,
	unsupported,
};

template <typename T, typename = void>
struct custom_scalar_traits {
	using scalar_type = T;
	using base_scalar_type = T;
	using endpoint_type = T;

	static constexpr bool is_supported = false;
	static constexpr bool is_production_endpoint = false;
	static constexpr bool supports_directed_rounding = false;
	static constexpr scalar_category category = scalar_category::unsupported;
};

namespace detail {

using production_endpoint_types =
		boost::mp11::mp_list<float, double, long double>;

template <typename T>
inline constexpr bool listed_production_endpoint =
		boost::mp11::mp_contains<production_endpoint_types,
                             std::remove_cvref_t<T>>::value;

template <typename T, typename = void>
struct endpoint_traits_impl {
	using endpoint_type = T;

	static constexpr bool is_supported = false;
	static constexpr bool is_production = false;
	static constexpr bool is_integral = false;
	static constexpr bool is_multiprecision = false;
	static constexpr endpoint_category category = endpoint_category::unsupported;
	static constexpr bool supports_directed_rounding = false;
	static constexpr bool uses_fenv_rounding = false;
};

template <typename T>
struct endpoint_traits_impl<T,
                            std::enable_if_t<listed_production_endpoint<T>>> {
	using endpoint_type = T;

	static constexpr bool is_supported = true;
	static constexpr bool is_production = true;
	static constexpr bool is_integral = false;
	static constexpr bool is_multiprecision = false;
	static constexpr endpoint_category category =
			endpoint_category::production_ieee_floating;
	static constexpr bool supports_directed_rounding = true;
	static constexpr bool uses_fenv_rounding = true;
};

template <typename T>
struct endpoint_traits_impl<
		T,
		std::enable_if_t<std::integral<T> && !std::same_as<T, bool>>> {
	using endpoint_type = T;

	static constexpr bool is_supported = false;
	static constexpr bool is_production = false;
	static constexpr bool is_integral = true;
	static constexpr bool is_multiprecision = false;
	static constexpr endpoint_category category = endpoint_category::integral;
	static constexpr bool supports_directed_rounding = false;
	static constexpr bool uses_fenv_rounding = false;
};

template <typename Backend,
          boost::multiprecision::expression_template_option ExpressionTemplates>
struct endpoint_traits_impl<
		boost::multiprecision::number<Backend, ExpressionTemplates>> {
	using endpoint_type =
			boost::multiprecision::number<Backend, ExpressionTemplates>;

	static constexpr bool is_supported = false;
	static constexpr bool is_production = false;
	static constexpr bool is_integral = false;
	static constexpr bool is_multiprecision = true;
	static constexpr endpoint_category category =
			endpoint_category::multiprecision;
	static constexpr bool supports_directed_rounding = false;
	static constexpr bool uses_fenv_rounding = false;
};

}  // namespace detail

using production_endpoint_types = detail::production_endpoint_types;

inline constexpr auto production_endpoint_table =
		boost::hana::tuple_t<float, double, long double>;

template <typename T>
struct endpoint_traits : detail::endpoint_traits_impl<std::remove_cvref_t<T>> {
	using endpoint_type = std::remove_cvref_t<T>;
};

template <typename T>
concept directed_rounding_endpoint =
		endpoint_traits<T>::supports_directed_rounding;

template <typename T>
concept production_interval_endpoint =
		std::same_as<T, std::remove_cvref_t<T>> &&
		endpoint_traits<T>::is_production && directed_rounding_endpoint<T> &&
		std::floating_point<T>;

template <typename T>
concept integral_interval_endpoint = endpoint_traits<T>::is_integral;

template <typename T>
concept multiprecision_interval_endpoint =
		endpoint_traits<T>::is_multiprecision;

template <typename T>
concept unsupported_interval_endpoint =
		endpoint_traits<T>::category == endpoint_category::unsupported;

namespace detail {

template <typename T>
concept interval_endpoint =
		production_interval_endpoint<T> && std::regular<std::remove_cvref_t<T>> &&
		std::totally_ordered<std::remove_cvref_t<T>> && requires(T lhs, T rhs) {
			T{0};
			T{2};
			{ lhs + rhs } -> std::convertible_to<T>;
			{ lhs - rhs } -> std::convertible_to<T>;
			{ lhs / T{2} } -> std::convertible_to<T>;
		};

template <typename T, typename U>
concept common_interval_endpoint =
		requires {
			typename std::common_type_t<std::remove_cvref_t<T>,
	                                std::remove_cvref_t<U>>;
		} &&
		interval_endpoint<
				std::common_type_t<std::remove_cvref_t<T>, std::remove_cvref_t<U>>>;

template <typename T, typename U>
	requires common_interval_endpoint<T, U>
using common_endpoint_t =
		std::common_type_t<std::remove_cvref_t<T>, std::remove_cvref_t<U>>;

}  // namespace detail

template <detail::interval_endpoint T>
class interval;

namespace detail {

template <typename T>
struct is_interval_impl : std::false_type {};

template <interval_endpoint T>
struct is_interval_impl<interval<T>> : std::true_type {};

template <typename T>
inline constexpr bool is_interval_v =
		is_interval_impl<std::remove_cvref_t<T>>::value;

template <typename T, typename = void>
struct scalar_traits_impl {
	using custom_traits = custom_scalar_traits<T>;
	using scalar_type = T;
	using base_scalar_type =
			std::conditional_t<custom_traits::is_supported,
	                       typename custom_traits::base_scalar_type,
	                       T>;
	using endpoint_type =
			std::conditional_t<custom_traits::is_supported,
	                       typename custom_traits::endpoint_type,
	                       T>;

	static constexpr bool is_interval = false;
	static constexpr bool is_supported =
			endpoint_traits<T>::category != endpoint_category::unsupported ||
			custom_traits::is_supported;
	static constexpr bool is_production_endpoint =
			endpoint_traits<T>::is_production ||
			custom_traits::is_production_endpoint;
	static constexpr bool supports_directed_rounding =
			endpoint_traits<T>::supports_directed_rounding ||
			custom_traits::supports_directed_rounding;
	static constexpr scalar_category category = [] {
		if constexpr (endpoint_traits<T>::is_production) {
			return scalar_category::endpoint;
		} else if constexpr (endpoint_traits<T>::is_integral) {
			return scalar_category::integral;
		} else if constexpr (endpoint_traits<T>::is_multiprecision) {
			return scalar_category::multiprecision;
		} else if constexpr (custom_traits::is_supported) {
			return custom_traits::category;
		} else {
			return scalar_category::unsupported;
		}
	}();
};

template <interval_endpoint T>
struct scalar_traits_impl<interval<T>> {
	using scalar_type = interval<T>;
	using base_scalar_type = T;
	using endpoint_type = T;

	static constexpr bool is_interval = true;
	static constexpr bool is_supported = true;
	static constexpr bool is_production_endpoint =
			endpoint_traits<T>::is_production;
	static constexpr bool supports_directed_rounding =
			endpoint_traits<T>::supports_directed_rounding;
	static constexpr scalar_category category = scalar_category::interval;
};

template <typename T>
concept scalar_operand =
		!is_interval_v<T> &&
		scalar_traits_impl<std::remove_cvref_t<T>>::is_supported &&
		!std::same_as<std::remove_cvref_t<T>, bool>;

template <typename T>
concept production_scalar_operand =
		scalar_operand<T> &&
		(endpoint_traits<std::remove_cvref_t<T>>::is_production ||
     endpoint_traits<std::remove_cvref_t<T>>::is_integral ||
     scalar_traits_impl<std::remove_cvref_t<T>>::is_production_endpoint);

}  // namespace detail

template <typename T>
struct scalar_traits : detail::scalar_traits_impl<std::remove_cvref_t<T>> {};

template <typename T>
using base_scalar_t = typename scalar_traits<T>::base_scalar_type;

template <typename T>
using endpoint_scalar_t = typename scalar_traits<T>::endpoint_type;

template <typename T>
inline constexpr bool is_supported_scalar_v = scalar_traits<T>::is_supported;

template <typename T>
inline constexpr bool is_production_endpoint_v =
		endpoint_traits<T>::is_production;

template <typename T>
inline constexpr bool is_interval_v = detail::is_interval_v<T>;

}  // namespace quest_qsvt::intervals

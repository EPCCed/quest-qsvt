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

namespace detail {

using production_endpoint_types = boost::mp11::mp_list<float, double, long double>;

template <typename T>
inline constexpr bool listed_production_endpoint =
	boost::mp11::mp_contains<production_endpoint_types, std::remove_cvref_t<T>>::value;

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
struct endpoint_traits_impl<T, std::enable_if_t<listed_production_endpoint<T>>> {
	using endpoint_type = T;

	static constexpr bool is_supported = true;
	static constexpr bool is_production = true;
	static constexpr bool is_integral = false;
	static constexpr bool is_multiprecision = false;
	static constexpr endpoint_category category = endpoint_category::production_ieee_floating;
	static constexpr bool supports_directed_rounding = true;
	static constexpr bool uses_fenv_rounding = true;
};

template <typename T>
struct endpoint_traits_impl<T,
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

template <typename Backend, boost::multiprecision::expression_template_option ExpressionTemplates>
struct endpoint_traits_impl<boost::multiprecision::number<Backend, ExpressionTemplates>> {
	using endpoint_type = boost::multiprecision::number<Backend, ExpressionTemplates>;

	static constexpr bool is_supported = false;
	static constexpr bool is_production = false;
	static constexpr bool is_integral = false;
	static constexpr bool is_multiprecision = true;
	static constexpr endpoint_category category = endpoint_category::multiprecision;
	static constexpr bool supports_directed_rounding = false;
	static constexpr bool uses_fenv_rounding = false;
};

} // namespace detail

using production_endpoint_types = detail::production_endpoint_types;

inline constexpr auto production_endpoint_table =
	boost::hana::tuple_t<float, double, long double>;

template <typename T>
struct endpoint_traits : detail::endpoint_traits_impl<std::remove_cvref_t<T>> {
	using endpoint_type = std::remove_cvref_t<T>;
};

template <typename T>
concept directed_rounding_endpoint = endpoint_traits<T>::supports_directed_rounding;

template <typename T>
concept production_interval_endpoint =
	std::same_as<T, std::remove_cvref_t<T>> && endpoint_traits<T>::is_production &&
	directed_rounding_endpoint<T> && std::floating_point<T>;

template <typename T>
concept integral_interval_endpoint = endpoint_traits<T>::is_integral;

template <typename T>
concept multiprecision_interval_endpoint = endpoint_traits<T>::is_multiprecision;

template <typename T>
concept unsupported_interval_endpoint =
	endpoint_traits<T>::category == endpoint_category::unsupported;

namespace detail {

template <typename T>
concept interval_endpoint =
	production_interval_endpoint<T> && std::regular<std::remove_cvref_t<T>> &&
	std::totally_ordered<std::remove_cvref_t<T>> &&
	requires(T lhs, T rhs) {
		T{0};
		T{2};
		{ lhs + rhs } -> std::convertible_to<T>;
		{ lhs - rhs } -> std::convertible_to<T>;
		{ lhs / T{2} } -> std::convertible_to<T>;
	};

template <typename T, typename U>
concept common_interval_endpoint =
	requires {
		typename std::common_type_t<std::remove_cvref_t<T>, std::remove_cvref_t<U>>;
	} && interval_endpoint<std::common_type_t<std::remove_cvref_t<T>, std::remove_cvref_t<U>>>;

template <typename T, typename U>
	requires common_interval_endpoint<T, U>
using common_endpoint_t = std::common_type_t<std::remove_cvref_t<T>, std::remove_cvref_t<U>>;

} // namespace detail

} // namespace quest_qsvt::intervals

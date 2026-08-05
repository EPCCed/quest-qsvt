//
// Created by Erich Essmann on 18/06/2025.
//
#pragma once

#include <autodiff/common/numbertraits.hpp>
#include <autodiff/forward/dual/dual.hpp>
#include <boost/multiprecision/fwd.hpp>
#include <complex>
#include <concepts>
#include <cstddef>
#include <intervals/traits.hpp>
#include <tuple>
#include <type_traits>
#include <utility>

#if defined(DOXYGEN)
QUEST_QSVT_DOXYGEN_AUTODIFF_TRAITS
#endif

template <typename T>
/**
 * @file function_info.hpp
 * @brief Traits, concepts and type utilities used across qsp_tools.
 *
 * This header provides:
 * - Function traits for deducing arity, arguments and return types of
 *   callables (free functions, member functions, functors).
 * - Concepts for autodiff expressions, floating-point (incl. Boost
 *   multiprecision), and complex numbers.
 * - Helpers for extracting real types and Eigen scalar types.
 * - `evaluation_result_t` to deduce a numerically sensible result type when
 *   mixing real/complex coefficients and inputs.
 * - Convenience concepts to constrain real- and complex-valued functions.
 */

/**
 * @brief Enable autodiff arithmetic on std::complex by inheriting component
 * traits.
 */
struct autodiff::detail::ArithmeticTraits<std::complex<T>>
		: ArithmeticTraits<T> {};  // namespace autodiff::detail

namespace qsp_tools {

/**
 * @brief Primary function trait template (unspecialized).
 */
template <typename T>
struct FunctionTraits;

/**
 * @brief Traits for function pointer types R(*)(Args...).
 *
 * @tparam R    Return type.
 * @tparam Args Argument types.
 */
template <typename R, typename... Args>
struct FunctionTraits<R (*)(Args...)> {
	using result_type = R;
	static constexpr std::size_t arity = sizeof...(Args);

	template <std::size_t i>
	using argument = std::tuple_element_t<i, std::tuple<Args...>>;
};

/**
 * @brief Treat plain function types as function pointers.
 */
template <typename R, typename... Args>
struct FunctionTraits<R(Args...)> : FunctionTraits<R (*)(Args...)> {};

/**
 * @brief Traits for const member function call operator.
 */
template <typename R, typename C, typename... Args>
struct FunctionTraits<R (C::*)(Args...) const> : FunctionTraits<R(Args...)> {};

/**
 * @brief Traits for const noexcept member function call operator.
 */
template <typename C, typename R, typename... Args>
struct FunctionTraits<R (C::*)(Args...) const noexcept>
		: FunctionTraits<R(Args...)> {};

/**
 * @brief Traits for noexcept member function call operator.
 */
template <typename C, typename R, typename... Args>
struct FunctionTraits<R (C::*)(Args...) noexcept> : FunctionTraits<R(Args...)> {
};

/**
 * @brief Fallback for functors/lambdas via `&F::operator()`.
 */
template <typename F>
#if defined(DOXYGEN)
struct FunctionTraits {};
#else
struct FunctionTraits : FunctionTraits<decltype(&F::operator())> {};
#endif

/**
 * @brief Shorthand wrapper exposing key function information for a callable.
 *
 * @tparam Func A function, lambda, or functor type.
 */
template <auto Func>
struct FunctionInfo {
	using traits = FunctionTraits<decltype(Func)>;

	using return_type = typename traits::result_type;
	static constexpr std::size_t arity = traits::arity;
	template <std::size_t i>
	using arg = typename traits::template argument<i>;
};

/**
 * @brief Concept capturing autodiff dual or expression types.
 */
template <typename T>
concept autodiff_expr = autodiff::detail::isDual<std::decay_t<T>> ||
                        autodiff::detail::isExpr<std::decay_t<T>>;

/**
 * @brief Extract the project scalar carried by plain, interval, and autodiff
 * types.
 *
 * This is intentionally project-owned rather than implemented by patching
 * autodiff internals. Autodiff expressions are first reasoned about through
 * their evaluated dual type and then unwrapped again, so interval-backed duals
 * expose their endpoint scalar.
 */
template <typename T>
struct scalar_value {
	using type = quest_qsvt::intervals::base_scalar_t<T>;
};

template <typename T>
	requires quest_qsvt::intervals::is_interval_v<T>
struct scalar_value<T> {
	using type = quest_qsvt::intervals::base_scalar_t<T>;
};

template <autodiff_expr T>
struct scalar_value<T> {
	using evaluated_type = decltype(autodiff::eval(std::declval<T>()));
	using numeric_type = autodiff::detail::NumericType<evaluated_type>;
	using type = typename scalar_value<numeric_type>::type;
};

template <typename T>
using scalar_value_t = typename scalar_value<std::remove_cvref_t<T>>::type;

/**
 * @brief Concept for floating-point types including Boost multiprecision
 * numbers.
 */
template <typename T>
concept floating_point =
		std::floating_point<T> || boost::multiprecision::is_number<T>::value;

/**
 * @brief Concept for types having a nested value_type.
 */
template <typename T>
concept has_value_type = requires { typename T::value_type; };

/**
 * @brief Concept for std::complex-like numbers with floating-point value_type.
 */
template <typename T>
concept complex_number = has_value_type<T> && requires {
	requires std::same_as<T, std::complex<typename T::value_type>>;
	requires floating_point<typename T::value_type>;
};

/**
 * @brief Extract the real component type from T (passes T through if already
 * real).
 */
template <typename T>
struct real_type {
	using type = T;
};

/**
 * @brief real_type specialization for std::complex: yields the value_type.
 */
template <complex_number T>
struct real_type<T> {
	using type = typename T::value_type;
};

/**
 * @brief Convenience alias for `typename real_type<T>::type`.
 */
template <class T>
using real_t = typename real_type<T>::type;

// Helpers
namespace details {

/**
 * @brief Extract Eigen scalar type from a matrix-like type.
 */
template <class Mat>
using eigen_scalar_t = typename std::remove_cvref_t<Mat>::Scalar;

/**
 * @brief True if T is a complex_number concept type.
 */
template <class T>
inline constexpr bool is_complex_v = complex_number<std::remove_cvref_t<T>>;
}  // namespace details

/**
 * @brief Deduce an evaluation result type for coefficient vector and input U.
 *
 * If either coefficient scalar or input U is complex, returns std::complex
 * with a real part type being the common real type of both. Otherwise, uses a
 * decayed product type of the Eigen scalar and U.
 */
template <class Mat, class U>
using evaluation_result_t = std::conditional_t<
		(details::is_complex_v<details::eigen_scalar_t<Mat>> ||
     details::is_complex_v<U>),
		std::complex<
				std::common_type_t<real_t<details::eigen_scalar_t<Mat>>, real_t<U>>>,
		std::remove_cvref_t<decltype(std::declval<details::eigen_scalar_t<Mat>>() *
                                 std::declval<U>())>>;

/**
 * @brief Concept for real-valued functions f: R -> R under type R.
 */
template <typename F, typename R>
concept real_function = requires(F f, R x) {
	{ std::invoke(f, x) } -> std::convertible_to<R>;
};

/**
 * @brief Concept for complex-valued functions f: R -> C under real R.
 */
template <typename F, typename R>
concept complex_function = requires(F f, R x) {
	{ std::invoke(f, x) } -> std::convertible_to<std::complex<R>>;
};

/**
 * @brief Convenience alias for a complex autodiff dual with real type T.
 */
template <complex_number T>
using cxdual = autodiff::Dual<T, T>;

}  // namespace qsp_tools

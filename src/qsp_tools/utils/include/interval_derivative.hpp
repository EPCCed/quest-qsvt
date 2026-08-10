//
// Created by Erich Essmann on 18/06/2025.
//
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <expected>
#include <functional>
#include <ranges>
#include <tuple>
#include <type_traits>
#include <utility>

#include <autodiff/forward/dual.hpp>
#include <intervals.hpp>

#include "function_info.hpp"

namespace qsp_tools::critical_point {
namespace qi = quest_qsvt::intervals;

/**
 * @file interval_derivative.hpp
 * @brief Interval arithmetic types and autodiff-based interval derivatives.
 *
 * This header provides interval types backed by quest_qsvt::intervals, along
 * with convenience aliases for autodiff dual numbers whose base domain is an
 * interval. It also exposes `make_interval_derivatives`, a factory that
 * returns first- and second-derivative callables computing interval-valued
 * derivatives using automatic differentiation over interval dual numbers.
 *
 * Design notes:
 * - The autodiff integration relies on ArithmeticTraits specializations to
 *   treat intervals as arithmetic for the autodiff library.
 */

/**
 * @brief Primary interval type alias for critical-point routines.
 */
template <typename T>
concept interval_real =
		qi::production_interval_endpoint<std::remove_cvref_t<T>>;

template <typename T>
using interval_t = qi::interval<T>;
}  // namespace qsp_tools::critical_point

/**
 * @brief Enable autodiff arithmetic for quest_qsvt interval types.
 */
template <typename T>
struct autodiff::detail::ArithmeticTraits<
		qsp_tools::critical_point::interval_t<T>> {
	static constexpr bool isArithmetic = true;
};

namespace qsp_tools::critical_point {

/**
 * @brief First-order autodiff dual with interval base and epsilon parts.
 */
template <qi::production_interval_endpoint T>
using interval_dual = autodiff::Dual<interval_t<T>, interval_t<T>>;

/**
 * @brief Second-order autodiff dual with interval base (for f'').
 */
template <qi::production_interval_endpoint T>
using interval_dual_2nd = autodiff::HigherOrderDual<2, interval_t<T>>;

/** @brief Third-order autodiff dual with interval base (for f'''). */
template <qi::production_interval_endpoint T>
using interval_dual_3rd = autodiff::HigherOrderDual<3, interval_t<T>>;

/** @brief Typed failures from interval-derivative evaluation. */
enum struct IntervalDerivativeError : std::uint8_t {
	/** @brief Directed rounding could not be established. */
	DirectedRoundingFailure,
	/** @brief The differentiated callback threw an exception. */
	CallbackFailure,
	/** @brief The derivative image is the empty interval. */
	InvalidEnclosure,
	/** @brief The derivative image has a non-finite endpoint. */
	NonFiniteEnclosure,
	/** @brief The derivative image violates interval endpoint ordering. */
	ArithmeticInvariantFailure
};

/** @brief Provenance tag for derivatives generated from one callable. */
struct generated_interval_derivative_provenance {};

/** @brief Provenance tag for explicitly declared shared interval derivatives.
 */
struct declared_shared_interval_derivative_provenance {};

/** @brief Validated interval image or a typed derivative-evaluation failure. */
template <interval_real T>
using IntervalDerivativeEvaluation =
		std::expected<interval_t<T>, IntervalDerivativeError>;

namespace interval_derivative_detail {

template <std::size_t... Orders>
[[nodiscard]] consteval auto valid_order_pack() -> bool {
	if constexpr (sizeof...(Orders) == 0) {
		return false;
	} else {
		constexpr std::array values{Orders...};
		return values.front() > 0 &&
		       std::ranges::adjacent_find(values, std::greater_equal{}) ==
		           values.end();
	}
}

template <std::size_t Order, std::size_t... Orders>
inline constexpr bool contains_order_v = ((Order == Orders) || ...);

template <typename T>
using derivative_scalar_t = scalar_value_t<std::remove_cvref_t<T>>;

template <typename T>
concept interval_derivative_argument =
		qi::production_interval_endpoint<derivative_scalar_t<T>> &&
		qi::scalar_traits<T>::is_production_endpoint &&
		(qi::is_interval_v<T> || std::convertible_to<T, derivative_scalar_t<T>>);

template <typename T>
[[nodiscard]] auto make_rounding_failure()
		-> interval_t<derivative_scalar_t<T>> {
	return interval_t<derivative_scalar_t<T>>::empty();
}

template <typename T>
[[nodiscard]] auto make_derivative_seed(T const& value)
		-> interval_t<derivative_scalar_t<T>> {
	using scalar_t = derivative_scalar_t<T>;
	if constexpr (qi::is_interval_v<T>) {
		return value;
	} else {
		return qi::detail::scalar_interval<scalar_t>(value);
	}
}

}  // namespace interval_derivative_detail

/** @brief Require a non-empty, strictly increasing sequence of positive orders.
 */
template <std::size_t... Orders>
concept valid_interval_derivative_orders =
		interval_derivative_detail::valid_order_pack<Orders...>();

/** @brief Build validated evaluators for the requested derivative orders. */
template <std::size_t... Orders, typename Function>
	requires valid_interval_derivative_orders<Orders...>
[[nodiscard]] auto make_interval_derivatives(Function&& function);

/**
 * @brief Build declared evaluators for shared derivative orders.
 *
 * @pre The callbacks are a caller-declared, unverified assertion that they
 * rigorously enclose the requested derivatives of one shared scalar source on
 * every evaluated interval. The declared provenance tag records that
 * assertion; it does not validate it.
 */
template <std::size_t... Orders, typename... Callbacks>
	requires valid_interval_derivative_orders<Orders...> &&
           (sizeof...(Orders) == sizeof...(Callbacks))
[[nodiscard]] auto make_shared_interval_derivatives(Callbacks&&... callbacks);

namespace interval_derivative_detail {

template <interval_real T>
[[nodiscard]] auto validate_derivative_image(interval_t<T> image)
		-> IntervalDerivativeEvaluation<T> {
	if (image.is_empty()) {
		return std::unexpected(IntervalDerivativeError::InvalidEnclosure);
	}
	if (!std::isfinite(image.lower_unchecked()) ||
	    !std::isfinite(image.upper_unchecked())) {
		return std::unexpected(IntervalDerivativeError::NonFiniteEnclosure);
	}
	if (image.lower_unchecked() > image.upper_unchecked()) {
		return std::unexpected(IntervalDerivativeError::ArithmeticInvariantFailure);
	}
	return image;
}

template <typename Function, std::size_t... Orders>
class GeneratedIntervalDerivativeBundle;

template <std::size_t... Orders, typename Function>
	requires valid_interval_derivative_orders<Orders...>
[[nodiscard]] auto make_generated_interval_derivatives(Function&& function);

template <typename Function, std::size_t... Orders>
class GeneratedIntervalDerivativeBundle {
	GeneratedIntervalDerivativeBundle(Function function)
			: function_{std::move(function)} {}

	template <std::size_t... RequestedOrders, typename RequestedFunction>
		requires valid_interval_derivative_orders<RequestedOrders...>
	friend auto make_generated_interval_derivatives(RequestedFunction&& function);

 public:
	using provenance_type = generated_interval_derivative_provenance;

	template <std::size_t Order>
	static constexpr bool supports =
			interval_derivative_detail::contains_order_v<Order, Orders...>;

	template <std::size_t Order, typename Argument>
		requires supports<Order> &&
	           interval_derivative_detail::interval_derivative_argument<Argument>
	[[nodiscard]] auto evaluate(Argument const& value) const
			-> IntervalDerivativeEvaluation<
					interval_derivative_detail::derivative_scalar_t<Argument>> {
		using scalar_type =
				interval_derivative_detail::derivative_scalar_t<Argument>;
		auto rounding = qi::scoped_rounding::create();
		if (!rounding) {
			return std::unexpected(IntervalDerivativeError::DirectedRoundingFailure);
		}
		try {
			using dual_type =
					autodiff::HigherOrderDual<Order, interval_t<scalar_type>>;
			dual_type x{interval_derivative_detail::make_derivative_seed(value)};
			auto image = autodiff::derivative<Order>(function_, autodiff::wrt(x),
			                                         autodiff::at(x));
			return validate_derivative_image(interval_t<scalar_type>{image});
		} catch (...) {
			return std::unexpected(IntervalDerivativeError::CallbackFailure);
		}
	}

 private:
	Function function_;
};

template <std::size_t... Orders, typename Function>
	requires valid_interval_derivative_orders<Orders...>
[[nodiscard]] auto make_generated_interval_derivatives(Function&& function) {
	using bundle_type =
			GeneratedIntervalDerivativeBundle<std::decay_t<Function>, Orders...>;
	return bundle_type{std::forward<Function>(function)};
}

template <std::size_t Order, std::size_t... Orders>
[[nodiscard]] consteval auto order_index() -> std::size_t {
	constexpr std::array values{Orders...};
	return static_cast<std::size_t>(std::ranges::find(values, Order) -
	                                values.begin());
}

template <typename Result, typename T>
concept normalizable_interval_derivative_result =
		interval_real<T> && (std::same_as<std::remove_cvref_t<Result>,
                                      IntervalDerivativeEvaluation<T>> ||
                         requires(Result&& result) {
													 interval_t<T>{std::forward<Result>(result)};
												 });

template <std::size_t Order,
          typename CallbackTuple,
          typename Argument,
          std::size_t... Orders>
concept shared_interval_derivative_callback_for =
		interval_derivative_argument<Argument> &&
		requires(CallbackTuple const& callbacks, Argument const& value) {
			requires normalizable_interval_derivative_result<
					decltype(std::invoke(
							std::get<order_index<Order, Orders...>()>(callbacks), value)),
					derivative_scalar_t<Argument>>;
		};

template <typename CallbackTuple, std::size_t... Orders>
class SharedIntervalDerivativeBundle;

template <std::size_t... Orders, typename... Callbacks>
	requires valid_interval_derivative_orders<Orders...> &&
           (sizeof...(Orders) == sizeof...(Callbacks))
[[nodiscard]] auto make_declared_shared_interval_derivatives(
		Callbacks&&... callbacks);

template <typename CallbackTuple, std::size_t... Orders>
class SharedIntervalDerivativeBundle {
	explicit SharedIntervalDerivativeBundle(CallbackTuple callbacks)
			: callbacks_{std::move(callbacks)} {}

	template <std::size_t... RequestedOrders, typename... RequestedCallbacks>
		requires valid_interval_derivative_orders<RequestedOrders...> &&
	           (sizeof...(RequestedOrders) == sizeof...(RequestedCallbacks))
	friend auto make_declared_shared_interval_derivatives(
			RequestedCallbacks&&... callbacks);

 public:
	using provenance_type = declared_shared_interval_derivative_provenance;

	template <std::size_t Order>
	static constexpr bool supports = contains_order_v<Order, Orders...>;

	template <std::size_t Order, typename Argument>
		requires supports<Order> &&
	           shared_interval_derivative_callback_for<Order,
	                                                   CallbackTuple,
	                                                   Argument,
	                                                   Orders...>
	[[nodiscard]] auto evaluate(Argument const& value) const
			-> IntervalDerivativeEvaluation<derivative_scalar_t<Argument>> {
		using scalar_type = derivative_scalar_t<Argument>;
		auto rounding = qi::scoped_rounding::create();
		if (!rounding) {
			return std::unexpected(IntervalDerivativeError::DirectedRoundingFailure);
		}
		try {
			auto&& callback = std::get<order_index<Order, Orders...>()>(callbacks_);
			auto result = std::invoke(callback, value);
			using expected_type = IntervalDerivativeEvaluation<scalar_type>;
			if constexpr (std::same_as<std::remove_cvref_t<decltype(result)>,
			                           expected_type>) {
				return std::move(result).and_then(
						[](auto image) { return validate_derivative_image(image); });
			} else {
				return validate_derivative_image(
						interval_t<scalar_type>{std::move(result)});
			}
		} catch (...) {
			return std::unexpected(IntervalDerivativeError::CallbackFailure);
		}
	}

 private:
	CallbackTuple callbacks_;
};

template <std::size_t... Orders, typename... Callbacks>
	requires valid_interval_derivative_orders<Orders...> &&
           (sizeof...(Orders) == sizeof...(Callbacks))
[[nodiscard]] auto make_declared_shared_interval_derivatives(
		Callbacks&&... callbacks) {
	using callback_tuple = std::tuple<std::decay_t<Callbacks>...>;
	using bundle_type = SharedIntervalDerivativeBundle<callback_tuple, Orders...>;
	return bundle_type{callback_tuple{std::forward<Callbacks>(callbacks)...}};
}

}  // namespace interval_derivative_detail

/** @brief Require a bundle to evaluate one requested derivative order. */
template <typename Bundle, std::size_t Order, typename T>
concept interval_derivative_evaluator_for =
		interval_real<T> && std::remove_cvref_t<Bundle>::template supports<Order> &&
		requires(Bundle const& bundle, interval_t<T> const& value) {
			{
				bundle.template evaluate<Order>(value)
			} -> std::same_as<IntervalDerivativeEvaluation<T>>;
		};

/** @brief Require a bundle to evaluate every requested derivative order. */
template <typename Bundle, typename T, std::size_t... Orders>
concept interval_derivative_bundle_for =
		interval_real<T> &&
		(interval_derivative_evaluator_for<Bundle, Orders, T> && ...);

/** @brief Require a generated or declared bundle with shared provenance. */
template <typename Bundle, typename T, std::size_t... Orders>
concept shared_interval_derivative_bundle_for =
		interval_real<T> && interval_derivative_bundle_for<Bundle, T, Orders...> &&
		requires { typename std::remove_cvref_t<Bundle>::provenance_type; } &&
		(std::same_as<typename std::remove_cvref_t<Bundle>::provenance_type,
                  generated_interval_derivative_provenance> ||
     std::same_as<typename std::remove_cvref_t<Bundle>::provenance_type,
                  declared_shared_interval_derivative_provenance>);

template <std::size_t... Orders, typename Function>
	requires valid_interval_derivative_orders<Orders...>
[[nodiscard]] auto make_interval_derivatives(Function&& function) {
	return interval_derivative_detail::make_generated_interval_derivatives<
			Orders...>(std::forward<Function>(function));
}

template <std::size_t... Orders, typename... Callbacks>
	requires valid_interval_derivative_orders<Orders...> &&
           (sizeof...(Orders) == sizeof...(Callbacks))
[[nodiscard]] auto make_shared_interval_derivatives(Callbacks&&... callbacks) {
	return interval_derivative_detail::make_declared_shared_interval_derivatives<
			Orders...>(std::forward<Callbacks>(callbacks)...);
}

/**
 * @brief Build interval-valued first and second derivative callables for a
 * function.
 *
 * Given a callable `fun` that can be evaluated on an interval domain, returns
 * two lambdas `(df, d2f)` such that:
 * - `df(x)` computes the first derivative as an interval using autodiff.
 * - `d2f(x)` computes the second derivative as an interval using autodiff.
 *
 * Overload behavior by input type T:
 * - If `T` is a builtin floating-point, an interval dual is created from the
 *   scalar x (implicitly promoting to an interval) and passed to autodiff.
 * - If `T` is already an interval, the same interval type is used as the base
 *   of the interval dual, preserving inclusion guarantees.
 *
 * @tparam Func Callable type; should be compatible with interval inputs.
 * @param fun   Function f(x) to differentiate.
 * @return std::tuple of (df, d2f) interval-derivative callables.
 */
template <typename Func>
auto make_interval_derivatives(Func&& fun) {
	auto stored_fun = std::forward<Func>(fun);
	// first derivative
	auto df = [stored_fun]<typename T>(T x) {
		static_assert(interval_derivative_detail::interval_derivative_argument<T>,
		              "interval derivatives require a production interval endpoint "
		              "or quest_qsvt::intervals::interval over one");
		using scalar_t = interval_derivative_detail::derivative_scalar_t<T>;
		auto rounding = qi::scoped_rounding::create();
		if (!rounding) {
			return interval_derivative_detail::make_rounding_failure<T>();
		}
		interval_dual<scalar_t> xd{
				interval_derivative_detail::make_derivative_seed(x)};
		return autodiff::derivative(stored_fun, autodiff::wrt(xd),
		                            autodiff::at(xd));
	};

	// second derivative
	auto d2f = [stored_fun]<typename T>(T x) {
		static_assert(interval_derivative_detail::interval_derivative_argument<T>,
		              "interval derivatives require a production interval endpoint "
		              "or quest_qsvt::intervals::interval over one");
		using scalar_t = interval_derivative_detail::derivative_scalar_t<T>;
		auto rounding = qi::scoped_rounding::create();
		if (!rounding) {
			return interval_derivative_detail::make_rounding_failure<T>();
		}
		interval_dual_2nd<scalar_t> xd{
				interval_derivative_detail::make_derivative_seed(x)};
		return autodiff::derivative<2>(stored_fun, autodiff::wrt(xd),
		                               autodiff::at(xd));
	};

	return std::make_tuple(df, d2f);
}

/**
 * @brief Build interval-valued first through third derivative callables.
 *
 * All three callables are generated from the same stored function, preserving
 * the shared-C3 provenance required by third-derivative classification proofs.
 */
template <typename Func>
auto make_interval_derivatives_through_third(Func&& fun) {
	auto stored_fun = std::forward<Func>(fun);
	auto [df, d2f] = make_interval_derivatives(stored_fun);
	auto d3f = [stored_fun]<typename T>(T x) {
		static_assert(interval_derivative_detail::interval_derivative_argument<T>,
		              "interval derivatives require a production interval endpoint "
		              "or quest_qsvt::intervals::interval over one");
		using scalar_t = interval_derivative_detail::derivative_scalar_t<T>;
		auto rounding = qi::scoped_rounding::create();
		if (!rounding) {
			return interval_derivative_detail::make_rounding_failure<T>();
		}
		interval_dual_3rd<scalar_t> xd{
				interval_derivative_detail::make_derivative_seed(x)};
		return autodiff::derivative<3>(stored_fun, autodiff::wrt(xd),
		                               autodiff::at(xd));
	};
	return std::make_tuple(std::move(df), std::move(d2f), std::move(d3f));
}

}  // namespace qsp_tools::critical_point

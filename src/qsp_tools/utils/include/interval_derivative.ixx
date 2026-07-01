//
// Created by Erich Essmann on 18/06/2025.
//
module;
#include <tuple>
#include <type_traits>
#include <utility>

#include <autodiff/forward/dual.hpp>
#include <autodiff/forward/utils/derivative.hpp>

export module qsp.utils.interval_derivative;
import qsp.utils.function_info;
import intervals;


export namespace qsp_tools::critical_point {
namespace qi = quest_qsvt::intervals;

/**
 * @file interval_derivative.ixx
 * @brief Interval arithmetic types and autodiff-based interval derivatives.
 *
 * This header provides interval types backed by quest_qsvt::intervals, along with
 * convenience aliases for autodiff dual numbers whose base domain is an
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
concept interval_real = qi::production_interval_endpoint<std::remove_cvref_t<T>>;

template <typename T>
using interval_t = qi::interval<T>;
}  // namespace qsp_tools::critical_point
export {
/**
 * @brief Enable autodiff arithmetic for quest_qsvt interval types.
 */
template <typename T>
struct autodiff::detail::ArithmeticTraits<
		qsp_tools::critical_point::interval_t<T>> {
	static constexpr bool isArithmetic = true;
};
}
export namespace qsp_tools::critical_point {

/**
 * @brief First-order autodiff dual with interval base and epsilon parts.
 */
template <qi::production_interval_endpoint T>
using interval_dual =
		autodiff::Dual<interval_t<T>, interval_t<T>>;

/**
 * @brief Second-order autodiff dual with interval base (for f'').
 */
template <qi::production_interval_endpoint T>
using interval_dual_2nd = autodiff::HigherOrderDual<2, interval_t<T>>;

namespace detail {

template <typename T>
using derivative_scalar_t = scalar_value_t<std::remove_cvref_t<T>>;

template <typename T>
concept interval_derivative_argument =
		qi::production_interval_endpoint<derivative_scalar_t<T>> &&
		qi::scalar_traits<T>::is_production_endpoint &&
		(qi::is_interval_v<T> || std::convertible_to<T, derivative_scalar_t<T>>);

template <typename T>
[[nodiscard]] auto make_rounding_failure() -> interval_t<derivative_scalar_t<T>> {
	return interval_t<derivative_scalar_t<T>>::empty();
}

template <typename T>
[[nodiscard]] auto make_derivative_seed(T const& value)
		-> interval_t<derivative_scalar_t<T>> {
	if constexpr (qi::is_interval_v<T>) {
		return value;
	} else {
		return {value};
	}
}

template <typename Expr>
auto evaluate_autodiff_result(Expr&& expr) {
	if constexpr (autodiff::detail::isExpr<std::remove_cvref_t<Expr>>) {
		autodiff::detail::DualType<std::remove_cvref_t<Expr>> result{};
		autodiff::detail::assign(result, std::forward<Expr>(expr));
		return result;
	} else {
		return std::forward<Expr>(expr);
	}
}

}  // namespace detail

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
		static_assert(detail::interval_derivative_argument<T>,
		              "interval derivatives require a production interval endpoint "
		              "or quest_qsvt::intervals::interval over one");
		using scalar_t = detail::derivative_scalar_t<T>;
		auto rounding = qi::scoped_rounding::create();
		if (!rounding) {
			return detail::make_rounding_failure<T>();
		}
		interval_dual<scalar_t> xd{detail::make_derivative_seed(x)};
		autodiff::seed(autodiff::wrt(xd), interval_t<scalar_t>{1});
		auto result = detail::evaluate_autodiff_result(stored_fun(xd));
		return autodiff::derivative(result);
	};

	// second derivative
	auto d2f = [stored_fun]<typename T>(T x) {
		static_assert(detail::interval_derivative_argument<T>,
		              "interval derivatives require a production interval endpoint "
		              "or quest_qsvt::intervals::interval over one");
		using scalar_t = detail::derivative_scalar_t<T>;
		auto rounding = qi::scoped_rounding::create();
		if (!rounding) {
			return detail::make_rounding_failure<T>();
		}
		interval_dual_2nd<scalar_t> xd{detail::make_derivative_seed(x)};
		autodiff::seed(autodiff::wrt(xd), interval_t<scalar_t>{1});
		auto result = detail::evaluate_autodiff_result(stored_fun(xd));
		return autodiff::derivative<2>(result);
	};

	return std::make_tuple(df, d2f);
}

}  // namespace qsp_tools::critical_point

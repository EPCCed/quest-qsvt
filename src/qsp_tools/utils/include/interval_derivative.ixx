//
// Created by Erich Essmann on 18/06/2025.
//
module;
#include <autodiff/forward/dual.hpp>
#include <boost/multiprecision/cpp_bin_float.hpp>
#include <boost/numeric/interval.hpp>
#include <boost/numeric/interval/io.hpp>
#include <boost/numeric/interval/transc.hpp>

export module qsp.utils:interval;
import :function_info;

export namespace qsp_tools::critical_point {
namespace bn = boost::numeric;

/**
 * @file interval_derivative.hpp
 * @brief Interval arithmetic types and autodiff-based interval derivatives.
 *
 * This header provides interval types backed by Boost.Interval, along with
 * convenience aliases for autodiff dual numbers whose base domain is an
 * interval. It also exposes `make_interval_derivatives`, a factory that
 * returns first- and second-derivative callables computing interval-valued
 * derivatives using automatic differentiation over interval dual numbers.
 *
 * Design notes:
 * - The interval policy uses saving/restoring of rounding state and strict
 *   checking to ensure inclusion (conservative) arithmetic.
 * - The autodiff integration relies on ArithmeticTraits specializations to
 *   treat intervals as arithmetic for the autodiff library.
 */

/**
 * @brief Default Boost.Interval policy used across critical-point routines.
 *
 * Uses rounded transcendental functions and strict runtime checking.
 */
template <typename T>
using default_policy = bn::interval_lib::policies<
#if defined(__x86_64__)
		bn::interval_lib::save_state<bn::interval_lib::rounded_transc_exact<T>>,
#elif defined(__ARM_ARCH_ISA_A64)
		bn::interval_lib::save_state<bn::interval_lib::rounded_transc_std<T>>,
#else
		bn::interval_lib::save_state<bn::interval_lib::rounded_transc_std<T>>,
#endif
		bn::interval_lib::checking_strict<T>>;

/**
 * @brief Primary interval type alias with the default policy.
 */
template <typename T, typename Policy = default_policy<T>>
using interval_t = bn::interval<T, Policy>;
}  // namespace qsp_tools::critical_point

/**
 * @brief Enable autodiff arithmetic for Boost interval types.
 */
export template <typename T, typename Policy>
struct autodiff::detail::ArithmeticTraits<
		qsp_tools::critical_point::interval_t<T, Policy>> {
	static constexpr bool isArithmetic = true;
};

export namespace qsp_tools::critical_point {

/**
 * @brief First-order autodiff dual with interval base and epsilon parts.
 */
template <floating_point T, typename Policy = default_policy<T>>
using interval_dual =
		autodiff::Dual<interval_t<T, Policy>, interval_t<T, Policy>>;

/**
 * @brief Second-order autodiff dual with interval base (for f'').
 */
template <floating_point T, typename Policy = default_policy<T>>
using interval_dual_2nd = autodiff::HigherOrderDual<2, interval_t<T, Policy>>;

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
		using arg_t = std::decay_t<T>;
		if constexpr (std::is_floating_point_v<arg_t>) {
			using scalar_t = arg_t;
			interval_dual<scalar_t> xd{x};
			return autodiff::derivative(stored_fun, autodiff::wrt(xd),
			                            autodiff::at(xd));
		} else {
			using scalar_t = typename arg_t::base_type;
			interval_dual<scalar_t> xd{x};
			return autodiff::derivative(stored_fun, autodiff::wrt(xd),
			                            autodiff::at(xd));
		}
	};

	// second derivative
	auto d2f = [stored_fun]<typename T>(T x) {
		using arg_t = std::decay_t<T>;
		if constexpr (std::is_floating_point_v<arg_t>) {
			using scalar_t = arg_t;
			interval_dual_2nd<scalar_t> xd{x};
			return autodiff::derivative<2>(stored_fun, autodiff::wrt(xd),
			                               autodiff::at(xd));
		} else {
			using scalar_t = typename arg_t::base_type;
			interval_dual_2nd<scalar_t> xd{x};
			return autodiff::derivative<2>(stored_fun, autodiff::wrt(xd),
			                               autodiff::at(xd));
		}
	};

	return std::make_tuple(df, d2f);
}

}  // namespace qsp_tools::critical_point

//
// Created by Erich Essmann on 09/04/2025.
//
module;
#include "config/eigen.hpp"

#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>
#include <numbers>
#include <type_traits>
#include <utility>

#include <Eigen/Eigen>
#include <autodiff/forward/dual.hpp>

export module qsp.utils:chebyshev;
import :function_info;
import utils;

export namespace qsp_tools::chebyshev {

/**
 * @file chebyshev.hpp
 * @brief Chebyshev polynomial utilities and basis conversions for QSP/QSVT.
 *
 * This header provides numerically robust primitives for working with
 * Chebyshev polynomials of the first kind \f$T_n(x)\f$ and conversions between
 * the Chebyshev basis and the monomial basis. It includes:
 * - Horner evaluation for polynomials expressed in the monomial basis.
 * - Clenshaw evaluation for polynomials in the Chebyshev basis.
 * - Direct evaluation of \f$T_n(x)\f$ via the three-term recurrence.
 * - Conversions between monomial and Chebyshev bases, including interval-aware
 *   variants and a DCT-II based implementation for efficiency and stability.
 *
 * The routines support real and complex coefficients and interoperate with the
 * autodiff dual/expr types used elsewhere in qsp_tools. Where appropriate,
 * overloads are provided that collapse expression templates to stable dual
 * numbers before evaluation.
 *
 * Notes on numerical behavior:
 * - Clenshaw’s algorithm is preferred for evaluating Chebyshev expansions and
 *   is stable for \f$|x| \leq 1\f$; it generally behaves well slightly outside
 * too.
 * - Conversions between bases can be ill-conditioned for large degree in the
 *   monomial basis. The DCT-based path improves stability but very high
 *   degrees may still suffer loss of accuracy. See unit tests for practical
 *   tolerances used in this project.
 */

/**
 * @brief Evaluate a polynomial in the monomial basis using Horner's method.
 *
 * Computes \f$p(t) = c[0] + c[1] t + \ldots + c[n-1] t^{n-1}\f$ using Horner's
 * scheme. The result type is deduced to correctly handle real/complex mixing
 * via `evaluation_result_t`.
 *
 * @tparam Vector  Eigen-compatible column vector type holding coefficients.
 * @tparam Scalar  Point type (real/complex). This overload excludes autodiff
 *                 expression types; see the autodiff overload below.
 * @param c        Polynomial coefficients in monomial basis (lowest degree
 *                 first).
 * @param t        The evaluation point.
 * @return Value of p(t) with type `evaluation_result_t<Vector, Scalar>`.
 * @complexity \f$\mathcal{O}(n)\f$
 */

template <class Vector, class Scalar>
	requires(!autodiff_expr<Scalar>)
auto evaluate_polynomial(Vector const& c, Scalar const& t)
		-> evaluation_result_t<Vector, Scalar> {
	using R = evaluation_result_t<Vector, Scalar>;  // result / accumulator type

	R result{0};
	for (Eigen::Index i = c.size() - 1; i >= 0; --i) {
		result = result * t + static_cast<R>(c[i]);
	}
	return result;
}

template <class Vector, autodiff_expr Expr>
auto evaluate_polynomial(Vector const& c, Expr const& t_expr) {
	// Collapse the expression to a stable dual number of type D
	auto t = autodiff::eval(t_expr);
	using D = std::decay_t<decltype(t)>;

	D result{0};
	for (Eigen::Index i = c.size() - 1; i >= 0; --i) {
		result = result * t + c[i];
	}
	return result;
}

/**
 * @brief Evaluate the Chebyshev polynomial of the first kind \f$T_n(x)\f$.
 *
 * Uses the three-term recurrence:
 * \f{eqnarray*}{
 * T_0(x) &=& 1, \\
 * T_1(x) &=& x, \\
 * T_k(x) &=& 2x T_{k-1}(x) - T_{k-2}(x).\f}
 *
 * @tparam Scalar  Real, complex, or autodiff-compatible scalar type.
 * @param n        Degree n >= 0.
 * @param x        Evaluation point.
 * @return \f$T_n(x)\f$ with the same scalar type as `x`.
 * @complexity \f$\mathcal{O}(n)\f$.
 */
template <typename Scalar>
constexpr auto chebyshev_t(std::size_t n, Scalar const& x) -> Scalar {
	if (n == 0) {
		return Scalar{1};
	}
	if (n == 1) {
		return x;
	}

	Scalar Tkm2 = Scalar{1};  // T_0
	Scalar Tkm1 = x;          // T_1
	Scalar Tk{};              // current

	for (std::size_t k = 2; k <= n; ++k) {
		Tk = Scalar{2} * x * Tkm1 - Tkm2;
		Tkm2 = Tkm1;
		Tkm1 = Tk;
	}
	return Tk;
}

/**
 * @brief Evaluate a Chebyshev expansion using Clenshaw’s algorithm.
 *
 * Given coefficients c such that
 * \f[p(t) = \sum_{k=0}^{n-1} c[k] T_k(t)\f],
 * evaluates \f$p(t)\f$p stably via Clenshaw’s recurrence.
 *
 * @tparam Vector  Eigen-compatible column vector of coefficients.
 * @tparam Scalar  Point type (real/complex). This overload excludes autodiff
 *                 expression types; see the autodiff overload below.
 * @param c        Chebyshev coefficients on [-1, 1] (c[0]..c[n-1]).
 * @param t        Evaluation point t (typically in [-1, 1] for best stability).
 * @return p(t) with type `evaluation_result_t<Vector, Scalar>`.
 * @complexity \f$\mathcal{O}(n)\f$.
 */
template <class Vector, class Scalar>
	requires(!autodiff_expr<Scalar>)
auto evaluate_chebyshev(Vector const& c, Scalar const t)
		-> evaluation_result_t<Vector, Scalar> {
	using R = evaluation_result_t<Vector, Scalar>;  // result / accumulator type

	R b_kplus2{0};
	R b_kplus1{0};

	for (int k = static_cast<int>(c.size()) - 1; k >= 0; --k) {
		R const two_t = R(2) * t;
		R const b_k = static_cast<R>(c[k]) + (two_t * b_kplus1) - b_kplus2;

		b_kplus2 = b_kplus1;
		b_kplus1 = b_k;
	}

	return b_kplus1 - (t * b_kplus2);  // Clenshaw post‑processing
}

template <class Vector, autodiff_expr Expr>
	requires(autodiff_expr<Expr>)
auto evaluate_chebyshev(Vector const& c, Expr const& t_expr) {
	// Collapse the expression to a stable dual number of type D
	auto t = autodiff::eval(t_expr);
	using D = std::decay_t<decltype(t)>;

	D b_kplus2{0};
	D b_kplus1{0};

	for (int k = static_cast<int>(c.size()) - 1; k >= 0; --k) {
		D const two_t = D(2) * t;
		D b_k = c[k] + (two_t * b_kplus1) - b_kplus2;

		b_kplus2 = b_kplus1;
		b_kplus1 = b_k;
	}
	return b_kplus1 - (t * b_kplus2);
}

/**
 * @brief Evaluate a Chebyshev expansion defined on a general interval \f$[a,
 * b]\f$.
 *
 * Maps \f$x \in [a, b]\f$ to \f$t \in [-1, 1]\f$ via \f$t = \frac{(2x -
 * (a+b))}{(b-a)}\f$, then evaluates
 * \f$\sum c[k] T_k(t)\f$ using `evaluate_chebyshev`.
 *
 * @tparam Real         Floating-point real type for interval and coefficients.
 * @param cheb_coeffs   Chebyshev coefficients on [-1, 1].
 * @param x             Point in [a, b] to evaluate.
 * @param a             Interval lower bound.
 * @param b             Interval upper bound (must satisfy b != a).
 * @return p(x) as a complex value of the same real precision as `Real`.
 */
template <floating_point Real>
auto evaluate_chebyshev_on_interval(
		Eigen::Matrix<std::complex<Real>, Eigen::Dynamic, 1> const& cheb_coeffs,
		Real x,
		Real a,
		Real b) -> std::complex<Real> {
	// Transform x from [a,b] to [-1,1]
	Real t = (2 * x - (a + b)) / (b - a);
	return evaluate_chebyshev(cheb_coeffs, t);
}

/**
 * @brief Convert Chebyshev coefficients to monomial coefficients.
 *
 * Forms the monomial expansion of \f$p(x) = \sum c[k] T_k(x)\f$ by building the
 * monomial representation of \f$T_k\f$ via its recurrence, then accumulating
 * with c[k]. Works for real and complex coefficient vectors.
 *
 * @tparam CoeffVector  Eigen-compatible column vector type.
 * @param cheb_coeffs   Coefficients in Chebyshev basis (c[0]..c[n-1]).
 * @return Monomial-basis coefficients (lowest degree first).
 * @complexity \f$\mathcal{O}(n^2)\f$
 */
template <typename CoeffVector>
auto chebyshev_to_monomial_impl(CoeffVector const& cheb_coeffs) -> CoeffVector {
	int n = static_cast<int>(cheb_coeffs.size());
	if (n == 0) {
		return CoeffVector();
	}
	if (n == 1) {
		return cheb_coeffs;
	}

	CoeffVector T_k_minus_2 = CoeffVector::Zero(n);
	T_k_minus_2(0) = 1;  // T_0

	CoeffVector T_k_minus_1 = CoeffVector::Zero(n);
	T_k_minus_1(1) = 1;  // T_1

	CoeffVector mono_coeffs =
			(cheb_coeffs(0) * T_k_minus_2) + (cheb_coeffs(1) * T_k_minus_1);

	for (int k = 2; k < n; ++k) {
		CoeffVector T_k = CoeffVector::Zero(n);
		T_k.tail(n - 1) = 2 * T_k_minus_1.head(n - 1);
		T_k -= T_k_minus_2;

		mono_coeffs += cheb_coeffs(k) * T_k;

		T_k_minus_2 = T_k_minus_1;
		T_k_minus_1 = T_k;
	}

	return mono_coeffs;
}

template <typename Scalar>
auto chebyshev_to_monomial(
		Eigen::Matrix<Scalar, Eigen::Dynamic, 1> const& cheb_coeffs)
		-> Eigen::Matrix<Scalar, Eigen::Dynamic, 1> {
	return chebyshev_to_monomial_impl(cheb_coeffs);
}

/**
 * @brief Convert monomial coefficients to Chebyshev coefficients.
 *
 * Uses two strategies depending on degree n:
 * - For small n (<= 20): builds a transformation matrix for T_k and solves
 *   T^T c = m directly (more stable at small sizes).
 * - For larger n: samples p(x) on Chebyshev nodes and applies a DCT-II to
 *   obtain Chebyshev coefficients, followed by scale corrections.
 *
 * @tparam CoeffVector  Eigen-compatible column vector type (real or complex).
 * @param mono_coeffs   Monomial-basis coefficients (lowest degree first).
 * @return Chebyshev-basis coefficients on [-1, 1].
 * @complexity \f$\mathcal{O}(n^3)\f$ (small n path) or \f$\mathcal{O}(n \log
 * n)\f$ with FFT-based DCT.
 * @note Conversions at high degree can be ill-conditioned in the monomial
 *       basis; prefer staying in the Chebyshev basis when possible.
 */
template <typename CoeffVector>
auto monomial_to_chebyshev_impl(CoeffVector const& mono_coeffs) -> CoeffVector {
	using Scalar = typename CoeffVector::Scalar;
	using RealScalar = typename Eigen::NumTraits<Scalar>::Real;

	int n = static_cast<int>(mono_coeffs.size());
	if (n == 0) {
		return CoeffVector();
	}

	if (n == 1) {
		return mono_coeffs;
	}

	// Direct matrix transformation
	if (n <= 20) {
		// Build transformation matrix from monomial to Chebyshev basis
		Eigen::Matrix<Scalar, Eigen::Dynamic, Eigen::Dynamic> T(n, n);
		T.setZero();

		// T_0 = 1
		T(0, 0) = Scalar(1);

		if (n > 1) {
			// T_1 = x
			T(1, 1) = Scalar(1);
		}

		// Use recurrence relation: T_{n+1} = 2xT_n - T_{n-1}
		for (int k = 2; k < n; ++k) {
			// T_k coefficients
			for (int j = 0; j < n; ++j) {
				if (j > 0) {
					T(k, j) = Scalar(2) * T(k - 1, j - 1);
				}
				if (j < n) {
					T(k, j) -= T(k - 2, j);
				}
			}
		}

		// Solve T^T * cheb_coeffs = mono_coeffs for cheb_coeffs
		return T.transpose().colPivHouseholderQr().solve(mono_coeffs);
	}

	// Evaluate polynomial at Chebyshev nodes
	CoeffVector values(n);
	for (int k = 0; k < n; ++k) {
		RealScalar x_k =
				std::cos(std::numbers::pi_v<RealScalar> *
		             (RealScalar(k) + RealScalar(0.5)) / RealScalar(n));

		// Evaluate polynomial at real point x_k
		if constexpr (std::is_same_v<Scalar, RealScalar>) {
			values(k) = evaluate_polynomial(mono_coeffs, x_k);
		} else {
			// For complex coefficients, evaluate at real point
			values(k) = evaluate_polynomial(mono_coeffs, Scalar(x_k));
		}
	}

	// Apply DCT-II
	CoeffVector cheb_coeffs = utils::transform::dct2(values);

	// Correct scaling for DCT-II to Chebyshev coefficients
	// Based on the orthogonal DCT-II definition
	cheb_coeffs *= std::sqrt(RealScalar(2) / RealScalar(n));
	if (n > 0) {
		cheb_coeffs(0) /= std::sqrt(RealScalar(2));
	}

	return cheb_coeffs;
}

template <typename Scalar>
auto monomial_to_chebyshev(
		Eigen::Matrix<Scalar, Eigen::Dynamic, 1> const& mono_coeffs)
		-> Eigen::Matrix<Scalar, Eigen::Dynamic, 1> {
	return monomial_to_chebyshev_impl(mono_coeffs);
}

/**
 * @brief Convert monomial coefficients on \f$[a, b]\f$ to Chebyshev
 * coefficients.
 *
 * Applies the affine change of variables \f$x = \alpha t + \beta\f$ with
 * \f$\alpha = (b-a)/2\f$,
 * \f$\beta = (b+a)/2\f$ to rewrite \f$p(x)\f$ in terms of \f$t \in [-1, 1]\f$,
 * expands via the binomial theorem, and then calls
 * `monomial_to_chebyshev_impl`.
 *
 * @tparam Real        Floating-point real type for interval and precision.
 * @param mono_coeffs  Monomial coefficients on [a, b] (complex valued).
 * @param a            Interval lower bound.
 * @param b            Interval upper bound.
 * @return Chebyshev coefficients on \f$[-1, 1]\f$ representing p over \f$[a,
 * b]\f$.
 * @note When \f$|b-a|\f$ is very small, returns a well-defined degenerate
 * result by evaluating the polynomial at the single point instead of dividing
 * by
 *       \f$(b-a)\f$.
 */
template <floating_point Real>
auto monomial_to_chebyshev_on_interval(
		Eigen::Matrix<std::complex<Real>, Eigen::Dynamic, 1> const& mono_coeffs,
		Real a,
		Real b) -> Eigen::Matrix<std::complex<Real>, Eigen::Dynamic, 1> {
	using Complex = std::complex<Real>;
	int n = static_cast<int>(mono_coeffs.size());

	if (n == 0) {
		return Eigen::Matrix<Complex, Eigen::Dynamic, 1>();
	}

	if (std::abs(b - a) < std::numeric_limits<Real>::epsilon() * 10) {
		// Near-zero interval, return coefficients for constant polynomial
		Eigen::Matrix<Complex, Eigen::Dynamic, 1> result(n);
		result.setZero();
		if (n > 0) {
			// Evaluate at the single point
			result(0) = evaluate_polynomial(mono_coeffs, a);
		}
		return result;
	}

	// Method 1: Transform monomial coefficients from [a,b] to [-1,1] first
	// p(x) on [a,b] becomes q(t) on [-1,1] where x = (b-a)/2 * t + (b+a)/2

	// Build transformation matrix for x = alpha*t + beta
	Real alpha = (b - a) / Real(2);
	Real beta = (b + a) / Real(2);

	Eigen::Matrix<Complex, Eigen::Dynamic, 1> mono_normalized(n);
	mono_normalized.setZero();

	// Transform coefficients: p(alpha*t + beta) = sum c_k*(alpha*t + beta)^k
	for (int k = 0; k < n; ++k) {
		// Expand (alpha*t + beta)^k using binomial theorem
		Complex coeff = mono_coeffs(k);
		for (int j = 0; j <= k; ++j) {
			// C(k,j) * alpha^j * beta^(k-j)
			Real binomial_coeff = Real(1);
			for (int i = 0; i < j; ++i) {
				binomial_coeff *= Real(k - i) / Real(i + 1);
			}

			Complex term = coeff * Complex(binomial_coeff) *
			               Complex(std::pow(alpha, j)) *
			               Complex(std::pow(beta, k - j));
			mono_normalized(j) += term;
		}
	}

	// Now convert from monomial on [-1,1] to Chebyshev on [-1,1]
	auto cheb_normalized = monomial_to_chebyshev_impl(mono_normalized);

	// Chebyshev coefficients are the same for [a,b] as for [-1,1]
	// because T_k((2x-(a+b))/(b-a)) = T_k^[a,b](x)
	return cheb_normalized;
}

/**
 * @brief Transform Chebyshev coefficients from \f$[-1, 1]\f$ to \f$[a, b]\f$
 * (identity).
 *
 * For Chebyshev polynomials of the first kind we have
 * \f$T_k^{[a,b]}(x) = T_k((2x - (a+b)) / (b-a))\f$. Therefore the coefficient
 * vector is invariant under a change of interval; only the evaluation map
 * changes. This routine returns the input unchanged to emphasize this property.
 *
 * @tparam Real                    Floating-point real type for precision.
 * @param cheb_coeffs_normalized   Coefficients on [-1, 1].
 * @param a                        Interval lower bound (unused).
 * @param b                        Interval upper bound (unused).
 * @return The same coefficients, to be evaluated with the interval mapping.
 * @see evaluate_chebyshev_on_interval
 */
template <floating_point Real>
auto transform_chebyshev_basis(
		Eigen::Matrix<std::complex<Real>, Eigen::Dynamic, 1> const&
				cheb_coeffs_normalized,
		Real /*unused*/,
		Real /*unused*/) -> Eigen::Matrix<std::complex<Real>, Eigen::Dynamic, 1> {
	// For Chebyshev polynomials, the coefficients remain the same when we scale
	// the interval! This is because T_k^[a,b](x) = T_k((2x-(a+b))/(b-a)) So if
	// P(t) = Σ c_k T_k(t), then P((2x-(a+b))/(b-a)) = Σ c_k T_k^[a,b](x)
	return cheb_coeffs_normalized;
}

}  // namespace qsp_tools::chebyshev

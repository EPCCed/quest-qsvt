//
// Created by Erich Essmann on 20/08/2025.
//
#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <limits>
#include <map>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <Eigen/Eigen>
#include <unsupported/Eigen/FFT>

#include <Eigen/src/Core/Matrix.h>
#include <Eigen/src/Core/util/Constants.h>
#include <Eigen/src/SVD/BDCSVD.h>
#include <fmt/format.h>
#include <spdlog/spdlog.h>
#include <range/v3/view/iota.hpp>

#include "formatter.hpp"

#include "chebyshev.hpp"
#include "dct.hpp"
#include "function_info.hpp"
#include "golden_search.hpp"

namespace qsp_tools::polynomial {
/**
 * @file polynomial.hpp
 * @brief Basis-agnostic polynomial representation with evaluation and algebra.
 *
 * This header defines a templated `Polynomial<Scalar, Basis>` type supporting
 * common orthogonal bases (Monomial, Chebyshev, Hermite, Laguerre, Jacobi) and
 * the Laurent basis (allowing negative exponents). It provides:
 * - Dense coefficient storage with an optional exponent offset (Laurent only).
 * - Evaluation in the native basis (Horner, Clenshaw, three-term recurrences).
 * - Arithmetic (+, −, scalar×, polynomial× via `multiply`).
 * - Derivative/integral with basis-preserving fast paths and conversion
 * fallbacks.
 * - Composition and basic structure queries (support, orders, symmetry).
 * - Utilities: Schwarz transform, conjugate, sharp, and sup-norm estimation.
 *
 * Numerical notes:
 * - The monomial basis becomes ill-conditioned at high degree; prefer
 *   Chebyshev when possible. Derivative/integral may convert through monomial
 *   when a direct rule isn’t implemented for the basis.
 * - For Laurent evaluation at x = 0 with negative powers, the function may
 *   diverge; a guard returns +∞ for real x in such cases.
 */
// ------------------------------------------------------------------------------------------
// Basis and parameters
// ------------------------------------------------------------------------------------------
/**
 * @brief Supported polynomial bases.
 */
enum class Basis : uint8_t {
	Monomial,
	Chebyshev,
	Hermite,
	Laguerre,
	Jacobi,
	Laurent
};

/**
 * @brief Parameters for certain families of orthogonal polynomials.
 */
template <floating_point Real>
struct BasisParams {
	// Hermite: 0=probabilists He_n, 1=physicists H_n
	int hermite_kind = 1;
	// Laguerre: alpha ≥ -1
	Real laguerre_alpha = Real{0};
	// Jacobi: alpha, beta > -1 (Legendre at 0,0)
	Real jacobi_alpha = Real{0};
	Real jacobi_beta = Real{0};
};

// ------------------------------------------------------------------------------------------
// Traits & helpers
// ------------------------------------------------------------------------------------------

/**
 * @brief Relative magnitude threshold for trimming and comparisons.
 */
template <typename Scalar>
constexpr auto machine_threshold() -> real_t<Scalar> {
	return std::numeric_limits<real_t<Scalar>>::epsilon() * real_t<Scalar>(10);
}

template <typename T>
constexpr char var_symbol_v = complex_number<T> ? 'z' : 'x';

/**
 * @brief Error codes for polynomial operations and conversions.
 */
enum class PolynomialError : uint8_t {
	SizeMismatch,
	UnsupportedBasisConversion,
	NotLaurent,
	InvalidArgument
};

// Forward declaration so operator* can call it (ADL-friendly)
template <typename Scalar, Basis B>
class Polynomial;

template <typename Scalar, Basis B>
auto multiply(Polynomial<Scalar, B> const& a, Polynomial<Scalar, B> const& b)
		-> std::expected<Polynomial<Scalar, B>, PolynomialError>;

template <typename PolyScalar, Basis B, typename Scalar>
auto evaluate(Polynomial<PolyScalar, B> const& p, Scalar const& x)
		-> evaluation_result_t<typename Polynomial<PolyScalar, B>::Vec, Scalar>;

template <typename Scalar>
auto schwarz_transform(Polynomial<Scalar, Basis::Laurent> const& poly)
		-> Polynomial<Scalar, Basis::Laurent>;

template <typename Scalar>
auto conjugate(Polynomial<Scalar, Basis::Laurent> const& poly)
		-> Polynomial<Scalar, Basis::Laurent>;

template <typename Scalar>
auto sharp(Polynomial<Scalar, Basis::Laurent> const& poly)
		-> Polynomial<Scalar, Basis::Laurent>;

/**
 * @brief Generate all n-th roots of unity on the unit circle.
 *
 * Returns ω_k = exp(i 2π k / n) for k = 0..n-1 as a lazy view; collect to a
 * container with ranges if needed.
 */
template <floating_point Real>
auto generate_roots_of_unity(std::size_t n) {
	namespace views = ranges::views;
	using complex_type = std::complex<Real>;

	constexpr auto two_pi = Real{2} * std::numbers::pi_v<Real>;
	auto const angle_step = two_pi / static_cast<Real>(n);

	auto roots = views::iota(0, static_cast<int>(n)) |
	             views::transform([angle_step](int k) -> complex_type {
								 auto const angle = angle_step * static_cast<Real>(k);
								 return {std::cos(angle), std::sin(angle)};
							 });

	return roots;
}
}  // namespace qsp_tools::polynomial

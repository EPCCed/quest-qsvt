//
// Created by Erich Essmann on 20/08/2025.
//
#pragma once

#include "config/eigen.hpp"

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
#include <new>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <Eigen/Dense>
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
 * @brief Error codes for polynomial operations and conversions.
 */
enum class PolynomialError : uint8_t {
	SizeMismatch,
	UnsupportedBasisConversion,
	NotLaurent,
	InvalidArgument,
	InvalidBasisParameters,
	IncompatibleBasisParameters,
	ExponentRangeOverflow,
	ResourceOverflow,
	AllocationFailure
};

/** @brief Hermite-family normalization convention. */
enum class HermiteConvention : uint8_t { Probabilists, Physicists };

/**
 * @brief Parameters for certain families of orthogonal polynomials.
 */
template <floating_point Real>
class BasisParams {
 public:
	/** @brief Default to physicists' Hermite and zero family parameters. */
	constexpr BasisParams() = default;

	/** @brief Construct a valid Hermite convention. */
	[[nodiscard]] static constexpr auto hermite(HermiteConvention convention)
			-> BasisParams {
		return BasisParams{HermiteTag{}, convention};
	}

	/** @brief Construct Laguerre parameters when alpha is finite and > -1. */
	[[nodiscard]] static auto laguerre(Real alpha)
			-> std::expected<BasisParams, PolynomialError> {
		if (!finite(alpha) || alpha <= Real{-1}) {
			return std::unexpected(PolynomialError::InvalidBasisParameters);
		}
		return BasisParams{LaguerreTag{}, alpha};
	}

	/** @brief Construct Jacobi parameters when alpha and beta are finite and >
	 * -1. */
	[[nodiscard]] static auto jacobi(Real alpha, Real beta)
			-> std::expected<BasisParams, PolynomialError> {
		if (!finite(alpha) || !finite(beta) || alpha <= Real{-1} ||
		    beta <= Real{-1}) {
			return std::unexpected(PolynomialError::InvalidBasisParameters);
		}
		return BasisParams{JacobiTag{}, alpha, beta};
	}

	[[nodiscard]] constexpr auto hermite_convention() const noexcept
			-> HermiteConvention {
		return hermite_convention_;
	}
	[[nodiscard]] constexpr auto laguerre_alpha() const noexcept -> Real {
		return laguerre_alpha_;
	}
	[[nodiscard]] constexpr auto jacobi_alpha() const noexcept -> Real {
		return jacobi_alpha_;
	}
	[[nodiscard]] constexpr auto jacobi_beta() const noexcept -> Real {
		return jacobi_beta_;
	}

	/** @brief Compare only the parameters that participate in basis B. */
	template <Basis B>
	[[nodiscard]] constexpr auto compatible_with(
			BasisParams const& other) const noexcept -> bool {
		if constexpr (B == Basis::Hermite) {
			return hermite_convention_ == other.hermite_convention_;
		} else if constexpr (B == Basis::Laguerre) {
			return laguerre_alpha_ == other.laguerre_alpha_;
		} else if constexpr (B == Basis::Jacobi) {
			return jacobi_alpha_ == other.jacobi_alpha_ &&
			       jacobi_beta_ == other.jacobi_beta_;
		} else {
			return true;
		}
	}

 private:
	struct HermiteTag {};
	struct LaguerreTag {};
	struct JacobiTag {};

	constexpr BasisParams(HermiteTag, HermiteConvention convention)
			: hermite_convention_{convention} {}
	constexpr BasisParams(LaguerreTag, Real alpha) : laguerre_alpha_{alpha} {}
	constexpr BasisParams(JacobiTag, Real alpha, Real beta)
			: jacobi_alpha_{alpha}, jacobi_beta_{beta} {}

	[[nodiscard]] static auto finite(Real const& value) -> bool {
		using std::isfinite;
		return isfinite(value);
	}

	HermiteConvention hermite_convention_ = HermiteConvention::Physicists;
	Real laguerre_alpha_ = Real{0};
	Real jacobi_alpha_ = Real{0};
	Real jacobi_beta_ = Real{0};
};

namespace detail {
template <typename Real>
struct JacobiRecurrenceCoefficients {
	Real x;
	Real constant;
	Real previous;
};

/** Coefficients for P_degree from P_(degree-1) and P_(degree-2). */
template <typename Real>
[[nodiscard]] constexpr auto jacobi_recurrence_coefficients(int degree,
                                                            Real alpha,
                                                            Real beta)
		-> JacobiRecurrenceCoefficients<Real> {
	auto const n = Real(degree);
	auto const two_n_ab = (Real{2} * n) + alpha + beta;
	auto const denominator =
			Real{2} * n * (n + alpha + beta) * (two_n_ab - Real{2});
	return {
			.x = ((two_n_ab - Real{1}) * two_n_ab * (two_n_ab - Real{2})) /
	         denominator,
			.constant = ((two_n_ab - Real{1}) * ((alpha * alpha) - (beta * beta))) /
	                denominator,
			.previous =
					(Real{2} * (n + alpha - Real{1}) * (n + beta - Real{1}) * two_n_ab) /
					denominator};
}
}  // namespace detail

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
auto try_conjugate(Polynomial<Scalar, Basis::Laurent> const& poly)
		-> std::expected<Polynomial<Scalar, Basis::Laurent>, PolynomialError>;

template <typename Scalar>
auto sharp(Polynomial<Scalar, Basis::Laurent> const& poly)
		-> Polynomial<Scalar, Basis::Laurent>;

template <typename Scalar>
auto try_sharp(Polynomial<Scalar, Basis::Laurent> const& poly)
		-> std::expected<Polynomial<Scalar, Basis::Laurent>, PolynomialError>;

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

	auto roots = views::iota(std::size_t{0}, n) |
	             views::transform([angle_step](std::size_t k) -> complex_type {
								 auto const angle = angle_step * static_cast<Real>(k);
								 return {std::cos(angle), std::sin(angle)};
							 });

	return roots;
}
}  // namespace qsp_tools::polynomial

//
// Nonlinear Laurent Fourier Transform (NLFT) utilities for QSP/QSVT.
//
#pragma once
#include "config/eigen.hpp"

#include <cmath>
#include <complex>
#include <numbers>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

#include <fmt/format.h>
#include <spdlog/spdlog.h>
#include <Eigen/Eigen>
#include <range/v3/to_container.hpp>
#include <range/v3/view/concat.hpp>
#include <unsupported/Eigen/FFT>

#include "function_info.hpp"
#include "polynomial.hpp"
#include "weiss.hpp"

namespace qsp_tools::nlft {

using polynomial::Basis;
using polynomial::Laurent;
using polynomial::Polynomial;
using polynomial::schwarz_transform;

/**
 * @file nlft.hpp
 * @brief Forward and inverse nonlinear Fourier transform between reflection
 *        coefficients and paired Laurent polynomials.
 *
 * This module provides a divide-and-conquer implementation of the forward and
 * inverse NLFT used to shuttle between a sequence of reflection coefficients
 * `gamma` and a pair of Laurent polynomials `(a, b)` satisfying the Weiss/
 * scattering relations used elsewhere in qsp_tools. The routines are
 * templated over complex scalar types and rely on polynomial operations
 * (addition, multiplication, conjugation, shifting, truncation) defined in the
 * polynomial utilities.
 *
 * High-level API:
 * - `forward_transform(gamma) -> (a(z), b(z))`
 * - `inverse_transform(a(z), b(z)) -> (gamma, xi_n(z), eta_n(z))`
 *
 * Numerics and domains:
 * - All polynomials here are Laurent series represented with explicit offsets.
 * - The inverse routine is written in terms of `a_star` (conjugate of `a`),
 *   while the public wrapper accepts `a` and performs conjugation internally.
 * - Errors from polynomial operations are translated to `NLFTError`.
 */

/**
 * @brief Error codes for NLFT operations.
 */
enum class NLFTError : std::uint8_t {
	InvalidInput,
	MultiplyFailed,
	SizeMismatch,
	FftDomain,
};

// ----------------------------
// Types
// ----------------------------

/**
 * @brief Forward transform output state holding Laurent polynomials a and b.
 *
 * @tparam Scalar Complex scalar type satisfying `complex_number`.
 */
template <complex_number Scalar>
struct ForwardState {
	Laurent<Scalar> a_poly;
	Laurent<Scalar> b_poly;
};

template <complex_number Scalar>
using ForwardResult = std::expected<ForwardState<Scalar>, NLFTError>;

/**
 * @brief Inverse transform output with reflection coefficients and auxiliaries.
 *
 * Produces the sequence `gamma` and the degree-n auxiliary polynomials
 * `xi_n(z)` and `eta_n(z)` required by the recursion.
 */
template <complex_number Scalar>
struct InverseState {
	// Combined output for one recursion
	std::vector<Scalar> gamma;  // length n
	Laurent<Scalar> xi;         // ξ_n(z), offset 0
	Laurent<Scalar> eta;        // η_n(z), offset 0
};

template <complex_number Scalar>
using InverseResult = std::expected<InverseState<Scalar>, NLFTError>;

// ----------------------------
// Helpers
// ----------------------------

namespace details {
/**
 * @brief Map polynomial-layer errors to NLFT error codes (and log).
 */
inline auto promote_error(polynomial::PolynomialError const& err) -> NLFTError {
	spdlog::error("Polynomial multiply() failed\n{}", err);
	switch (err) {
		case polynomial::PolynomialError::InvalidArgument:
			return NLFTError::InvalidInput;
			break;
		case polynomial::PolynomialError::SizeMismatch:
			return NLFTError::SizeMismatch;
			break;
		case polynomial::PolynomialError::UnsupportedBasisConversion:
			return NLFTError::FftDomain;
			break;
		default:
			return NLFTError::MultiplyFailed;
			break;
	}
}

/**
 * @brief Combine two `expected` values with a binary operation if both are ok.
 */
template <class T, class E, class F>
auto lift2(std::expected<T, E> x, std::expected<T, E> y, F&& combine)
		-> std::expected<T, E> {
	return std::move(x).and_then(
			[rhs = std::move(y),
	     operation = std::forward<F>(combine)](T lhs) mutable {
				return std::move(rhs).and_then([&lhs, &operation](T rhs_value) mutable {
					return std::invoke(operation, std::move(lhs), std::move(rhs_value));
				});
			});
}

// -----------------------------------------
// Core recursion: Algorithm 1 (inverse NLFT)
// Input: a_star, b  (both Laurent, offset=0), length n = size()
// Output: gamma (length n), and ξ_n, η_n polynomials (offset=0).
// -----------------------------------------
/**
 * @brief Inverse NLFT divide-and-conquer recursion (internal).
 *
 * Implements the inverse transform from the paired Laurent polynomials
 * `(a_star, b)` to reflection coefficients `gamma`, returning also the
 * auxiliary polynomials `(xi_n, eta_n)` used by the recurrence. The base case
 * `n=1` extracts a single reflection coefficient; larger n are split at
 * `m=ceil(n/2)` and solved recursively (up then down), combining via polynomial
 * products and `sharp()/conjugate()` operations.
 *
 * @tparam Scalar Complex scalar type.
 * @param a_star Conjugate of a(z) with offset 0, length n.
 * @param b      b(z) with offset 0, length n.
 * @return InverseResult containing {gamma, xi_n, eta_n} or an error code.
 */
template <typename Scalar>
auto inverse_transform_impl(Laurent<Scalar> const& a_star,
                            Laurent<Scalar> const& b) -> InverseResult<Scalar> {
	namespace views = ranges::views;
	using real_type = real_t<Scalar>;
	int const n = a_star.size();

	if (n == 0) {
		return InverseState{.gamma = {},
		                    .xi = Laurent<Scalar>({}),
		                    .eta = Laurent<Scalar>({Scalar{1}})};
	}

	// Base case: n=1 (Algorithm 1, Step 1)
	if (n == 1) {
		Scalar a00 = a_star.at(0);
		Scalar b00 = b.at(0);
		if (std::abs(a00) < polynomial::machine_threshold<Scalar>()) {
			spdlog::error("NLIFFT: a*[0]: {} - Is too close to zero", a00);
			return std::unexpected(NLFTError::InvalidInput);
		}

		Scalar F0 = b00 / a00;
		real_type r = std::sqrt(real_type(1) + std::norm(F0));

		return InverseState{.gamma = {{F0}},
		                    .xi = Laurent<Scalar>({F0 / r}),
		                    .eta = Laurent<Scalar>({1.0 / r})};
	}

	int const m = (n % 2) ? n / 2 + 1 : n / 2;  // ceil(n/2)
	return inverse_transform_impl(a_star.truncate(0, m - 1), b.truncate(0, m - 1))
	    .and_then([&a_star, &b, m, n](auto&& up_res) -> InverseResult<Scalar> {
				auto& [F_up, xi_m, eta_m] = up_res;
				auto am_star_res =
						lift2((eta_m.conjugate() * a_star).transform_error(promote_error),
		              (xi_m.conjugate() * b).transform_error(promote_error),
		              [](auto&& t3, auto&& t4) {
										return (t3 + t4).transform_error(promote_error);
									});
				if (!am_star_res) {
					return std::unexpected(am_star_res.error());
				}
				auto& am_star = am_star_res.value();

				auto bm_res = lift2((eta_m * b).transform_error(promote_error),
		                        (xi_m * a_star).transform_error(promote_error),
		                        [](auto&& t3, auto&& t4) {
															return (t3 - t4).transform_error(promote_error);
														});
				if (!bm_res) {
					return std::unexpected(bm_res.error());
				}
				auto& bm = bm_res.value();

				bm.shift(-m);

				return inverse_transform_impl(am_star.truncate(0, n - m - 1),
		                                  bm.truncate(0, n - m - 1))
		        .and_then([&eta_m, &xi_m,
		                   F_up](auto&& down_res) -> InverseResult<Scalar> {
							auto& [F_down, xi_mn, eta_mn] = down_res;
							auto xi_n_res =
									lift2((eta_m.sharp() * xi_mn).transform_error(promote_error),
			                  (xi_m * eta_mn).transform_error(promote_error),
			                  [](auto&& t3, auto&& t4) {
													return (t3 + t4).transform_error(promote_error);
												});
							if (!xi_n_res) {
								return std::unexpected(xi_n_res.error());
							}
							auto& xi_n = xi_n_res.value();

							auto eta_n_res =
									lift2((eta_m * eta_mn).transform_error(promote_error),
			                  (xi_m.sharp() * xi_mn).transform_error(promote_error),
			                  [](auto&& t3, auto&& t4) {
													return (t3 - t4).transform_error(promote_error);
												});
							if (!eta_n_res) {
								return std::unexpected(eta_n_res.error());
							}
							auto& eta_n = eta_n_res.value();

							return InverseState{
									.gamma = views::concat(F_up, F_down) | ranges::to_vector,
									.xi = std::move(xi_n),
									.eta = std::move(eta_n)};
						});
			});
}

// -----------------------------------------
/**
 * @brief Forward NLFT recursion producing paired Laurent polynomials.
 *
 * Given a contiguous slice of reflection coefficients `gamma[inf:sup)`,
 * returns the pair `(a, b)` corresponding to that segment using a balanced
 * recursion with polynomial products and conjugations.
 *
 * @tparam Scalar Complex scalar type.
 * @param gamma  Full sequence of reflection coefficients.
 * @param inf    Start index (inclusive) into `gamma`.
 * @param sup    End index (exclusive) into `gamma`.
 * @param offset Logical offset applied to indices when slicing from `gamma`.
 * @return ForwardResult with `(a, b)` or an error code.
 */
template <complex_number Scalar>
auto forward_transform_impl(std::vector<Scalar> const& gamma,
                            int inf,
                            int sup,
                            int offset = 0) -> ForwardResult<Scalar> {
	if (sup - inf <= 0) {
		return ForwardState{
				.a_poly = Laurent<Scalar>({{1.0, 0.0}}),
				.b_poly = Laurent<Scalar>({{0.0, 0.0}}),
		};
	}
	if (sup - inf <= 1) {
		auto F = gamma.at(static_cast<size_t>(inf + offset));
		auto den = std::sqrt(Scalar(1.0, 0.0) + F * std::conj(F));
		return ForwardState{.a_poly = Laurent<Scalar>({1.0 / den}),
		                    .b_poly = Laurent<Scalar>({F / den}, inf)};
	}

	int const mid = (sup + inf) / 2;
	auto up_res = forward_transform_impl(gamma, inf, mid, offset);
	auto down_res = forward_transform_impl(gamma, mid, sup, offset);
	if (!up_res || !down_res) {
		return std::unexpected(NLFTError::MultiplyFailed);
	}
	auto& [a1, b1] = up_res.value();
	auto& [a2, b2] = down_res.value();

	auto a_poly_res = lift2((a1 * a2).transform_error(promote_error),
	                        (b1 * b2.conjugate()).transform_error(promote_error),
	                        [](auto&& t3, auto&& t4) {
														return (t3 - t4).transform_error(promote_error);
													});
	auto b_poly_res = lift2((a1 * b2).transform_error(promote_error),
	                        (b1 * a2.conjugate()).transform_error(promote_error),
	                        [](auto&& t3, auto&& t4) {
														return (t3 + t4).transform_error(promote_error);
													});
	if (!a_poly_res || !b_poly_res) {
		return std::unexpected(NLFTError::MultiplyFailed);
	}

	return ForwardState{.a_poly = a_poly_res.value(),
	                    .b_poly = b_poly_res.value()};
}

}  // namespace details

/**
 * @brief Inverse NLFT: recover reflection coefficients and auxiliaries.
 *
 * Validates input sizes and calls the internal recursion with `a.conjugate()`.
 * On success, returns the complete `gamma` sequence along with `(xi_n, eta_n)`.
 *
 * @tparam Scalar Complex scalar type.
 * @param a Laurent polynomial a(z) (offset arbitrary, must match b’s size).
 * @param b Laurent polynomial b(z) (same size as a).
 * @return InverseResult with `{gamma, xi_n, eta_n}` or an error.
 */
template <typename Scalar>
auto inverse_transform(Laurent<Scalar> const& a, Laurent<Scalar> const& b)
		-> InverseResult<Scalar> {
	// Preconditions
	if (a.size() != b.size()) {
		spdlog::error("Inverse NLTF: size mismatch a={} vs b={}.", a.size(),
		              b.size());
		return std::unexpected(NLFTError::SizeMismatch);
	}
	return details::inverse_transform_impl(a.conjugate(), b);
}

/**
 * @brief Forward NLFT: construct (a, b) from reflection coefficients.
 *
 * Applies the recursive constructor to the full gamma vector (optionally
 * shifted by `offset`) and truncates the resulting Laurent polynomials to a
 * canonical degree range compatible with the input size.
 *
 * @tparam Scalar Complex scalar type.
 * @param gamma  Reflection coefficients (length n+1 for degree n output).
 * @param offset Optional logical offset for the starting index.
 * @return ForwardResult with `{a(z), b(z)}` or an error.
 */
template <typename Scalar>
auto forward_transform(std::vector<Scalar> const& gamma, int offset = 0)
		-> ForwardResult<Scalar> {
	int const n = static_cast<int>(gamma.size()) - 1;
	auto res =
			details::forward_transform_impl(gamma, offset, offset + n + 1, offset);
	if (!res) {
		return std::unexpected(res.error());
	}
	auto& val = res.value();

	auto& [a, b] = val;
	if (n < 0) {
		return res.value();
	}

	return ForwardState<Scalar>{.a_poly = a.truncate(-n, 0),
	                            .b_poly = b.truncate(offset, offset + n)};
}

}  // namespace qsp_tools::nlft

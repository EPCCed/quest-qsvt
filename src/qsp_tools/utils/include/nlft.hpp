//
// Nonlinear Laurent Fourier Transform (NLFT) utilities for QSP/QSVT.
//
#pragma once

#include "config/eigen.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <new>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

#include "function_info.hpp"
#include "polynomial.hpp"

namespace qsp_tools::nlft {

using polynomial::Basis;
using polynomial::Laurent;
using polynomial::Polynomial;
using polynomial::schwarz_transform;

/**
 * @file nlft.hpp
 * @brief Forward and inverse nonlinear Fourier transforms between reflection
 *        coefficients and paired Laurent polynomials.
 *
 * The implementation follows the divide-and-conquer scattering recurrence
 * used by the QSP solver. Synchronous entry points use a sequenced executor;
 * executor-first entry points submit the same immutable, resource-admitted
 * graph to caller-owned HPX execution resources. Operational transform roots
 * accept `std::complex<float>`, `std::complex<double>`, and
 * `std::complex<long double>`, the scalar set implemented by both supported
 * Eigen FFT backends.
 */

/** @brief Error codes for NLFT operations. */
enum class Error : std::uint8_t {
	InvalidInput,
	MultiplyFailed,
	SizeMismatch,
	FftDomain,
	ResourceLimit,
};

/** @brief Forward transform output state holding Laurent polynomials a and b.
 */
template <complex_number Scalar>
struct ScatteringPair {
	Laurent<Scalar> a;
	Laurent<Scalar> b;
};

template <complex_number Scalar>
using ForwardResult = std::expected<ScatteringPair<Scalar>, Error>;

/**
 * @brief Inverse transform output with reflection coefficients and auxiliaries.
 *
 * `xi` and `eta` are the complete degree-n factors produced by the standalone
 * inverse transform.
 */
template <complex_number Scalar>
struct Factorization {
	std::vector<Scalar> reflection_coefficients;
	Laurent<Scalar> xi;
	Laurent<Scalar> eta;
};

template <complex_number Scalar>
using InverseResult = std::expected<Factorization<Scalar>, Error>;

/** @cond INTERNAL */
namespace details {

template <complex_number Scalar>
[[nodiscard]] auto finite_scalar(Scalar const& value) -> bool {
	using std::isfinite;
	return isfinite(std::real(value)) && isfinite(std::imag(value));
}

/** Return 1/sqrt(1+|value|^2) without overflowing |value|. */
template <complex_number Scalar>
[[nodiscard]] auto inverse_scattering_norm(Scalar const& value)
		-> std::optional<real_t<Scalar>> {
	using real_type = real_t<Scalar>;
	using std::abs;
	using std::isfinite;

	auto const real_magnitude = abs(std::real(value));
	auto const imaginary_magnitude = abs(std::imag(value));
	if (!isfinite(real_magnitude) || !isfinite(imaginary_magnitude)) {
		return std::nullopt;
	}
	auto const scale =
			std::max({real_type{1}, real_magnitude, imaginary_magnitude});
	auto const inverse_scale = real_type{1} / scale;
	auto const denominator = std::hypot(inverse_scale, real_magnitude / scale,
	                                    imaginary_magnitude / scale);
	auto const inverse_norm = inverse_scale / denominator;
	if (!isfinite(inverse_norm) || !(inverse_norm > real_type{0})) {
		return std::nullopt;
	}
	return inverse_norm;
}

template <complex_number Scalar>
[[nodiscard]] auto finite_polynomial(Laurent<Scalar> const& polynomial)
		-> bool {
	return polynomial.coeffs_dense().allFinite();
}

template <complex_number Scalar>
[[nodiscard]] auto finite_inverse_state(Factorization<Scalar> const& state)
		-> bool {
	return std::ranges::all_of(state.reflection_coefficients,
	                           finite_scalar<Scalar>) &&
	       finite_polynomial(state.xi) && finite_polynomial(state.eta);
}

/** Map polynomial-layer failures to the stable NLFT error vocabulary. */
[[nodiscard]] constexpr auto map_error(
		polynomial::PolynomialError const error) noexcept -> Error {
	switch (error) {
		case polynomial::PolynomialError::InvalidArgument:
		case polynomial::PolynomialError::InvalidBasisParameters:
		case polynomial::PolynomialError::IncompatibleBasisParameters:
		case polynomial::PolynomialError::ExponentRangeOverflow:
			return Error::InvalidInput;
		case polynomial::PolynomialError::SizeMismatch:
			return Error::SizeMismatch;
		case polynomial::PolynomialError::UnsupportedBasisConversion:
		case polynomial::PolynomialError::NotLaurent:
			return Error::FftDomain;
		case polynomial::PolynomialError::ResourceOverflow:
		case polynomial::PolynomialError::AllocationFailure:
			return Error::ResourceLimit;
	}
	return Error::MultiplyFailed;
}

/** Select the first typed failure in stable left-to-right dependency order. */
template <typename FirstResult, typename SecondResult>
[[nodiscard]] auto first_failure(FirstResult const& first,
                                 SecondResult const& second)
		-> std::optional<Error> {
	static_assert(std::is_same_v<typename FirstResult::error_type, Error> &&
	              std::is_same_v<typename SecondResult::error_type, Error>);
	if (!first) {
		return first.error();
	}
	if (!second) {
		return second.error();
	}
	return std::nullopt;
}

/** Translate allocation exceptions at an expected-returning public boundary. */
template <typename Operation>
[[nodiscard]] auto translate_resource_exceptions(Operation&& operation)
		-> decltype(std::invoke(std::forward<Operation>(operation))) {
	using result_type = decltype(std::invoke(std::forward<Operation>(operation)));
	static_assert(std::is_same_v<typename result_type::error_type, Error>);
	try {
		return std::invoke(std::forward<Operation>(operation));
	} catch (std::bad_alloc const&) {
		return std::unexpected(Error::ResourceLimit);
	} catch (std::length_error const&) {
		return std::unexpected(Error::ResourceLimit);
	}
}

}  // namespace details
/** @endcond */

}  // namespace qsp_tools::nlft

#include "detail/nlft_graph.hpp"

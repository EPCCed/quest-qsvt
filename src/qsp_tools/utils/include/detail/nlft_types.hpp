#pragma once

#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <vector>

#include "function_info.hpp"
#include "polynomial/core.hpp"

namespace qsp_tools::nlft {

/** @brief Error codes for NLFT operations. */
enum class Error : std::uint8_t {
	InvalidInput,
	MultiplyFailed,
	SizeMismatch,
	FftDomain,
	ResourceLimit,
};

/** Deterministic logical-work and known-resident limits for one NLFT graph. */
struct Options final {
	std::size_t max_work{std::numeric_limits<std::size_t>::max()};
	std::size_t max_resident_bytes{std::numeric_limits<std::size_t>::max()};
};

/** @brief Forward transform output state holding Laurent polynomials a and b.
 */
template <complex_number Scalar>
struct ScatteringPair {
	polynomial::Polynomial<Scalar, polynomial::Basis::Laurent> a;
	polynomial::Polynomial<Scalar, polynomial::Basis::Laurent> b;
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
	polynomial::Polynomial<Scalar, polynomial::Basis::Laurent> xi;
	polynomial::Polynomial<Scalar, polynomial::Basis::Laurent> eta;
};

template <complex_number Scalar>
using InverseResult = std::expected<Factorization<Scalar>, Error>;

}  // namespace qsp_tools::nlft

#pragma once

#include "interval_derivative.hpp"

#include <cstdint>

namespace qsp_tools::critical_point {

/**
 * @brief Error codes signaled by critical point routines.
 *
 * Valid resource exhaustion is represented by a partial isolation report, not
 * by an error. Callback failures retain their supplied numerical or derivative
 * provenance; interval-rounding failures remain distinct from broken internal
 * arithmetic invariants.
 */
enum struct CriticalPointError : std::uint8_t {
	InvalidDomain,
	InvalidConfiguration,
	NumericalInstability,
	DerivativeUndefined,
	CallbackFailure,
	DirectedRoundingFailure,
	IntervalArithmeticFailure,
	ArithmeticInvariantFailure
};

/**
 * @brief Evidence-bearing classification of a certified stationary enclosure.
 */
enum struct CriticalPointType : std::uint8_t {
	LocalMinimum,
	LocalMaximum,
	StationaryInflection,
	Undetermined
};
}  // namespace qsp_tools::critical_point

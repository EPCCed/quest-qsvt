//
// Created by Erich Essmann on 03/07/2025.
//

#include "golden_search.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string_view>
#include "function_info.hpp"

namespace qsp_tools::golden_search {

// Helper function to format error messages
[[nodiscard]] constexpr auto error_message(GoldenSearchError error) noexcept
		-> std::string_view {
	switch (error) {
		case GoldenSearchError::InvalidConfiguration:
			return "Invalid golden-search configuration";
		case GoldenSearchError::InvalidInterval:
			return "Invalid search interval: bounds too close or inverted";
		case GoldenSearchError::MaxIterationsExceeded:
			return "Maximum iterations exceeded without convergence";
		case GoldenSearchError::FunctionEvaluationError:
			return "Function evaluation failed";
		case GoldenSearchError::NonFiniteObjective:
			return "Objective evaluation returned a non-finite value";
		case GoldenSearchError::NumericalInstability:
			return "Numerical instability detected";
		default:
			return "Unknown error";
	}
}

// Utility function for robust comparison
template <floating_point T>
[[nodiscard]] constexpr auto approximately_equal(
		T a,
		T b,
		T tolerance = std::numeric_limits<T>::epsilon()) noexcept -> bool {
	return std::abs(a - b) <= tolerance * std::max(std::abs(a), std::abs(b));
}

// Function to validate search bounds
template <floating_point T>
[[nodiscard]] auto validate_bounds(T lower, T upper, T tolerance) noexcept
		-> bool {
	return std::isfinite(lower) && std::isfinite(upper) &&
	       std::abs(upper - lower) > tolerance;
}

}  // namespace qsp_tools::golden_search

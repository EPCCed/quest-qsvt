#pragma once
#include <cmath>
#include "native_contract.hpp"

namespace test::approximation_bench {
// The manifest expresses a rational intention; native construction subtracts
// and divides its binary64 inputs. This equality identifies that actual scale,
// not an error bound for parameter conversion or coefficient rounding.
[[nodiscard]] inline auto normalization_consistent(
		Request const& request) noexcept -> bool {
	if (!std::isfinite(request.normalization) || request.normalization <= 0 ||
	    !std::isfinite(request.strict_slack) || request.strict_slack < 0 ||
	    request.strict_slack >= 1 || !std::isfinite(request.output_scale) ||
	    request.output_scale <= 0)
		return false;
	auto const scale = (1.0 - request.strict_slack) / request.normalization;
	return std::isfinite(scale) && scale > 0 && request.output_scale == scale;
}
}  // namespace test::approximation_bench

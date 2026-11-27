#pragma once
#include <cfenv>
#include <cmath>
#include "native_contract.hpp"

namespace test::approximation_bench {
// Own only synchronous numerical work; restore before awaiting executor work.
class NativeNearestRounding final {
 public:
	NativeNearestRounding() noexcept
			: original_{std::fegetround()},
				active_{original_ != -1 && std::fesetround(FE_TONEAREST) == 0} {}
	~NativeNearestRounding() noexcept {
		if (active_)
			static_cast<void>(std::fesetround(original_));
	}
	NativeNearestRounding(NativeNearestRounding const&) = delete;
	auto operator=(NativeNearestRounding const&)
			-> NativeNearestRounding& = delete;
	[[nodiscard]] auto admitted() const noexcept -> bool { return active_; }
	[[nodiscard]] auto restore() noexcept -> bool {
		if (active_ && std::fesetround(original_) != 0)
			return false;
		active_ = false;
		return true;
	}

 private:
	int original_{};
	bool active_{};
};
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
	auto rounding = NativeNearestRounding{};
	if (!rounding.admitted())
		return false;
	auto const scale = (1.0 - request.strict_slack) / request.normalization;
	auto const consistent =
			std::isfinite(scale) && scale > 0 && request.output_scale == scale;
	return rounding.restore() && consistent;
}
}  // namespace test::approximation_bench

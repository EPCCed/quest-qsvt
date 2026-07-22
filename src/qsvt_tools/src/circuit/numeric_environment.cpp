#include "numeric_environment.hpp"

#include <cfenv>
#include <cfloat>
#include <cstdint>
#include <limits>
#include <utility>

#if defined(__SSE__)
#include <xmmintrin.h>
#endif

#if defined(__FAST_MATH__)
#error "numeric proofs require fast-math to be disabled"
#endif

#pragma STDC FP_CONTRACT OFF

namespace qsvt_tools::circuit {
namespace {

constexpr auto proof_model_version = std::uint32_t{1};

auto relevant_control_state() noexcept -> std::pair<bool, std::uint64_t> {
#if defined(__SSE__)
	constexpr auto mask = std::uint64_t{(1U << 15U) | (1U << 6U)};
	return {true, static_cast<std::uint64_t>(_mm_getcsr()) & mask};
#elif defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
	constexpr auto mask = std::uint64_t{1U << 24U};
	std::uint64_t fpcr{};
	__asm__ volatile("mrs %0, fpcr" : "=r"(fpcr));
	return {true, fpcr & mask};
#else
	return {false, 0U};
#endif
}

auto gradual_underflow_probe() noexcept -> bool {
	auto const volatile smallest = std::numeric_limits<double>::denorm_min();
	auto const volatile one = 1.0;
	auto const volatile observed = smallest * one;
	return observed == smallest && observed != 0.0;
}

}  // namespace

auto numeric_environment_control_mask() noexcept -> std::uint64_t {
#if defined(__SSE__)
	return std::uint64_t{(1U << 15U) | (1U << 6U)};
#elif defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
	return std::uint64_t{1U << 24U};
#else
	return 0U;
#endif
}

auto observe_numeric_environment() noexcept -> NumericEnvironmentObservation {
	auto const [observable, bits] = relevant_control_state();
	return NumericEnvironmentObservation{
			.rounding_mode = std::fegetround(),
			.gradual_underflow = gradual_underflow_probe(),
			.control_state_observable = observable,
			.relevant_fp_control_bits = bits,
	};
}

auto classify_numeric_environment(
		NumericEnvironmentObservation const& observation) noexcept
		-> std::expected<NumericEnvironmentFingerprint, NumericEnvironmentIssue> {
	if constexpr (!(std::numeric_limits<double>::is_iec559 &&
	                std::numeric_limits<double>::radix == 2 &&
	                std::numeric_limits<double>::digits == 53 &&
	                std::numeric_limits<double>::max_exponent == 1024 &&
	                std::numeric_limits<double>::min_exponent == -1021)) {
		return std::unexpected{NumericEnvironmentIssue::unsupported_binary64};
	}
	if constexpr (FLT_EVAL_METHOD != 0) {
		return std::unexpected{
				NumericEnvironmentIssue::unsupported_evaluation_method};
	}
	if (observation.rounding_mode != FE_TONEAREST) {
		return std::unexpected{NumericEnvironmentIssue::unsupported_rounding};
	}
	if (!observation.control_state_observable ||
	    observation.relevant_fp_control_bits != 0U) {
		return std::unexpected{NumericEnvironmentIssue::unsupported_control_state};
	}
	if (!observation.gradual_underflow) {
		return std::unexpected{NumericEnvironmentIssue::unsupported_subnormals};
	}
	return NumericEnvironmentFingerprint{
			.proof_model_version = proof_model_version,
			.rounding_mode = observation.rounding_mode,
			.gradual_underflow = observation.gradual_underflow,
			.relevant_fp_control_bits = observation.relevant_fp_control_bits,
	};
}

auto capture_numeric_environment() noexcept
		-> std::expected<NumericEnvironmentFingerprint, NumericEnvironmentIssue> {
	return classify_numeric_environment(observe_numeric_environment());
}

}  // namespace qsvt_tools::circuit

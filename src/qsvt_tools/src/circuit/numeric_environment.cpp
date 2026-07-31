#include "numeric_environment.hpp"

#include <bit>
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

#if defined(__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__ != 0
#error "numeric proofs require finite-math-only to be disabled"
#endif

#pragma STDC FP_CONTRACT OFF

namespace qsvt_tools::circuit {
namespace {

constexpr auto proof_model_version = std::uint32_t{1};

auto relevant_control_state() noexcept -> std::pair<bool, std::uint64_t> {
#if defined(__SSE__)
	constexpr auto unsupported_modes = std::uint64_t{(1U << 15U) | (1U << 6U)};
	constexpr auto exception_masks = std::uint64_t{0x3fU << 7U};
	constexpr auto rounding_control = std::uint64_t{3U << 13U};
	auto const control = static_cast<std::uint64_t>(_mm_getcsr());
	return {true, (control & (unsupported_modes | rounding_control)) |
	                  (~control & exception_masks)};
#elif defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
	constexpr auto mask =
			std::uint64_t{(1U << 24U) | (0x1fU << 8U) | (1U << 15U)};
	std::uint64_t fpcr{};
	__asm__ volatile("mrs %0, fpcr" : "=r"(fpcr) : : "memory");
	return {true, fpcr & mask};
#else
	return {false, 0U};
#endif
}

auto gradual_underflow_probe() noexcept -> bool {
#if defined(__SSE__)
	auto const saved_control_and_status = _mm_getcsr();
#elif defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
	std::uint64_t saved_control{};
	std::uint64_t saved_status{};
	__asm__ volatile("mrs %0, fpcr" : "=r"(saved_control) : : "memory");
	__asm__ volatile("mrs %0, fpsr" : "=r"(saved_status) : : "memory");
#endif
	auto const volatile smallest = std::numeric_limits<double>::denorm_min();
	auto const volatile scale = 1.5;
	auto const volatile observed = smallest * scale;
	auto const observed_bits =
			std::bit_cast<std::uint64_t>(static_cast<double>(observed));
	auto const gradual = observed_bits != 0U;
#if defined(__SSE__)
	_mm_setcsr(saved_control_and_status);
#elif defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
	__asm__ volatile("msr fpsr, %0" : : "r"(saved_status) : "memory");
	__asm__ volatile("msr fpcr, %0" : : "r"(saved_control) : "memory");
	__asm__ volatile("isb" : : : "memory");
#endif
	return gradual;
}

}  // namespace

auto numeric_environment_control_mask() noexcept -> std::uint64_t {
#if defined(__SSE__)
	return std::uint64_t{(1U << 15U) | (1U << 6U) | (3U << 13U)};
#elif defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
	return std::uint64_t{(1U << 24U) | (0x1fU << 8U) | (1U << 15U)};
#else
	return 0U;
#endif
}

auto observe_numeric_environment() noexcept -> NumericEnvironmentObservation {
	auto const [observable, bits] = relevant_control_state();
	return NumericEnvironmentObservation{
			.rounding_mode = std::fegetround(),
			.gradual_underflow =
					observable && bits == 0U && gradual_underflow_probe(),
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
	if (!observation.control_state_observable ||
	    observation.relevant_fp_control_bits != 0U) {
		return std::unexpected{NumericEnvironmentIssue::unsupported_control_state};
	}
	if (observation.rounding_mode != FE_TONEAREST) {
		return std::unexpected{NumericEnvironmentIssue::unsupported_rounding};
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

#include "numeric_bounds.hpp"

#include <algorithm>
#include <bit>
#include <boost/multiprecision/cpp_int.hpp>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <utility>

#if defined(__FAST_MATH__)
#error "numeric proofs require fast-math to be disabled"
#endif

#if defined(__FINITE_MATH_ONLY__) && __FINITE_MATH_ONLY__ != 0
#error "numeric proofs require finite-math-only to be disabled"
#endif

#if FLT_EVAL_METHOD != 0
#error "numeric proofs require FLT_EVAL_METHOD == 0"
#endif

#pragma STDC FP_CONTRACT OFF

namespace qsvt_tools::circuit {
namespace {

static_assert(std::numeric_limits<double>::is_iec559);
static_assert(std::numeric_limits<double>::radix == 2);
static_assert(std::numeric_limits<double>::digits == 53);
static_assert(std::numeric_limits<double>::max_exponent == 1024);
static_assert(std::numeric_limits<double>::min_exponent == -1021);

constexpr auto positive_infinity = std::numeric_limits<double>::infinity();
constexpr auto negative_infinity = -positive_infinity;
constexpr auto maximum_finite_bits = std::uint64_t{0x7fefffffffffffff};

auto directed(double value, double direction) noexcept -> NumericBound {
	if (!std::isfinite(value)) {
		return std::unexpected{NumericBoundIssue::nonfinite_result};
	}
	return std::nextafter(value, direction);
}

auto finite_binary(double left, double right) noexcept -> bool {
	return std::isfinite(left) && std::isfinite(right);
}

auto divide_up(double numerator, double denominator) noexcept -> NumericBound {
	if (!finite_binary(numerator, denominator) || denominator <= 0.0) {
		return std::unexpected{NumericBoundIssue::invalid_input};
	}
	return directed(numerator / denominator, positive_infinity);
}

auto exact_components(double value)
		-> std::pair<boost::multiprecision::cpp_int, int> {
	auto const bits = std::bit_cast<std::uint64_t>(value);
	auto const exponent = static_cast<int>((bits >> 52U) & 0x7ffU);
	auto const fraction = bits & ((std::uint64_t{1} << 52U) - 1U);
	if (exponent == 0) {
		return {boost::multiprecision::cpp_int{fraction}, -1074};
	}
	return {boost::multiprecision::cpp_int{(std::uint64_t{1} << 52U) | fraction},
	        exponent - 1023 - 52};
}

struct ExactDyadic final {
	boost::multiprecision::cpp_int significand{};
	int exponent{};
};

auto signed_exact_components(double value) -> ExactDyadic {
	auto [significand, exponent] = exact_components(std::abs(value));
	if (std::signbit(value)) {
		significand = -significand;
	}
	return {.significand = std::move(significand), .exponent = exponent};
}

auto compare_exact(ExactDyadic left, ExactDyadic right) -> int {
	auto const common_exponent = std::min(left.exponent, right.exponent);
	left.significand <<= left.exponent - common_exponent;
	right.significand <<= right.exponent - common_exponent;
	return left.significand < right.significand
	           ? -1
	           : (left.significand > right.significand ? 1 : 0);
}

auto exact_add(double left, double right) -> ExactDyadic {
	auto exact_left = signed_exact_components(left);
	auto exact_right = signed_exact_components(right);
	auto const common_exponent =
			std::min(exact_left.exponent, exact_right.exponent);
	exact_left.significand <<= exact_left.exponent - common_exponent;
	exact_right.significand <<= exact_right.exponent - common_exponent;
	return {.significand = exact_left.significand + exact_right.significand,
	        .exponent = common_exponent};
}

auto exact_multiply(double left, double right) -> ExactDyadic {
	auto exact_left = signed_exact_components(left);
	auto exact_right = signed_exact_components(right);
	return {.significand = exact_left.significand * exact_right.significand,
	        .exponent = exact_left.exponent + exact_right.exponent};
}

auto directed_exact(double rounded, ExactDyadic exact, bool upward)
		-> NumericBound {
	if (!std::isfinite(rounded)) {
		return std::unexpected{NumericBoundIssue::nonfinite_result};
	}
	auto const comparison =
			compare_exact(signed_exact_components(rounded), std::move(exact));
	if ((upward && comparison < 0) || (!upward && comparison > 0)) {
		return std::nextafter(rounded,
		                      upward ? positive_infinity : negative_infinity);
	}
	return rounded;
}

auto compare_exact_square(double candidate, double radicand) -> int {
	auto [candidate_significand, candidate_exponent] =
			exact_components(candidate);
	auto [radicand_significand, radicand_exponent] = exact_components(radicand);
	auto squared = boost::multiprecision::cpp_int{candidate_significand *
	                                              candidate_significand};
	auto squared_exponent = 2 * candidate_exponent;
	if (squared_exponent < radicand_exponent) {
		radicand_significand <<= radicand_exponent - squared_exponent;
	} else if (radicand_exponent < squared_exponent) {
		squared <<= squared_exponent - radicand_exponent;
	}
	return squared < radicand_significand
	           ? -1
	           : (squared > radicand_significand ? 1 : 0);
}

auto exact_size(std::size_t value) -> boost::multiprecision::cpp_int {
	return boost::multiprecision::cpp_int{value};
}

auto exact_double_integer(double value) -> boost::multiprecision::cpp_int {
	auto [significand, exponent] = exact_components(value);
	if (exponent >= 0) {
		return significand << exponent;
	}
	return significand >> -exponent;
}

struct SqrtBracket final {
	double down{};
	double up{};
};

auto binary_search_sqrt_bracket(double value) -> SqrtBracket {
	auto lower = std::uint64_t{0};
	auto upper = maximum_finite_bits;
	auto result = std::uint64_t{0};
	while (lower <= upper) {
		auto const midpoint = lower + ((upper - lower) / 2U);
		auto const candidate = std::bit_cast<double>(midpoint);
		if (compare_exact_square(candidate, value) <= 0) {
			result = midpoint;
			lower = midpoint + 1U;
		} else {
			if (midpoint == 0U) {
				break;
			}
			upper = midpoint - 1U;
		}
	}
	auto const down = std::bit_cast<double>(result);
	return {.down = down,
	        .up = compare_exact_square(down, value) == 0
	                      ? down
	                      : std::nextafter(down, positive_infinity)};
}

auto sqrt_bracket_from_candidate(double value,
                                 double candidate,
                                 testing::DirectedSqrtWork* work)
		-> std::expected<SqrtBracket, NumericBoundIssue> {
	if (!std::isfinite(value) || value < 0.0) {
		return std::unexpected{NumericBoundIssue::invalid_input};
	}
	if (work != nullptr) {
		++work->calls;
	}
	if (value == 0.0) {
		return SqrtBracket{};
	}

	if (std::isfinite(candidate) && candidate >= 0.0) {
		auto const comparison = compare_exact_square(candidate, value);
		if (comparison == 0) {
			return SqrtBracket{.down = candidate, .up = candidate};
		}
		if (comparison < 0) {
			auto const adjacent = std::nextafter(candidate, positive_infinity);
			if (std::isfinite(adjacent)) {
				auto const adjacent_comparison =
						compare_exact_square(adjacent, value);
				if (adjacent_comparison == 0) {
					return SqrtBracket{.down = adjacent, .up = adjacent};
				}
				if (adjacent_comparison > 0) {
					return SqrtBracket{.down = candidate, .up = adjacent};
				}
			}
		} else {
			auto const adjacent = std::nextafter(candidate, 0.0);
			auto const adjacent_comparison = compare_exact_square(adjacent, value);
			if (adjacent_comparison == 0) {
				return SqrtBracket{.down = adjacent, .up = adjacent};
			}
			if (adjacent_comparison < 0) {
				return SqrtBracket{.down = adjacent, .up = candidate};
			}
		}
	}

	if (work != nullptr) {
		++work->binary_search_fallbacks;
	}
	return binary_search_sqrt_bracket(value);
}

auto sqrt_bracket(double value, testing::DirectedSqrtWork* work)
		-> std::expected<SqrtBracket, NumericBoundIssue> {
	if (!std::isfinite(value) || value < 0.0) {
		return std::unexpected{NumericBoundIssue::invalid_input};
	}
	return sqrt_bracket_from_candidate(value, std::sqrt(value), work);
}

}  // namespace

auto add_up(double left, double right) -> NumericBound {
	if (!finite_binary(left, right)) {
		return std::unexpected{NumericBoundIssue::invalid_input};
	}
	return directed_exact(left + right, exact_add(left, right), true);
}

auto add_down(double left, double right) -> NumericBound {
	if (!finite_binary(left, right)) {
		return std::unexpected{NumericBoundIssue::invalid_input};
	}
	return directed_exact(left + right, exact_add(left, right), false);
}

auto sub_up(double left, double right) -> NumericBound {
	if (!finite_binary(left, right)) {
		return std::unexpected{NumericBoundIssue::invalid_input};
	}
	return directed_exact(left - right, exact_add(left, -right), true);
}

auto sub_down(double left, double right) -> NumericBound {
	if (!finite_binary(left, right)) {
		return std::unexpected{NumericBoundIssue::invalid_input};
	}
	return directed_exact(left - right, exact_add(left, -right), false);
}

auto mul_up(double left, double right) -> NumericBound {
	if (!finite_binary(left, right)) {
		return std::unexpected{NumericBoundIssue::invalid_input};
	}
	return directed_exact(left * right, exact_multiply(left, right), true);
}

auto mul_down(double left, double right) -> NumericBound {
	if (!finite_binary(left, right)) {
		return std::unexpected{NumericBoundIssue::invalid_input};
	}
	return directed_exact(left * right, exact_multiply(left, right), false);
}

auto square_up(double value) -> NumericBound {
	if (!std::isfinite(value)) {
		return std::unexpected{NumericBoundIssue::invalid_input};
	}
	return directed_exact(value * value, exact_multiply(value, value), true);
}

auto square_down(double value) -> NumericBound {
	if (!std::isfinite(value)) {
		return std::unexpected{NumericBoundIssue::invalid_input};
	}
	auto result =
			directed_exact(value * value, exact_multiply(value, value), false);
	if (result && *result < 0.0) {
		return 0.0;
	}
	return result;
}

auto size_to_up(std::size_t value) -> NumericBound {
	auto converted = static_cast<double>(value);
	if (!std::isfinite(converted)) {
		return std::unexpected{NumericBoundIssue::proof_model_range};
	}
	auto const comparison =
			exact_double_integer(converted).compare(exact_size(value));
	if (comparison < 0) {
		converted = std::nextafter(converted, positive_infinity);
	}
	return converted;
}

auto size_to_down(std::size_t value) -> NumericBound {
	auto converted = static_cast<double>(value);
	if (!std::isfinite(converted)) {
		return std::unexpected{NumericBoundIssue::proof_model_range};
	}
	auto const comparison =
			exact_double_integer(converted).compare(exact_size(value));
	if (comparison > 0) {
		converted = std::nextafter(converted, negative_infinity);
	}
	return converted;
}

auto sqrt_down(double value) -> NumericBound {
	auto const bracket = sqrt_bracket(value, nullptr);
	return bracket ? NumericBound{bracket->down}
	               : NumericBound{std::unexpected{bracket.error()}};
}

auto sqrt_up(double value) -> NumericBound {
	auto const bracket = sqrt_bracket(value, nullptr);
	return bracket ? NumericBound{bracket->up}
	               : NumericBound{std::unexpected{bracket.error()}};
}

auto testing::sqrt_down_with_work(double value, DirectedSqrtWork& work)
		-> NumericBound {
	auto const bracket = sqrt_bracket(value, &work);
	return bracket ? NumericBound{bracket->down}
	               : NumericBound{std::unexpected{bracket.error()}};
}

auto testing::sqrt_up_with_work(double value, DirectedSqrtWork& work)
		-> NumericBound {
	auto const bracket = sqrt_bracket(value, &work);
	return bracket ? NumericBound{bracket->up}
	               : NumericBound{std::unexpected{bracket.error()}};
}

auto testing::sqrt_down_with_candidate(double value,
                                       double candidate,
                                       DirectedSqrtWork& work) -> NumericBound {
	auto const bracket = sqrt_bracket_from_candidate(value, candidate, &work);
	return bracket ? NumericBound{bracket->down}
	               : NumericBound{std::unexpected{bracket.error()}};
}

auto testing::sqrt_up_with_candidate(double value,
                                     double candidate,
                                     DirectedSqrtWork& work) -> NumericBound {
	auto const bracket = sqrt_bracket_from_candidate(value, candidate, &work);
	return bracket ? NumericBound{bracket->up}
	               : NumericBound{std::unexpected{bracket.error()}};
}

auto gamma_up(std::size_t operations) -> NumericBound {
	if (operations == 0U) {
		return 0.0;
	}
	auto const operation_count = size_to_up(operations);
	if (!operation_count) {
		return std::unexpected{operation_count.error()};
	}
	constexpr auto unit_roundoff = std::numeric_limits<double>::epsilon() / 2.0;
	auto const scaled = mul_up(*operation_count, unit_roundoff);
	if (!scaled || *scaled >= 1.0) {
		return std::unexpected{NumericBoundIssue::proof_model_range};
	}
	auto const denominator = sub_down(1.0, *scaled);
	if (!denominator || *denominator <= 0.0) {
		return std::unexpected{NumericBoundIssue::proof_model_range};
	}
	return divide_up(*scaled, *denominator);
}

auto accumulation_up(std::size_t operations, double magnitude_bound)
		-> NumericBound {
	if (!std::isfinite(magnitude_bound) || magnitude_bound < 0.0) {
		return std::unexpected{NumericBoundIssue::invalid_input};
	}
	if (operations == 0U) {
		return 0.0;
	}
	auto const operation_count = size_to_up(operations);
	auto const gamma = gamma_up(operations);
	if (!operation_count || !gamma) {
		return std::unexpected{NumericBoundIssue::proof_model_range};
	}
	constexpr auto minimum_subnormal = std::numeric_limits<double>::denorm_min();
	auto const scaled =
			mul_up(*operation_count, std::numeric_limits<double>::epsilon() / 2.0);
	if (!scaled || *scaled >= 1.0) {
		return std::unexpected{NumericBoundIssue::proof_model_range};
	}
	auto const denominator = sub_down(1.0, *scaled);
	auto const numerator = mul_up(*operation_count, minimum_subnormal);
	if (!denominator || !numerator || *denominator <= 0.0) {
		return std::unexpected{NumericBoundIssue::proof_model_range};
	}
	auto const absolute = divide_up(*numerator, *denominator);
	auto const relative = mul_up(*gamma, magnitude_bound);
	if (!absolute || !relative) {
		return std::unexpected{NumericBoundIssue::nonfinite_result};
	}
	return add_up(*relative, *absolute);
}

}  // namespace qsvt_tools::circuit

#pragma once

#include "rationals.hpp"

namespace quest_qsvt::intervals::detail {

template <class DigitValue>
[[nodiscard]] inline auto compare_positive_scaled_digits(
		normalized_scaled_digits const& lhs,
		normalized_scaled_digits const& rhs,
		DigitValue digit_value) -> int {
	if (lhs.digits.empty() && rhs.digits.empty()) {
		return 0;
	}
	if (lhs.digits.empty()) {
		return -1;
	}
	if (rhs.digits.empty()) {
		return 1;
	}

	auto const lhs_top =
			lhs.scale + static_cast<long long>(lhs.digits.size()) - 1LL;
	auto const rhs_top =
			rhs.scale + static_cast<long long>(rhs.digits.size()) - 1LL;
	if (lhs_top != rhs_top) {
		return lhs_top < rhs_top ? -1 : 1;
	}

	auto lhs_index = std::size_t{0};
	auto rhs_index = std::size_t{0};
	while (lhs_index < lhs.digits.size() || rhs_index < rhs.digits.size()) {
		auto const lhs_position = lhs_index < lhs.digits.size()
		                              ? lhs_top - static_cast<long long>(lhs_index)
		                              : std::numeric_limits<long long>::min();
		auto const rhs_position = rhs_index < rhs.digits.size()
		                              ? rhs_top - static_cast<long long>(rhs_index)
		                              : std::numeric_limits<long long>::min();
		auto const position =
				lhs_position < rhs_position ? rhs_position : lhs_position;
		auto const lhs_digit = lhs_position == position
		                           ? digit_value(lhs.digits[lhs_index])
		                           : std::uint64_t{0};
		auto const rhs_digit = rhs_position == position
		                           ? digit_value(rhs.digits[rhs_index])
		                           : std::uint64_t{0};
		if (lhs_digit != rhs_digit) {
			return lhs_digit < rhs_digit ? -1 : 1;
		}
		if (lhs_position == position) {
			++lhs_index;
		}
		if (rhs_position == position) {
			++rhs_index;
		}
	}

	return 0;
}

[[nodiscard]] inline auto compare_normalized_scaled_digits(
		normalized_scaled_digits const& lhs,
		normalized_scaled_digits const& rhs,
		auto digit_value) -> int {
	if (lhs.digits.empty() && rhs.digits.empty()) {
		return 0;
	}
	if (lhs.negative != rhs.negative) {
		return lhs.negative ? -1 : 1;
	}

	auto const magnitude_order =
			compare_positive_scaled_digits(lhs, rhs, digit_value);
	return lhs.negative ? -magnitude_order : magnitude_order;
}

[[nodiscard]] inline auto compare_normalized_decimal_order(std::string_view lhs,
                                                           std::string_view rhs)
		-> std::optional<int> {
	auto const lhs_decimal = parse_normalized_decimal(lhs);
	auto const rhs_decimal = parse_normalized_decimal(rhs);
	if (!lhs_decimal || !rhs_decimal) {
		return std::nullopt;
	}
	return compare_normalized_scaled_digits(
			*lhs_decimal, *rhs_decimal,
			[](char const digit) { return decimal_digit_value(digit); });
}

[[nodiscard]] inline auto compare_hex_order(std::string_view lhs,
                                            std::string_view rhs)
		-> std::optional<int> {
	auto const lhs_hexadecimal = parse_normalized_hexadecimal(lhs);
	auto const rhs_hexadecimal = parse_normalized_hexadecimal(rhs);
	if (!lhs_hexadecimal || !rhs_hexadecimal) {
		return std::nullopt;
	}
	return compare_normalized_scaled_digits(
			*lhs_hexadecimal, *rhs_hexadecimal, [](char const digit) {
				return digit == '0' ? std::uint64_t{0} : std::uint64_t{1};
			});
}

[[nodiscard]] inline auto decimal_binary_log_bounds(
		normalized_scaled_digits const& value) -> binary_log_bounds {
	auto prefix_digits = value.digits.size();
	if (prefix_digits > max_log_prefix_digits) {
		prefix_digits = max_log_prefix_digits;
	}
	auto const prefix =
			parse_uint64(std::string_view{value.digits}.substr(0U, prefix_digits));
	if (!prefix) {
		auto const scale = static_cast<long double>(value.scale);
		auto const digits = static_cast<long double>(value.digits.size());
		return binary_log_bounds{
				(scale + digits - 1.0L) * log2_of_ten,
				(scale + digits) * log2_of_ten,
		};
	}

	auto const omitted_digits =
			static_cast<long double>(value.digits.size() - prefix_digits);
	auto const scaled_digits =
			(static_cast<long double>(value.scale) + omitted_digits) * log2_of_ten;
	auto const lower =
			std::log2(static_cast<long double>(*prefix)) + scaled_digits;
	if (prefix_digits == value.digits.size()) {
		return binary_log_bounds{lower, lower};
	}
	return binary_log_bounds{
			lower,
			std::log2(static_cast<long double>(*prefix + 1U)) + scaled_digits,
	};
}

[[nodiscard]] inline auto hexadecimal_binary_log_bounds(
		normalized_scaled_digits const& value) -> binary_log_bounds {
	auto prefix_bits = value.digits.size();
	if (prefix_bits > max_log_prefix_bits) {
		prefix_bits = max_log_prefix_bits;
	}

	auto prefix = std::uint64_t{0};
	for (auto const bit :
	     std::string_view{value.digits}.substr(0U, prefix_bits)) {
		prefix <<= 1U;
		if (bit == '1') {
			prefix |= 1U;
		}
	}

	auto const omitted_bits =
			static_cast<long double>(value.digits.size() - prefix_bits);
	auto const scaled_bits = static_cast<long double>(value.scale) + omitted_bits;
	auto const lower = std::log2(static_cast<long double>(prefix)) + scaled_bits;
	if (prefix_bits == value.digits.size()) {
		return binary_log_bounds{lower, lower};
	}
	return binary_log_bounds{
			lower,
			std::log2(static_cast<long double>(prefix + 1U)) + scaled_bits,
	};
}

[[nodiscard]] inline auto compare_binary_log_bounds(binary_log_bounds lhs,
                                                    binary_log_bounds rhs)
		-> std::optional<int> {
	auto const largest =
			std::fmax(std::fmax(std::fabs(lhs.lower), std::fabs(lhs.upper)),
	              std::fmax(std::fabs(rhs.lower), std::fabs(rhs.upper)));
	auto const margin =
			1024.0L * std::numeric_limits<long double>::epsilon() * (largest + 1.0L);
	if (lhs.lower > rhs.upper + margin) {
		return 1;
	}
	if (lhs.upper + margin < rhs.lower) {
		return -1;
	}
	return std::nullopt;
}

[[nodiscard]] inline auto compare_mixed_magnitudes(
		normalized_scaled_digits const& decimal,
		normalized_scaled_digits const& hexadecimal) -> std::optional<int> {
	if (decimal.digits.empty() && hexadecimal.digits.empty()) {
		return 0;
	}
	if (decimal.digits.empty()) {
		return -1;
	}
	if (hexadecimal.digits.empty()) {
		return 1;
	}
	return compare_binary_log_bounds(decimal_binary_log_bounds(decimal),
	                                 hexadecimal_binary_log_bounds(hexadecimal));
}

[[nodiscard]] inline auto compare_normalized_mixed_order(std::string_view lhs,
                                                         std::string_view rhs)
		-> std::optional<int> {
	if (auto const lhs_decimal = parse_normalized_decimal(lhs)) {
		if (auto const rhs_hexadecimal = parse_normalized_hexadecimal(rhs)) {
			if (lhs_decimal->negative != rhs_hexadecimal->negative) {
				return lhs_decimal->negative ? -1 : 1;
			}
			auto const magnitude_order =
					compare_mixed_magnitudes(*lhs_decimal, *rhs_hexadecimal);
			if (!magnitude_order) {
				return std::nullopt;
			}
			return lhs_decimal->negative ? -*magnitude_order : *magnitude_order;
		}
	}
	if (auto const lhs_hexadecimal = parse_normalized_hexadecimal(lhs)) {
		if (auto const rhs_decimal = parse_normalized_decimal(rhs)) {
			if (lhs_hexadecimal->negative != rhs_decimal->negative) {
				return lhs_hexadecimal->negative ? -1 : 1;
			}
			auto const magnitude_order =
					compare_mixed_magnitudes(*rhs_decimal, *lhs_hexadecimal);
			if (!magnitude_order) {
				return std::nullopt;
			}
			auto const lhs_order = -*magnitude_order;
			return lhs_hexadecimal->negative ? -lhs_order : lhs_order;
		}
	}
	return std::nullopt;
}

[[nodiscard]] inline auto compare_finite_token_order(std::string_view lhs,
                                                     std::string_view rhs)
		-> std::optional<int> {
	auto const lhs_rational = parse_finite_rational(lhs);
	auto const rhs_rational = parse_finite_rational(rhs);
	if (lhs_rational && rhs_rational) {
		return compare_exact_rationals(*lhs_rational, *rhs_rational);
	}

	auto const lhs_sign = finite_token_sign(lhs);
	auto const rhs_sign = finite_token_sign(rhs);
	if (lhs_sign && rhs_sign && *lhs_sign != *rhs_sign) {
		return *lhs_sign < *rhs_sign ? -1 : 1;
	}
	if (auto const decimal_order = compare_normalized_decimal_order(lhs, rhs)) {
		return decimal_order;
	}
	if (auto const hexadecimal_order = compare_hex_order(lhs, rhs)) {
		return hexadecimal_order;
	}
	if (auto const mixed_order = compare_normalized_mixed_order(lhs, rhs)) {
		return mixed_order;
	}
	return std::nullopt;
}

}  // namespace quest_qsvt::intervals::detail

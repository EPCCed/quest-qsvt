#pragma once

#include "tokens.hpp"

namespace quest_qsvt::intervals::detail {

template <production_interval_endpoint T>
[[nodiscard]] constexpr auto min_subnormal_binary_exponent() -> long long {
	return static_cast<long long>(std::numeric_limits<T>::min_exponent) -
	       static_cast<long long>(std::numeric_limits<T>::digits);
}

[[nodiscard]] inline auto parse_decimal_rational(std::string_view token,
                                                 bool negative)
		-> std::optional<exact_rational> {
	auto const exponent_marker = token.find_first_of("eE");
	auto const mantissa = token.substr(0U, exponent_marker);
	auto const exponent_text = exponent_marker == std::string_view::npos
	                               ? std::string_view{}
	                               : token.substr(exponent_marker + 1U);
	auto const exponent = exponent_text.empty()
	                          ? std::optional<long long>{0LL}
	                          : parse_decimal_exponent(exponent_text);
	if (!exponent) {
		return std::nullopt;
	}

	auto digits = std::string{};
	auto fractional_digits = 0LL;
	auto saw_digit = false;
	auto saw_decimal = false;
	for (auto const c : mantissa) {
		if (decimal_digit(c)) {
			saw_digit = true;
			digits.push_back(c);
			if (saw_decimal) {
				++fractional_digits;
			}
			continue;
		}
		if (c == '.' && !saw_decimal) {
			saw_decimal = true;
			continue;
		}
		return std::nullopt;
	}
	if (!saw_digit) {
		return std::nullopt;
	}

	auto const first_nonzero = digits.find_first_not_of('0');
	if (first_nonzero == std::string::npos) {
		return exact_rational{};
	}

	auto const significant = std::string_view{digits}.substr(first_nonzero);
	auto denominator = boost::multiprecision::cpp_int{1};
	auto const decimal_scale = *exponent - fractional_digits;
	if (!exact_rational_work_allowed(significant.size(), decimal_scale < 0LL
	                                                         ? -decimal_scale
	                                                         : decimal_scale)) {
		return std::nullopt;
	}

	auto numerator = parse_cpp_int(significant);
	if (decimal_scale >= 0LL) {
		numerator *= pow10(decimal_scale);
	} else {
		denominator = pow10(-decimal_scale);
	}
	return exact_rational{numerator, denominator, negative};
}

[[nodiscard]] inline auto parse_hexadecimal_rational(std::string_view token,
                                                     bool negative)
		-> std::optional<exact_rational> {
	auto const exponent_marker = token.find_first_of("pP");
	auto const exponent =
			exponent_marker == std::string_view::npos
					? std::optional<long long>{0LL}
					: parse_decimal_exponent(token.substr(exponent_marker + 1U));
	if (!exponent) {
		return std::nullopt;
	}

	auto const mantissa = exponent_marker == std::string_view::npos
	                          ? token.substr(2U)
	                          : token.substr(2U, exponent_marker - 2U);
	auto digits = std::string{};
	auto fractional_hex_digits = 0LL;
	auto saw_digit = false;
	auto saw_decimal = false;
	for (auto const c : mantissa) {
		if (hexadecimal_digit(c)) {
			saw_digit = true;
			digits.push_back(c);
			if (saw_decimal) {
				++fractional_hex_digits;
			}
			continue;
		}
		if (c == '.' && !saw_decimal) {
			saw_decimal = true;
			continue;
		}
		return std::nullopt;
	}
	if (!saw_digit) {
		return std::nullopt;
	}

	auto const first_nonzero = digits.find_first_not_of('0');
	if (first_nonzero == std::string::npos) {
		return exact_rational{};
	}

	auto const significant = std::string_view{digits}.substr(first_nonzero);
	auto const binary_scale = *exponent - 4LL * fractional_hex_digits;
	if (!exact_rational_work_allowed(significant.size(), binary_scale < 0LL
	                                                         ? -binary_scale
	                                                         : binary_scale)) {
		return std::nullopt;
	}

	auto numerator = boost::multiprecision::cpp_int{0};
	for (auto const c : significant) {
		numerator <<= 4;
		numerator += hexadecimal_digit_value(c);
	}

	auto denominator = boost::multiprecision::cpp_int{1};
	if (binary_scale >= 0LL) {
		numerator *= pow2(binary_scale);
	} else {
		denominator = pow2(-binary_scale);
	}
	return exact_rational{numerator, denominator, negative};
}

[[nodiscard]] inline auto parse_finite_rational(std::string_view token)
		-> std::optional<exact_rational> {
	token = trim_ascii(token);
	if (token.empty()) {
		return std::nullopt;
	}

	auto negative = false;
	if (token.front() == '+' || token.front() == '-') {
		negative = token.front() == '-';
		token.remove_prefix(1U);
	}
	if (token.empty()) {
		return std::nullopt;
	}

	if (token.size() >= 2U && token[0] == '0' &&
	    (token[1] == 'x' || token[1] == 'X')) {
		return parse_hexadecimal_rational(token, negative);
	}
	return parse_decimal_rational(token, negative);
}

[[nodiscard]] inline auto compare_exact_rationals(exact_rational const& lhs,
                                                  exact_rational const& rhs)
		-> int {
	if (lhs.numerator == 0 && rhs.numerator == 0) {
		return 0;
	}
	if (lhs.negative != rhs.negative) {
		return lhs.negative ? -1 : 1;
	}

	auto const lhs_scaled = lhs.numerator * rhs.denominator;
	auto const rhs_scaled = rhs.numerator * lhs.denominator;
	if (lhs_scaled == rhs_scaled) {
		return 0;
	}

	auto const lhs_less = lhs_scaled < rhs_scaled;
	if (lhs.negative) {
		return lhs_less ? 1 : -1;
	}
	return lhs_less ? -1 : 1;
}

[[nodiscard]] inline auto finite_token_sign(std::string_view token)
		-> std::optional<int> {
	token = trim_ascii(token);
	if (token.empty()) {
		return std::nullopt;
	}

	auto negative = false;
	if (token.front() == '+' || token.front() == '-') {
		negative = token.front() == '-';
		token.remove_prefix(1U);
	}
	if (token.empty()) {
		return std::nullopt;
	}

	auto const exponent_marker = token.find_first_of("eEpP");
	auto const mantissa = token.substr(0U, exponent_marker);
	auto saw_digit = false;
	auto saw_nonzero = false;
	auto const hex = token.size() >= 2U && token[0] == '0' &&
	                 (token[1] == 'x' || token[1] == 'X');
	auto const digits_begin = hex ? std::size_t{2} : std::size_t{0};
	for (auto const c : mantissa.substr(digits_begin)) {
		if (c == '.') {
			continue;
		}
		if (hex ? hexadecimal_digit(c) : decimal_digit(c)) {
			saw_digit = true;
			if ((hex ? hexadecimal_digit_value(c) : decimal_digit_value(c)) != 0U) {
				saw_nonzero = true;
			}
			continue;
		}
		return std::nullopt;
	}
	if (!saw_digit) {
		return std::nullopt;
	}
	if (!saw_nonzero) {
		return 0;
	}
	return negative ? -1 : 1;
}

[[nodiscard]] inline auto parse_normalized_decimal(std::string_view token)
		-> std::optional<normalized_scaled_digits> {
	token = trim_ascii(token);
	if (token.empty()) {
		return std::nullopt;
	}

	auto negative = false;
	if (token.front() == '+' || token.front() == '-') {
		negative = token.front() == '-';
		token.remove_prefix(1U);
	}
	if (token.empty() || (token.size() >= 2U && token[0] == '0' &&
	                      (token[1] == 'x' || token[1] == 'X'))) {
		return std::nullopt;
	}

	auto const exponent_marker = token.find_first_of("eE");
	auto const mantissa = token.substr(0U, exponent_marker);
	auto const exponent_text = exponent_marker == std::string_view::npos
	                               ? std::string_view{}
	                               : token.substr(exponent_marker + 1U);
	auto const exponent = exponent_text.empty()
	                          ? std::optional<long long>{0LL}
	                          : parse_decimal_exponent(exponent_text);
	if (!exponent) {
		return std::nullopt;
	}

	auto digits = std::string{};
	auto fractional_digits = 0LL;
	auto saw_digit = false;
	auto saw_decimal = false;
	for (auto const c : mantissa) {
		if (decimal_digit(c)) {
			saw_digit = true;
			digits.push_back(c);
			if (saw_decimal) {
				++fractional_digits;
			}
			continue;
		}
		if (c == '.' && !saw_decimal) {
			saw_decimal = true;
			continue;
		}
		return std::nullopt;
	}
	if (!saw_digit) {
		return std::nullopt;
	}

	auto const first_nonzero = digits.find_first_not_of('0');
	if (first_nonzero == std::string::npos) {
		return normalized_scaled_digits{};
	}

	auto const last_nonzero = digits.find_last_not_of('0');
	auto const trailing_zero_digits =
			static_cast<long long>(digits.size() - last_nonzero - 1U);
	return normalized_scaled_digits{
			digits.substr(first_nonzero, last_nonzero - first_nonzero + 1U),
			*exponent - fractional_digits + trailing_zero_digits,
			negative,
	};
}

[[nodiscard]] inline auto parse_normalized_hexadecimal(std::string_view token)
		-> std::optional<normalized_scaled_digits> {
	token = trim_ascii(token);
	if (token.empty()) {
		return std::nullopt;
	}

	auto negative = false;
	if (token.front() == '+' || token.front() == '-') {
		negative = token.front() == '-';
		token.remove_prefix(1U);
	}
	if (token.size() < 2U || token[0] != '0' ||
	    (token[1] != 'x' && token[1] != 'X')) {
		return std::nullopt;
	}

	auto const exponent_marker = token.find_first_of("pP");
	auto const exponent =
			exponent_marker == std::string_view::npos
					? std::optional<long long>{0LL}
					: parse_decimal_exponent(token.substr(exponent_marker + 1U));
	if (!exponent) {
		return std::nullopt;
	}

	auto const mantissa = exponent_marker == std::string_view::npos
	                          ? token.substr(2U)
	                          : token.substr(2U, exponent_marker - 2U);
	auto hex_digits = std::string{};
	auto fractional_hex_digits = 0LL;
	auto saw_digit = false;
	auto saw_decimal = false;
	for (auto const c : mantissa) {
		if (hexadecimal_digit(c)) {
			saw_digit = true;
			hex_digits.push_back(c);
			if (saw_decimal) {
				++fractional_hex_digits;
			}
			continue;
		}
		if (c == '.' && !saw_decimal) {
			saw_decimal = true;
			continue;
		}
		return std::nullopt;
	}
	if (!saw_digit) {
		return std::nullopt;
	}

	auto const first_nonzero = hex_digits.find_first_not_of('0');
	if (first_nonzero == std::string::npos) {
		return normalized_scaled_digits{};
	}

	auto bits = std::string{};
	for (auto index = first_nonzero; index < hex_digits.size(); ++index) {
		auto const digit = hexadecimal_digit_value(hex_digits[index]);
		auto bit = 4U;
		while (bit > 0U) {
			--bit;
			if (!bits.empty() || ((digit >> bit) & 1U) != 0U) {
				bits.push_back(((digit >> bit) & 1U) != 0U ? '1' : '0');
			}
		}
	}

	auto const last_one = bits.find_last_not_of('0');
	auto const trailing_zero_bits =
			static_cast<long long>(bits.size() - last_one - 1U);
	return normalized_scaled_digits{
			bits.substr(0U, last_one + 1U),
			*exponent - 4LL * fractional_hex_digits + trailing_zero_bits,
			negative,
	};
}

}  // namespace quest_qsvt::intervals::detail

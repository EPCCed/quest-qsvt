#pragma once

#include "ordering.hpp"

namespace quest_qsvt::intervals::detail {

template <production_interval_endpoint T>
[[nodiscard]] auto finite_hexadecimal_token_exactness(std::string_view token,
                                                      long double value)
		-> parse_exactness {
	if (!std::isfinite(value)) {
		return parse_exactness::exact;
	}

	auto const exponent_marker = token.find_first_of("pP");
	auto const exponent =
			exponent_marker == std::string_view::npos
					? std::optional<long long>{0LL}
					: parse_decimal_exponent(token.substr(exponent_marker + 1U));
	if (!exponent) {
		return parse_exactness::outward_rounded;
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
		return parse_exactness::outward_rounded;
	}
	if (!saw_digit) {
		return parse_exactness::outward_rounded;
	}

	auto const first_nonzero = digits.find_first_not_of('0');
	if (first_nonzero == std::string::npos) {
		return parse_exactness::exact;
	}

	auto const last_nonzero = digits.find_last_not_of('0');
	auto const trailing_zero_digits =
			static_cast<long long>(digits.size() - last_nonzero - 1U);
	auto significant = std::string_view{digits}.substr(
			first_nonzero, last_nonzero - first_nonzero + 1U);
	if (significant.size() > 16U) {
		return parse_exactness::outward_rounded;
	}

	auto parsed_integer = parse_hex_uint64(significant);
	if (!parsed_integer) {
		return parse_exactness::outward_rounded;
	}

	auto integer = *parsed_integer;
	auto binary_scale =
			*exponent - 4LL * fractional_hex_digits + 4LL * trailing_zero_digits;
	while (binary_scale < 0LL && integer % 2U == 0U) {
		integer /= 2U;
		++binary_scale;
	}

	if constexpr (std::numeric_limits<T>::radix != 2) {
		return parse_exactness::outward_rounded;
	}

	if (binary_scale < min_subnormal_binary_exponent<T>()) {
		return parse_exactness::outward_rounded;
	}

	return bit_width(integer) <= std::numeric_limits<T>::digits
	           ? parse_exactness::exact
	           : parse_exactness::outward_rounded;
}

template <production_interval_endpoint T>
[[nodiscard]] auto finite_decimal_token_exactness(std::string_view token,
                                                  long double value)
		-> parse_exactness {
	if (!std::isfinite(value)) {
		return parse_exactness::exact;
	}

	token = trim_ascii(token);
	if (token.empty()) {
		return parse_exactness::outward_rounded;
	}
	if (token.front() == '+' || token.front() == '-') {
		token.remove_prefix(1U);
	}
	if (token.size() >= 2U && token[0] == '0' &&
	    (token[1] == 'x' || token[1] == 'X')) {
		return finite_hexadecimal_token_exactness<T>(token, value);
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
		return parse_exactness::outward_rounded;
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
		return parse_exactness::outward_rounded;
	}
	if (!saw_digit) {
		return parse_exactness::outward_rounded;
	}

	auto const first_nonzero = digits.find_first_not_of('0');
	if (first_nonzero == std::string::npos) {
		return parse_exactness::exact;
	}

	auto integer = parse_cpp_int(std::string_view{digits}.substr(first_nonzero));
	auto decimal_scale = *exponent - fractional_digits;
	if (decimal_scale >= 0LL) {
		integer *= pow5(decimal_scale);
		auto const binary_scale = decimal_scale + remove_factor_of_two(integer);
		if (binary_scale < min_subnormal_binary_exponent<T>()) {
			return parse_exactness::outward_rounded;
		}
		return bit_width(integer) <= std::numeric_limits<T>::digits
		           ? parse_exactness::exact
		           : parse_exactness::outward_rounded;
	}

	auto denominator_fives = -decimal_scale;
	while (denominator_fives > 0LL && integer % 5 == 0) {
		integer /= 5;
		--denominator_fives;
	}
	if (denominator_fives > 0LL) {
		return parse_exactness::outward_rounded;
	}

	auto const binary_scale = decimal_scale + remove_factor_of_two(integer);
	if (binary_scale < min_subnormal_binary_exponent<T>()) {
		return parse_exactness::outward_rounded;
	}
	return bit_width(integer) <= std::numeric_limits<T>::digits
	           ? parse_exactness::exact
	           : parse_exactness::outward_rounded;
}

[[nodiscard]] constexpr auto trim_ascii(std::string_view value)
		-> std::string_view {
	auto first = std::size_t{0};
	while (first < value.size() &&
	       (value[first] == ' ' || value[first] == '\t' || value[first] == '\n' ||
	        value[first] == '\r' || value[first] == '\f' ||
	        value[first] == '\v')) {
		++first;
	}

	auto last = value.size();
	while (first < last &&
	       (value[last - 1U] == ' ' || value[last - 1U] == '\t' ||
	        value[last - 1U] == '\n' || value[last - 1U] == '\r' ||
	        value[last - 1U] == '\f' || value[last - 1U] == '\v')) {
		--last;
	}

	return value.substr(first, last - first);
}

[[nodiscard]] inline auto parse_long_double_token(std::string_view token)
		-> parsed_long_double {
	token = trim_ascii(token);
	if (token.empty()) {
		return {.error = parse_error::invalid_endpoint};
	}

	auto const text = std::string{token};
	auto* end = static_cast<char*>(nullptr);
	errno = 0;
	auto const value = std::strtold(text.c_str(), &end);

	if (end == text.c_str()) {
		return {.error = parse_error::invalid_endpoint};
	}
	if (errno == ERANGE && std::isinf(value)) {
		return {.error = parse_error::invalid_endpoint};
	}
	if (!trim_ascii(std::string_view{end, text.c_str() + text.size()}).empty()) {
		return {.error = parse_error::trailing_characters};
	}
	if (std::isnan(value)) {
		return {.error = parse_error::invalid_endpoint};
	}

	return {.value = value, .has_value = true};
}

}  // namespace quest_qsvt::intervals::detail

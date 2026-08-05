#pragma once

#include "types.hpp"

namespace quest_qsvt::intervals::detail {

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

[[nodiscard]] constexpr auto decimal_digit(char value) -> bool {
	return '0' <= value && value <= '9';
}

[[nodiscard]] constexpr auto decimal_digit_value(char value) -> std::uint64_t {
	return static_cast<std::uint64_t>(value - '0');
}

[[nodiscard]] constexpr auto hexadecimal_digit(char value) -> bool {
	return decimal_digit(value) || ('a' <= value && value <= 'f') ||
	       ('A' <= value && value <= 'F');
}

[[nodiscard]] constexpr auto hexadecimal_digit_value(char value)
		-> std::uint64_t {
	if (decimal_digit(value)) {
		return decimal_digit_value(value);
	}
	if ('a' <= value && value <= 'f') {
		return static_cast<std::uint64_t>(value - 'a' + 10);
	}
	return static_cast<std::uint64_t>(value - 'A' + 10);
}

[[nodiscard]] constexpr auto parse_decimal_exponent(std::string_view value)
		-> std::optional<long long> {
	if (value.empty()) {
		return std::nullopt;
	}

	auto negative = false;
	if (value.front() == '+' || value.front() == '-') {
		negative = value.front() == '-';
		value.remove_prefix(1U);
	}
	if (value.empty()) {
		return std::nullopt;
	}

	auto magnitude = 0LL;
	for (auto const c : value) {
		if (!decimal_digit(c)) {
			return std::nullopt;
		}
		if (magnitude > 100000LL) {
			return std::nullopt;
		}
		magnitude =
				magnitude * 10LL + static_cast<long long>(decimal_digit_value(c));
	}

	return negative ? -magnitude : magnitude;
}

[[nodiscard]] constexpr auto parse_uint64(std::string_view value)
		-> std::optional<std::uint64_t> {
	auto result = std::uint64_t{0};
	for (auto const c : value) {
		auto const digit = decimal_digit_value(c);
		if (result > (std::numeric_limits<std::uint64_t>::max() - digit) / 10U) {
			return std::nullopt;
		}
		result = result * 10U + digit;
	}
	return result;
}

[[nodiscard]] constexpr auto parse_hex_uint64(std::string_view value)
		-> std::optional<std::uint64_t> {
	auto result = std::uint64_t{0};
	for (auto const c : value) {
		auto const digit = hexadecimal_digit_value(c);
		if (result > (std::numeric_limits<std::uint64_t>::max() - digit) / 16U) {
			return std::nullopt;
		}
		result = result * 16U + digit;
	}
	return result;
}

[[nodiscard]] constexpr auto checked_times_ten(std::uint64_t value)
		-> std::optional<std::uint64_t> {
	if (value > std::numeric_limits<std::uint64_t>::max() / 10U) {
		return std::nullopt;
	}
	return value * 10U;
}

[[nodiscard]] constexpr auto bit_width(std::uint64_t value) -> int {
	auto bits = 0;
	while (value != 0U) {
		++bits;
		value >>= 1U;
	}
	return bits;
}

[[nodiscard]] inline auto parse_cpp_int(std::string_view value)
		-> boost::multiprecision::cpp_int {
	auto result = boost::multiprecision::cpp_int{0};
	for (auto const c : value) {
		result *= 10;
		result += decimal_digit_value(c);
	}
	return result;
}

[[nodiscard]] constexpr auto exact_rational_work_allowed(std::size_t digits,
                                                         long long exponent)
		-> bool {
	return digits <= max_exact_rational_digits &&
	       exponent <= max_exact_rational_exponent;
}

[[nodiscard]] inline auto pow5(long long exponent)
		-> boost::multiprecision::cpp_int {
	auto result = boost::multiprecision::cpp_int{1};
	for (auto n = 0LL; n < exponent; ++n) {
		result *= 5;
	}
	return result;
}

[[nodiscard]] inline auto pow10(long long exponent)
		-> boost::multiprecision::cpp_int {
	auto result = boost::multiprecision::cpp_int{1};
	for (auto n = 0LL; n < exponent; ++n) {
		result *= 10;
	}
	return result;
}

[[nodiscard]] inline auto pow2(long long exponent)
		-> boost::multiprecision::cpp_int {
	auto result = boost::multiprecision::cpp_int{1};
	for (auto n = 0LL; n < exponent; ++n) {
		result <<= 1;
	}
	return result;
}

[[nodiscard]] inline auto bit_width(boost::multiprecision::cpp_int value)
		-> int {
	auto bits = 0;
	while (value != 0) {
		++bits;
		value >>= 1;
	}
	return bits;
}

[[nodiscard]] inline auto remove_factor_of_two(
		boost::multiprecision::cpp_int& value) -> long long {
	auto removed = 0LL;
	while (value != 0 && value % 2 == 0) {
		value /= 2;
		++removed;
	}
	return removed;
}

}  // namespace quest_qsvt::intervals::detail

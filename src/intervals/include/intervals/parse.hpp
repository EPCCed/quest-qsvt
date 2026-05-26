#pragma once

#include <intervals/core.hpp>
#include <intervals/traits.hpp>

#include <boost/multiprecision/cpp_int.hpp>

#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

namespace quest_qsvt::intervals {

enum class parse_exactness { exact, outward_rounded };

enum class parse_error {
	empty_input,
	invalid_literal,
	invalid_endpoint,
	inverted_bounds,
	trailing_characters,
};

template <production_interval_endpoint T>
struct parsed_interval {
	interval<T> value;
	parse_exactness exactness;
};

namespace detail {

template <production_interval_endpoint T>
struct parsed_endpoint {
	T lower;
	T upper;
	parse_exactness exactness;
};

struct parsed_long_double {
	long double value{};
	parse_error error{parse_error::invalid_endpoint};
	bool has_value{false};
};

struct exact_rational {
	boost::multiprecision::cpp_int numerator{};
	boost::multiprecision::cpp_int denominator{1};
	bool negative{false};
};

struct normalized_scaled_digits {
	std::string digits{};
	long long scale{};
	bool negative{false};
};

struct binary_log_bounds {
	long double lower{};
	long double upper{};
};

inline constexpr auto max_exact_rational_digits = std::size_t{4096};
inline constexpr auto max_exact_rational_exponent = 4096LL;
inline constexpr auto max_log_prefix_digits = std::size_t{18};
inline constexpr auto max_log_prefix_bits = std::size_t{62};
inline constexpr auto log2_of_ten = 3.32192809488736234787031942948939018L;

[[nodiscard]] constexpr auto trim_ascii(std::string_view value) -> std::string_view;

[[nodiscard]] constexpr auto decimal_digit(char value) -> bool
{
	return '0' <= value && value <= '9';
}

[[nodiscard]] constexpr auto decimal_digit_value(char value) -> std::uint64_t
{
	return static_cast<std::uint64_t>(value - '0');
}

[[nodiscard]] constexpr auto hexadecimal_digit(char value) -> bool
{
	return decimal_digit(value) || ('a' <= value && value <= 'f') || ('A' <= value && value <= 'F');
}

[[nodiscard]] constexpr auto hexadecimal_digit_value(char value) -> std::uint64_t
{
	if (decimal_digit(value)) {
		return decimal_digit_value(value);
	}
	if ('a' <= value && value <= 'f') {
		return static_cast<std::uint64_t>(value - 'a' + 10);
	}
	return static_cast<std::uint64_t>(value - 'A' + 10);
}

[[nodiscard]] constexpr auto parse_decimal_exponent(std::string_view value)
	-> std::optional<long long>
{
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
		magnitude = magnitude * 10LL + static_cast<long long>(decimal_digit_value(c));
	}

	return negative ? -magnitude : magnitude;
}

[[nodiscard]] constexpr auto parse_uint64(std::string_view value) -> std::optional<std::uint64_t>
{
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

[[nodiscard]] constexpr auto parse_hex_uint64(std::string_view value) -> std::optional<std::uint64_t>
{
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

[[nodiscard]] constexpr auto checked_times_ten(std::uint64_t value) -> std::optional<std::uint64_t>
{
	if (value > std::numeric_limits<std::uint64_t>::max() / 10U) {
		return std::nullopt;
	}
	return value * 10U;
}

[[nodiscard]] constexpr auto bit_width(std::uint64_t value) -> int
{
	auto bits = 0;
	while (value != 0U) {
		++bits;
		value >>= 1U;
	}
	return bits;
}

[[nodiscard]] inline auto parse_cpp_int(std::string_view value) -> boost::multiprecision::cpp_int
{
	auto result = boost::multiprecision::cpp_int{0};
	for (auto const c : value) {
		result *= 10;
		result += decimal_digit_value(c);
	}
	return result;
}

[[nodiscard]] constexpr auto exact_rational_work_allowed(std::size_t digits, long long exponent)
	-> bool
{
	return digits <= max_exact_rational_digits && exponent <= max_exact_rational_exponent;
}

[[nodiscard]] inline auto pow5(long long exponent) -> boost::multiprecision::cpp_int
{
	auto result = boost::multiprecision::cpp_int{1};
	for (auto n = 0LL; n < exponent; ++n) {
		result *= 5;
	}
	return result;
}

[[nodiscard]] inline auto pow10(long long exponent) -> boost::multiprecision::cpp_int
{
	auto result = boost::multiprecision::cpp_int{1};
	for (auto n = 0LL; n < exponent; ++n) {
		result *= 10;
	}
	return result;
}

[[nodiscard]] inline auto pow2(long long exponent) -> boost::multiprecision::cpp_int
{
	auto result = boost::multiprecision::cpp_int{1};
	for (auto n = 0LL; n < exponent; ++n) {
		result <<= 1;
	}
	return result;
}

[[nodiscard]] inline auto bit_width(boost::multiprecision::cpp_int value) -> int
{
	auto bits = 0;
	while (value != 0) {
		++bits;
		value >>= 1;
	}
	return bits;
}

[[nodiscard]] inline auto remove_factor_of_two(boost::multiprecision::cpp_int& value) -> long long
{
	auto removed = 0LL;
	while (value != 0 && value % 2 == 0) {
		value /= 2;
		++removed;
	}
	return removed;
}

template <production_interval_endpoint T>
[[nodiscard]] constexpr auto min_subnormal_binary_exponent() -> long long
{
	return static_cast<long long>(std::numeric_limits<T>::min_exponent) -
		   static_cast<long long>(std::numeric_limits<T>::digits);
}

[[nodiscard]] inline auto parse_decimal_rational(std::string_view token, bool negative)
	-> std::optional<exact_rational>
{
	auto const exponent_marker = token.find_first_of("eE");
	auto const mantissa = token.substr(0U, exponent_marker);
	auto const exponent_text =
		exponent_marker == std::string_view::npos ? std::string_view{} : token.substr(exponent_marker + 1U);
	auto const exponent = exponent_text.empty() ? std::optional<long long>{0LL}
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
	if (!exact_rational_work_allowed(significant.size(), decimal_scale < 0LL ? -decimal_scale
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

[[nodiscard]] inline auto parse_hexadecimal_rational(std::string_view token, bool negative)
	-> std::optional<exact_rational>
{
	auto const exponent_marker = token.find_first_of("pP");
	auto const exponent =
		exponent_marker == std::string_view::npos ? std::optional<long long>{0LL}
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
	if (!exact_rational_work_allowed(significant.size(), binary_scale < 0LL ? -binary_scale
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

[[nodiscard]] inline auto parse_finite_rational(std::string_view token) -> std::optional<exact_rational>
{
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

	if (token.size() >= 2U && token[0] == '0' && (token[1] == 'x' || token[1] == 'X')) {
		return parse_hexadecimal_rational(token, negative);
	}
	return parse_decimal_rational(token, negative);
}

[[nodiscard]] inline auto compare_exact_rationals(exact_rational const& lhs, exact_rational const& rhs)
	-> int
{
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

[[nodiscard]] inline auto finite_token_sign(std::string_view token) -> std::optional<int>
{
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
	auto const hex = token.size() >= 2U && token[0] == '0' && (token[1] == 'x' || token[1] == 'X');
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
	-> std::optional<normalized_scaled_digits>
{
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
	auto const exponent_text =
		exponent_marker == std::string_view::npos ? std::string_view{} : token.substr(exponent_marker + 1U);
	auto const exponent = exponent_text.empty() ? std::optional<long long>{0LL}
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
	auto const trailing_zero_digits = static_cast<long long>(digits.size() - last_nonzero - 1U);
	return normalized_scaled_digits{
		digits.substr(first_nonzero, last_nonzero - first_nonzero + 1U),
		*exponent - fractional_digits + trailing_zero_digits,
		negative,
	};
}

[[nodiscard]] inline auto parse_normalized_hexadecimal(std::string_view token)
	-> std::optional<normalized_scaled_digits>
{
	token = trim_ascii(token);
	if (token.empty()) {
		return std::nullopt;
	}

	auto negative = false;
	if (token.front() == '+' || token.front() == '-') {
		negative = token.front() == '-';
		token.remove_prefix(1U);
	}
	if (token.size() < 2U || token[0] != '0' || (token[1] != 'x' && token[1] != 'X')) {
		return std::nullopt;
	}

	auto const exponent_marker = token.find_first_of("pP");
	auto const exponent =
		exponent_marker == std::string_view::npos ? std::optional<long long>{0LL}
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
	auto const trailing_zero_bits = static_cast<long long>(bits.size() - last_one - 1U);
	return normalized_scaled_digits{
		bits.substr(0U, last_one + 1U),
		*exponent - 4LL * fractional_hex_digits + trailing_zero_bits,
		negative,
	};
}

template <class DigitValue>
[[nodiscard]] inline auto compare_positive_scaled_digits(normalized_scaled_digits const& lhs,
														 normalized_scaled_digits const& rhs,
														 DigitValue digit_value) -> int
{
	if (lhs.digits.empty() && rhs.digits.empty()) {
		return 0;
	}
	if (lhs.digits.empty()) {
		return -1;
	}
	if (rhs.digits.empty()) {
		return 1;
	}

	auto const lhs_top = lhs.scale + static_cast<long long>(lhs.digits.size()) - 1LL;
	auto const rhs_top = rhs.scale + static_cast<long long>(rhs.digits.size()) - 1LL;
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
		auto const position = lhs_position < rhs_position ? rhs_position : lhs_position;
		auto const lhs_digit =
			lhs_position == position ? digit_value(lhs.digits[lhs_index]) : std::uint64_t{0};
		auto const rhs_digit =
			rhs_position == position ? digit_value(rhs.digits[rhs_index]) : std::uint64_t{0};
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

[[nodiscard]] inline auto compare_normalized_scaled_digits(normalized_scaled_digits const& lhs,
														   normalized_scaled_digits const& rhs,
														   auto digit_value) -> int
{
	if (lhs.digits.empty() && rhs.digits.empty()) {
		return 0;
	}
	if (lhs.negative != rhs.negative) {
		return lhs.negative ? -1 : 1;
	}

	auto const magnitude_order = compare_positive_scaled_digits(lhs, rhs, digit_value);
	return lhs.negative ? -magnitude_order : magnitude_order;
}

[[nodiscard]] inline auto compare_normalized_decimal_order(std::string_view lhs,
														   std::string_view rhs)
	-> std::optional<int>
{
	auto const lhs_decimal = parse_normalized_decimal(lhs);
	auto const rhs_decimal = parse_normalized_decimal(rhs);
	if (!lhs_decimal || !rhs_decimal) {
		return std::nullopt;
	}
	return compare_normalized_scaled_digits(
		*lhs_decimal, *rhs_decimal, [](char const digit) { return decimal_digit_value(digit); });
}

[[nodiscard]] inline auto compare_normalized_hexadecimal_order(std::string_view lhs,
															   std::string_view rhs)
	-> std::optional<int>
{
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

[[nodiscard]] inline auto decimal_binary_log_bounds(normalized_scaled_digits const& value)
	-> binary_log_bounds
{
	auto prefix_digits = value.digits.size();
	if (prefix_digits > max_log_prefix_digits) {
		prefix_digits = max_log_prefix_digits;
	}
	auto const prefix = parse_uint64(std::string_view{value.digits}.substr(0U, prefix_digits));
	if (!prefix) {
		auto const scale = static_cast<long double>(value.scale);
		auto const digits = static_cast<long double>(value.digits.size());
		return binary_log_bounds{
			(scale + digits - 1.0L) * log2_of_ten,
			(scale + digits) * log2_of_ten,
		};
	}

	auto const omitted_digits = static_cast<long double>(value.digits.size() - prefix_digits);
	auto const scaled_digits = (static_cast<long double>(value.scale) + omitted_digits) * log2_of_ten;
	auto const lower = std::log2(static_cast<long double>(*prefix)) + scaled_digits;
	if (prefix_digits == value.digits.size()) {
		return binary_log_bounds{lower, lower};
	}
	return binary_log_bounds{
		lower,
		std::log2(static_cast<long double>(*prefix + 1U)) + scaled_digits,
	};
}

[[nodiscard]] inline auto hexadecimal_binary_log_bounds(normalized_scaled_digits const& value)
	-> binary_log_bounds
{
	auto prefix_bits = value.digits.size();
	if (prefix_bits > max_log_prefix_bits) {
		prefix_bits = max_log_prefix_bits;
	}

	auto prefix = std::uint64_t{0};
	for (auto const bit : std::string_view{value.digits}.substr(0U, prefix_bits)) {
		prefix <<= 1U;
		if (bit == '1') {
			prefix |= 1U;
		}
	}

	auto const omitted_bits = static_cast<long double>(value.digits.size() - prefix_bits);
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
	-> std::optional<int>
{
	auto const largest = std::fmax(
		std::fmax(std::fabs(lhs.lower), std::fabs(lhs.upper)),
		std::fmax(std::fabs(rhs.lower), std::fabs(rhs.upper)));
	auto const margin = 1024.0L * std::numeric_limits<long double>::epsilon() * (largest + 1.0L);
	if (lhs.lower > rhs.upper + margin) {
		return 1;
	}
	if (lhs.upper + margin < rhs.lower) {
		return -1;
	}
	return std::nullopt;
}

[[nodiscard]] inline auto compare_normalized_mixed_magnitudes(
	normalized_scaled_digits const& decimal, normalized_scaled_digits const& hexadecimal)
	-> std::optional<int>
{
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
	-> std::optional<int>
{
	if (auto const lhs_decimal = parse_normalized_decimal(lhs)) {
		if (auto const rhs_hexadecimal = parse_normalized_hexadecimal(rhs)) {
			if (lhs_decimal->negative != rhs_hexadecimal->negative) {
				return lhs_decimal->negative ? -1 : 1;
			}
			auto const magnitude_order =
				compare_normalized_mixed_magnitudes(*lhs_decimal, *rhs_hexadecimal);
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
				compare_normalized_mixed_magnitudes(*rhs_decimal, *lhs_hexadecimal);
			if (!magnitude_order) {
				return std::nullopt;
			}
			auto const lhs_order = -*magnitude_order;
			return lhs_hexadecimal->negative ? -lhs_order : lhs_order;
		}
	}
	return std::nullopt;
}

[[nodiscard]] inline auto compare_finite_token_order(std::string_view lhs, std::string_view rhs)
	-> std::optional<int>
{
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
	if (auto const hexadecimal_order = compare_normalized_hexadecimal_order(lhs, rhs)) {
		return hexadecimal_order;
	}
	if (auto const mixed_order = compare_normalized_mixed_order(lhs, rhs)) {
		return mixed_order;
	}
	return std::nullopt;
}

template <production_interval_endpoint T>
[[nodiscard]] auto finite_hexadecimal_token_exactness(std::string_view token, long double value)
	-> parse_exactness
{
	if (!std::isfinite(value)) {
		return parse_exactness::exact;
	}

	auto const exponent_marker = token.find_first_of("pP");
	auto const exponent =
		exponent_marker == std::string_view::npos ? std::optional<long long>{0LL}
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
	auto const trailing_zero_digits = static_cast<long long>(digits.size() - last_nonzero - 1U);
	auto significant =
		std::string_view{digits}.substr(first_nonzero, last_nonzero - first_nonzero + 1U);
	if (significant.size() > 16U) {
		return parse_exactness::outward_rounded;
	}

	auto parsed_integer = parse_hex_uint64(significant);
	if (!parsed_integer) {
		return parse_exactness::outward_rounded;
	}

	auto integer = *parsed_integer;
	auto binary_scale = *exponent - 4LL * fractional_hex_digits + 4LL * trailing_zero_digits;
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

	return bit_width(integer) <= std::numeric_limits<T>::digits ? parse_exactness::exact
																: parse_exactness::outward_rounded;
}

template <production_interval_endpoint T>
[[nodiscard]] auto finite_decimal_token_exactness(std::string_view token, long double value)
	-> parse_exactness
{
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
	if (token.size() >= 2U && token[0] == '0' && (token[1] == 'x' || token[1] == 'X')) {
		return finite_hexadecimal_token_exactness<T>(token, value);
	}

	auto const exponent_marker = token.find_first_of("eE");
	auto const mantissa = token.substr(0U, exponent_marker);
	auto const exponent_text =
		exponent_marker == std::string_view::npos ? std::string_view{} : token.substr(exponent_marker + 1U);
	auto const exponent = exponent_text.empty() ? std::optional<long long>{0LL}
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
		return bit_width(integer) <= std::numeric_limits<T>::digits ? parse_exactness::exact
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
	return bit_width(integer) <= std::numeric_limits<T>::digits ? parse_exactness::exact
																: parse_exactness::outward_rounded;
}

[[nodiscard]] constexpr auto trim_ascii(std::string_view value) -> std::string_view
{
	auto first = std::size_t{0};
	while (first < value.size() &&
		   (value[first] == ' ' || value[first] == '\t' || value[first] == '\n' ||
			value[first] == '\r' || value[first] == '\f' || value[first] == '\v')) {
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

[[nodiscard]] inline auto parse_long_double_token(std::string_view token) -> parsed_long_double
{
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

template <production_interval_endpoint T>
[[nodiscard]] auto convert_endpoint(long double value, parse_exactness exactness_hint)
	-> std::expected<parsed_endpoint<T>, parse_error>
{
	if (std::isnan(value)) {
		return std::unexpected(parse_error::invalid_endpoint);
	}
	if (std::isinf(value)) {
		auto const endpoint = static_cast<T>(value);
		return parsed_endpoint<T>{endpoint, endpoint, parse_exactness::exact};
	}

	auto const nearest = static_cast<T>(value);
	if (std::isnan(nearest)) {
		return std::unexpected(parse_error::invalid_endpoint);
	}

	if (std::isinf(nearest)) {
		auto const infinity = std::numeric_limits<T>::infinity();
		auto const finite = std::numeric_limits<T>::max();
		if (value > 0.0L) {
			return parsed_endpoint<T>{finite, infinity, parse_exactness::outward_rounded};
		}
		return parsed_endpoint<T>{-infinity, -finite, parse_exactness::outward_rounded};
	}

	if (exactness_hint == parse_exactness::exact && static_cast<long double>(nearest) == value) {
		return parsed_endpoint<T>{nearest, nearest, parse_exactness::exact};
	}

	auto const lower = std::nextafter(nearest, -std::numeric_limits<T>::infinity());
	auto const upper = std::nextafter(nearest, std::numeric_limits<T>::infinity());
	return parsed_endpoint<T>{lower, upper, parse_exactness::outward_rounded};
}

template <production_interval_endpoint T>
[[nodiscard]] auto parse_endpoint_token(std::string_view token)
	-> std::expected<parsed_endpoint<T>, parse_error>
{
	auto const parsed = parse_long_double_token(token);
	if (!parsed.has_value) {
		return std::unexpected(parsed.error);
	}
	return convert_endpoint<T>(parsed.value, finite_decimal_token_exactness<T>(token, parsed.value));
}

[[nodiscard]] constexpr auto combine_exactness(parse_exactness lhs, parse_exactness rhs)
	-> parse_exactness
{
	if (lhs == parse_exactness::exact && rhs == parse_exactness::exact) {
		return parse_exactness::exact;
	}
	return parse_exactness::outward_rounded;
}

} // namespace detail

template <production_interval_endpoint T>
[[nodiscard]] auto parse_interval(std::string_view input)
	-> std::expected<parsed_interval<T>, parse_error>
{
	auto const trimmed = detail::trim_ascii(input);
	if (trimmed.empty()) {
		return std::unexpected(parse_error::empty_input);
	}
	if (trimmed == "empty") {
		return parsed_interval<T>{interval<T>::empty(), parse_exactness::exact};
	}

	if (trimmed.front() == '[') {
		auto const close = trimmed.find(']');
		if (close == std::string_view::npos) {
			return std::unexpected(parse_error::invalid_literal);
		}
		if (!detail::trim_ascii(trimmed.substr(close + 1U)).empty()) {
			return std::unexpected(parse_error::trailing_characters);
		}

		auto const body = trimmed.substr(1U, close - 1U);
		auto const comma = body.find(',');
		if (comma == std::string_view::npos || body.find(',', comma + 1U) != std::string_view::npos) {
			return std::unexpected(parse_error::invalid_literal);
		}

		auto const lower_raw = detail::parse_long_double_token(body.substr(0U, comma));
		if (!lower_raw.has_value) {
			return std::unexpected(lower_raw.error == parse_error::trailing_characters
									   ? parse_error::invalid_endpoint
									   : lower_raw.error);
		}
		auto const upper_raw = detail::parse_long_double_token(body.substr(comma + 1U));
		if (!upper_raw.has_value) {
			return std::unexpected(upper_raw.error == parse_error::trailing_characters
									   ? parse_error::invalid_endpoint
									   : upper_raw.error);
		}
		auto const lower_token = body.substr(0U, comma);
		auto const upper_token = body.substr(comma + 1U);
		if (std::isfinite(lower_raw.value) && std::isfinite(upper_raw.value)) {
			if (auto const token_order = detail::compare_finite_token_order(lower_token, upper_token)) {
				if (*token_order > 0) {
					return std::unexpected(parse_error::inverted_bounds);
				}
			} else if (lower_raw.value > upper_raw.value) {
				return std::unexpected(parse_error::inverted_bounds);
			}
		}

		auto const lower = detail::convert_endpoint<T>(
			lower_raw.value, detail::finite_decimal_token_exactness<T>(lower_token, lower_raw.value));
		if (!lower) {
			return std::unexpected(lower.error());
		}
		auto const upper = detail::convert_endpoint<T>(
			upper_raw.value, detail::finite_decimal_token_exactness<T>(upper_token, upper_raw.value));
		if (!upper) {
			return std::unexpected(upper.error());
		}
		if (lower->lower > upper->upper) {
			return std::unexpected(parse_error::inverted_bounds);
		}

		return parsed_interval<T>{
			interval<T>{lower->lower, upper->upper},
			detail::combine_exactness(lower->exactness, upper->exactness),
		};
	}

	auto const scalar = detail::parse_endpoint_token<T>(trimmed);
	if (!scalar) {
		return std::unexpected(scalar.error());
	}
	return parsed_interval<T>{
		interval<T>{scalar->lower, scalar->upper},
		scalar->exactness,
	};
}

} // namespace quest_qsvt::intervals

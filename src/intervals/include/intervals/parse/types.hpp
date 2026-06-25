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
}  // namespace detail
}  // namespace quest_qsvt::intervals

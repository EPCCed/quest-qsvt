#pragma once

#include "exactness.hpp"

namespace quest_qsvt::intervals::detail {

template <production_interval_endpoint T>
[[nodiscard]] auto convert_endpoint(long double value,
                                    parse_exactness exactness_hint)
		-> std::expected<parsed_endpoint<T>, parse_error> {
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
			return parsed_endpoint<T>{finite, infinity,
			                          parse_exactness::outward_rounded};
		}
		return parsed_endpoint<T>{-infinity, -finite,
		                          parse_exactness::outward_rounded};
	}

	if (exactness_hint == parse_exactness::exact &&
	    static_cast<long double>(nearest) == value) {
		return parsed_endpoint<T>{nearest, nearest, parse_exactness::exact};
	}

	auto const lower =
			std::nextafter(nearest, -std::numeric_limits<T>::infinity());
	auto const upper =
			std::nextafter(nearest, std::numeric_limits<T>::infinity());
	return parsed_endpoint<T>{lower, upper, parse_exactness::outward_rounded};
}

template <production_interval_endpoint T>
[[nodiscard]] auto parse_endpoint_token(std::string_view token)
		-> std::expected<parsed_endpoint<T>, parse_error> {
	auto const parsed = parse_long_double_token(token);
	if (!parsed.has_value) {
		return std::unexpected(parsed.error);
	}
	return convert_endpoint<T>(
			parsed.value, finite_decimal_token_exactness<T>(token, parsed.value));
}

[[nodiscard]] constexpr auto combine_exactness(parse_exactness lhs,
                                               parse_exactness rhs)
		-> parse_exactness {
	if (lhs == parse_exactness::exact && rhs == parse_exactness::exact) {
		return parse_exactness::exact;
	}
	return parse_exactness::outward_rounded;
}

}  // namespace quest_qsvt::intervals::detail

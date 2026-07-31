#pragma once

#include "endpoints.hpp"

namespace quest_qsvt::intervals {

template <production_interval_endpoint T>
[[nodiscard]] auto parse_interval(std::string_view input)
		-> std::expected<parsed_interval<T>, parse_error> {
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
		if (comma == std::string_view::npos ||
		    body.find(',', comma + 1U) != std::string_view::npos) {
			return std::unexpected(parse_error::invalid_literal);
		}

		auto const lower_raw =
				detail::parse_long_double_token(body.substr(0U, comma));
		if (!lower_raw.has_value) {
			return std::unexpected(lower_raw.error == parse_error::trailing_characters
			                           ? parse_error::invalid_endpoint
			                           : lower_raw.error);
		}
		auto const upper_raw =
				detail::parse_long_double_token(body.substr(comma + 1U));
		if (!upper_raw.has_value) {
			return std::unexpected(upper_raw.error == parse_error::trailing_characters
			                           ? parse_error::invalid_endpoint
			                           : upper_raw.error);
		}
		auto const lower_token = body.substr(0U, comma);
		auto const upper_token = body.substr(comma + 1U);
		if (std::isfinite(lower_raw.value) && std::isfinite(upper_raw.value)) {
			if (auto const token_order =
			        detail::compare_finite_token_order(lower_token, upper_token)) {
				if (*token_order > 0) {
					return std::unexpected(parse_error::inverted_bounds);
				}
			} else if (lower_raw.value > upper_raw.value) {
				return std::unexpected(parse_error::inverted_bounds);
			}
		}

		auto const lower = detail::convert_endpoint<T>(
				lower_raw.value, detail::finite_decimal_token_exactness<T>(
														 lower_token, lower_raw.value));
		if (!lower) {
			return std::unexpected(lower.error());
		}
		auto const upper = detail::convert_endpoint<T>(
				upper_raw.value, detail::finite_decimal_token_exactness<T>(
														 upper_token, upper_raw.value));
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

}  // namespace quest_qsvt::intervals

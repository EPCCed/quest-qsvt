#pragma once

#include <intervals/decorated.hpp>
#include <intervals/parse.hpp>
#include <intervals/set.hpp>
#include <intervals/sign.hpp>

#include <fmt/format.h>

namespace fmt {

template <>
struct formatter<quest_qsvt::intervals::sign> {
	constexpr auto parse(fmt::format_parse_context& ctx) { return ctx.begin(); }

	template <typename FormatContext>
	auto format(quest_qsvt::intervals::sign value, FormatContext& ctx) const {
		using quest_qsvt::intervals::sign;

		switch (value) {
			case sign::negative:
				return fmt::format_to(ctx.out(), "negative");
			case sign::zero:
				return fmt::format_to(ctx.out(), "zero");
			case sign::positive:
				return fmt::format_to(ctx.out(), "positive");
		}
		return fmt::format_to(ctx.out(), "unknown");
	}
};

template <typename T>
struct formatter<quest_qsvt::intervals::set<T>> {
	fmt::formatter<T> value_formatter;

	constexpr auto parse(fmt::format_parse_context& ctx) {
		return value_formatter.parse(ctx);
	}

	template <typename FormatContext>
	auto format(quest_qsvt::intervals::set<T> const& values,
	            FormatContext& ctx) const {
		auto out = fmt::format_to(ctx.out(), "{{");
		auto first = true;

		for (auto const value :
		     quest_qsvt::intervals::detail::finite_set_values<T>) {
			if (!values.contains(value)) {
				continue;
			}

			if (!first) {
				out = fmt::format_to(out, ", ");
			}
			first = false;
			ctx.advance_to(out);
			out = value_formatter.format(value, ctx);
		}

		return fmt::format_to(out, "}}");
	}
};

template <>
struct formatter<quest_qsvt::intervals::parse_exactness> {
	constexpr auto parse(fmt::format_parse_context& ctx) { return ctx.begin(); }

	template <typename FormatContext>
	auto format(quest_qsvt::intervals::parse_exactness value,
	            FormatContext& ctx) const {
		using quest_qsvt::intervals::parse_exactness;

		switch (value) {
			case parse_exactness::exact:
				return fmt::format_to(ctx.out(), "exact");
			case parse_exactness::outward_rounded:
				return fmt::format_to(ctx.out(), "outward_rounded");
		}
		return fmt::format_to(ctx.out(), "unknown");
	}
};

template <>
struct formatter<quest_qsvt::intervals::parse_error> {
	constexpr auto parse(fmt::format_parse_context& ctx) { return ctx.begin(); }

	template <typename FormatContext>
	auto format(quest_qsvt::intervals::parse_error value,
	            FormatContext& ctx) const {
		using quest_qsvt::intervals::parse_error;

		switch (value) {
			case parse_error::empty_input:
				return fmt::format_to(ctx.out(), "empty_input");
			case parse_error::invalid_literal:
				return fmt::format_to(ctx.out(), "invalid_literal");
			case parse_error::invalid_endpoint:
				return fmt::format_to(ctx.out(), "invalid_endpoint");
			case parse_error::inverted_bounds:
				return fmt::format_to(ctx.out(), "inverted_bounds");
			case parse_error::trailing_characters:
				return fmt::format_to(ctx.out(), "trailing_characters");
		}
		return fmt::format_to(ctx.out(), "unknown");
	}
};

template <quest_qsvt::intervals::detail::interval_endpoint T>
struct formatter<quest_qsvt::intervals::interval<T>> {
	fmt::formatter<T> endpoint_formatter;

	constexpr auto parse(fmt::format_parse_context& ctx) {
		return endpoint_formatter.parse(ctx);
	}

	template <typename FormatContext>
	auto format(quest_qsvt::intervals::interval<T> const& x,
	            FormatContext& ctx) const {
		if (x.is_empty()) {
			return fmt::format_to(ctx.out(), "empty");
		}

		auto out = fmt::format_to(ctx.out(), "[");
		ctx.advance_to(out);
		out = endpoint_formatter.format(x.lower_unchecked(), ctx);
		out = fmt::format_to(out, ", ");
		ctx.advance_to(out);
		out = endpoint_formatter.format(x.upper_unchecked(), ctx);
		return fmt::format_to(out, "]");
	}
};

template <quest_qsvt::intervals::detail::interval_endpoint T>
struct formatter<quest_qsvt::intervals::decorated_interval<T>> {
	fmt::formatter<quest_qsvt::intervals::interval<T>> bare_formatter;

	constexpr auto parse(fmt::format_parse_context& ctx) {
		return bare_formatter.parse(ctx);
	}

	template <typename FormatContext>
	auto format(quest_qsvt::intervals::decorated_interval<T> const& x,
	            FormatContext& ctx) const {
		if (x.is_nai()) {
			return fmt::format_to(ctx.out(), "nai");
		}

		auto out = bare_formatter.format(x.bare(), ctx);
		return fmt::format_to(
				out, "_{}", quest_qsvt::intervals::to_string(x.decoration_value()));
	}
};

template <quest_qsvt::intervals::production_interval_endpoint T>
struct formatter<quest_qsvt::intervals::parsed_interval<T>> {
	fmt::formatter<quest_qsvt::intervals::interval<T>> interval_formatter;

	constexpr auto parse(fmt::format_parse_context& ctx) {
		return interval_formatter.parse(ctx);
	}

	template <typename FormatContext>
	auto format(quest_qsvt::intervals::parsed_interval<T> const& parsed,
	            FormatContext& ctx) const {
		auto out = interval_formatter.format(parsed.value, ctx);
		return fmt::format_to(out, "_{}", parsed.exactness);
	}
};

}  // namespace fmt

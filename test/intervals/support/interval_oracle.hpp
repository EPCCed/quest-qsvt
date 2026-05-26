#pragma once

#include <intervals/arithmetic.hpp>
#include <intervals/core.hpp>
#include <intervals/math.hpp>
#include <intervals/rounding.hpp>
#include <intervals/set_ops.hpp>

#include <boost/numeric/interval.hpp>
#include <boost/numeric/interval/transc.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <expected>
#include <limits>
#include <string_view>
#include <utility>
#include <vector>

namespace quest_qsvt::intervals::test_support {

template <typename T>
using boost_interval_policy = boost::numeric::interval_lib::policies<
#if defined(__x86_64__)
	boost::numeric::interval_lib::save_state<
		boost::numeric::interval_lib::rounded_transc_exact<T>>,
#else
	boost::numeric::interval_lib::save_state<
		boost::numeric::interval_lib::rounded_transc_std<T>>,
#endif
	boost::numeric::interval_lib::checking_strict<T>>;

using boost_interval = boost::numeric::interval<double, boost_interval_policy<double>>;
using quest_interval = interval<double>;

class active_rounding {
public:
	[[nodiscard]] static auto create() -> std::expected<active_rounding, rounding_error>
	{
		auto rounding = scoped_rounding::create();
		if (!rounding) {
			return std::unexpected(rounding.error());
		}
		return active_rounding{std::move(rounding.value())};
	}

	active_rounding(active_rounding const&) = delete;
	auto operator=(active_rounding const&) -> active_rounding& = delete;

	active_rounding(active_rounding&&) noexcept = default;
	auto operator=(active_rounding&&) noexcept -> active_rounding& = delete;

private:
	explicit active_rounding(scoped_rounding&& rounding) noexcept
		: rounding_{std::move(rounding)}
	{
	}

	scoped_rounding rounding_;
};

struct interval_case {
	std::string_view name;
	quest_interval value;
};

[[nodiscard]] inline auto representative_intervals() -> std::vector<interval_case>
{
	auto const infinity = std::numeric_limits<double>::infinity();
	auto const next_negative = std::nextafter(0.0, -infinity);
	auto const next_positive = std::nextafter(0.0, infinity);

	return {
		{"negative bounded", {-3.75, -0.5}},
		{"negative point", quest_interval::point(-2.0)},
		{"signed zero", {-0.0, 0.0}},
		{"zero adjacent", {next_negative, next_positive}},
		{"crossing zero", {-1.25, 2.5}},
		{"positive point", quest_interval::point(0.1)},
		{"positive bounded", {0.2, 3.5}},
		{"negative unbounded", {-infinity, -2.0}},
		{"positive unbounded", {1.0, infinity}},
		{"whole real", {-infinity, infinity}},
	};
}

[[nodiscard]] inline auto finite_intervals() -> std::vector<interval_case>
{
	auto all_cases = representative_intervals();
	std::vector<interval_case> finite_cases;
	for (auto const& test_case : all_cases) {
		if (!test_case.value.is_empty() && std::isfinite(test_case.value.lower_unchecked()) &&
			std::isfinite(test_case.value.upper_unchecked())) {
			finite_cases.push_back(test_case);
		}
	}
	return finite_cases;
}

[[nodiscard]] inline auto nonzero_denominator_intervals() -> std::vector<interval_case>
{
	auto all_cases = representative_intervals();
	std::vector<interval_case> denominators;
	for (auto const& test_case : all_cases) {
		if (!test_case.value.is_empty() && !zero_in(test_case.value)) {
			denominators.push_back(test_case);
		}
	}
	return denominators;
}

[[nodiscard]] inline auto to_boost(quest_interval const& value) -> boost_interval
{
	REQUIRE_FALSE(value.is_empty());
	return {value.lower_unchecked(), value.upper_unchecked()};
}

[[nodiscard]] inline auto from_boost(boost_interval const& value) -> quest_interval
{
	if (boost::numeric::empty(value)) {
		return quest_interval::empty();
	}
	return {value.lower(), value.upper()};
}

inline void require_contains(quest_interval const& actual, double expected)
{
	INFO("expected scalar: " << expected);
	REQUIRE_FALSE(actual.is_empty());
	REQUIRE(actual.lower_unchecked() <= expected);
	REQUIRE(expected <= actual.upper_unchecked());
}

inline void require_contains(quest_interval const& actual, long double expected)
{
	INFO("expected long double scalar: " << static_cast<double>(expected));
	REQUIRE_FALSE(actual.is_empty());
	REQUIRE(static_cast<long double>(actual.lower_unchecked()) <= expected);
	REQUIRE(expected <= static_cast<long double>(actual.upper_unchecked()));
}

inline void require_contains(quest_interval const& actual, quest_interval const& expected)
{
	if (expected.is_empty()) {
		return;
	}

	INFO("expected interval: [" << expected.lower_unchecked() << ", "
							   << expected.upper_unchecked() << "]");
	REQUIRE_FALSE(actual.is_empty());
	REQUIRE(actual.lower_unchecked() <= expected.lower_unchecked());
	REQUIRE(expected.upper_unchecked() <= actual.upper_unchecked());
}

inline void require_contains(quest_interval const& actual, boost_interval const& expected)
{
	require_contains(actual, from_boost(expected));
}

inline void require_empty_propagates(quest_interval const& actual)
{
	REQUIRE(actual.is_empty());
}

} // namespace quest_qsvt::intervals::test_support

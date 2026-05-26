#include "support/interval_oracle.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <concepts>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace {

namespace its = quest_qsvt::intervals::test_support;

struct addition_oracle {
	static constexpr auto name = "addition";

	[[nodiscard]] static auto quest(its::quest_interval lhs, its::quest_interval rhs)
		-> its::quest_interval
	{
		return lhs + rhs;
	}

	[[nodiscard]] static auto boost(its::boost_interval lhs, its::boost_interval rhs)
		-> its::boost_interval
	{
		return lhs + rhs;
	}

	[[nodiscard]] static auto quest_interval_scalar(its::quest_interval lhs, double rhs)
		-> its::quest_interval
	{
		return lhs + rhs;
	}

	[[nodiscard]] static auto quest_scalar_interval(double lhs, its::quest_interval rhs)
		-> its::quest_interval
	{
		return lhs + rhs;
	}

	[[nodiscard]] static auto boost_interval_scalar(its::boost_interval lhs, its::boost_interval rhs)
		-> its::boost_interval
	{
		return lhs + rhs;
	}

	[[nodiscard]] static auto boost_scalar_interval(its::boost_interval lhs, its::boost_interval rhs)
		-> its::boost_interval
	{
		return lhs + rhs;
	}
};

struct subtraction_oracle {
	static constexpr auto name = "subtraction";

	[[nodiscard]] static auto quest(its::quest_interval lhs, its::quest_interval rhs)
		-> its::quest_interval
	{
		return lhs - rhs;
	}

	[[nodiscard]] static auto boost(its::boost_interval lhs, its::boost_interval rhs)
		-> its::boost_interval
	{
		return lhs - rhs;
	}

	[[nodiscard]] static auto quest_interval_scalar(its::quest_interval lhs, double rhs)
		-> its::quest_interval
	{
		return lhs - rhs;
	}

	[[nodiscard]] static auto quest_scalar_interval(double lhs, its::quest_interval rhs)
		-> its::quest_interval
	{
		return lhs - rhs;
	}

	[[nodiscard]] static auto boost_interval_scalar(its::boost_interval lhs, its::boost_interval rhs)
		-> its::boost_interval
	{
		return lhs - rhs;
	}

	[[nodiscard]] static auto boost_scalar_interval(its::boost_interval lhs, its::boost_interval rhs)
		-> its::boost_interval
	{
		return lhs - rhs;
	}
};

struct multiplication_oracle {
	static constexpr auto name = "multiplication";

	[[nodiscard]] static auto quest(its::quest_interval lhs, its::quest_interval rhs)
		-> its::quest_interval
	{
		return lhs * rhs;
	}

	[[nodiscard]] static auto boost(its::boost_interval lhs, its::boost_interval rhs)
		-> its::boost_interval
	{
		return lhs * rhs;
	}

	[[nodiscard]] static auto quest_interval_scalar(its::quest_interval lhs, double rhs)
		-> its::quest_interval
	{
		return lhs * rhs;
	}

	[[nodiscard]] static auto quest_scalar_interval(double lhs, its::quest_interval rhs)
		-> its::quest_interval
	{
		return lhs * rhs;
	}

	[[nodiscard]] static auto boost_interval_scalar(its::boost_interval lhs, its::boost_interval rhs)
		-> its::boost_interval
	{
		return lhs * rhs;
	}

	[[nodiscard]] static auto boost_scalar_interval(its::boost_interval lhs, its::boost_interval rhs)
		-> its::boost_interval
	{
		return lhs * rhs;
	}
};

struct division_oracle {
	static constexpr auto name = "division";

	[[nodiscard]] static auto quest(its::quest_interval lhs, its::quest_interval rhs)
		-> its::quest_interval
	{
		return lhs / rhs;
	}

	[[nodiscard]] static auto boost(its::boost_interval lhs, its::boost_interval rhs)
		-> its::boost_interval
	{
		return lhs / rhs;
	}
};

template <typename Operation>
void require_binary_operation_contains_boost_oracle(
	its::interval_case const& lhs_case, its::interval_case const& rhs_case)
{
	INFO("operation: " << Operation::name);
	INFO("lhs case: " << lhs_case.name);
	INFO("rhs case: " << rhs_case.name);

	auto const actual = Operation::quest(lhs_case.value, rhs_case.value);
	auto const expected = Operation::boost(its::to_boost(lhs_case.value), its::to_boost(rhs_case.value));

	its::require_contains(actual, expected);
}

template <typename Operation>
void require_scalar_operation_contains_boost_oracle(
	its::interval_case const& interval_case, double scalar)
{
	INFO("operation: " << Operation::name);
	INFO("interval case: " << interval_case.name);
	INFO("scalar: " << scalar);

	auto const boost_scalar = its::boost_interval{scalar, scalar};

	its::require_contains(
		Operation::quest_interval_scalar(interval_case.value, scalar),
		Operation::boost_interval_scalar(its::to_boost(interval_case.value), boost_scalar));
	its::require_contains(
		Operation::quest_scalar_interval(scalar, interval_case.value),
		Operation::boost_scalar_interval(boost_scalar, its::to_boost(interval_case.value)));
}

} // namespace

TEMPLATE_TEST_CASE("bare interval arithmetic contains Boost.Interval oracle results",
				   "[intervals][oracle]",
				   addition_oracle,
				   subtraction_oracle,
				   multiplication_oracle)
{
	auto rounding = its::active_rounding::create();
	REQUIRE(rounding);

	for (auto const& lhs : its::representative_intervals()) {
		for (auto const& rhs : its::representative_intervals()) {
			require_binary_operation_contains_boost_oracle<TestType>(lhs, rhs);
		}
	}
}

TEST_CASE("bare interval division contains Boost.Interval oracle results for nonzero denominators",
		  "[intervals][oracle]")
{
	auto rounding = its::active_rounding::create();
	REQUIRE(rounding);

	for (auto const& lhs : its::representative_intervals()) {
		for (auto const& rhs : its::nonzero_denominator_intervals()) {
			require_binary_operation_contains_boost_oracle<division_oracle>(lhs, rhs);
		}
	}
}

TEMPLATE_TEST_CASE("scalar interval arithmetic contains Boost.Interval oracle results",
				   "[intervals][oracle]",
				   addition_oracle,
				   subtraction_oracle,
				   multiplication_oracle)
{
	auto rounding = its::active_rounding::create();
	REQUIRE(rounding);

	for (auto const& test_case : its::representative_intervals()) {
		for (auto const scalar : {-2.0, -0.0, 0.1, 0.2, 2.0}) {
			require_scalar_operation_contains_boost_oracle<TestType>(test_case, scalar);
		}
	}
}

TEST_CASE("scalar interval division contains Boost.Interval oracle results for nonzero divisors",
		  "[intervals][oracle]")
{
	auto rounding = its::active_rounding::create();
	REQUIRE(rounding);

	for (auto const& test_case : its::representative_intervals()) {
		for (auto const scalar : {-2.0, 0.1, 0.2, 2.0}) {
			INFO("interval numerator case: " << test_case.name);
			INFO("scalar denominator: " << scalar);

			auto const actual = test_case.value / scalar;
			auto const expected = its::to_boost(test_case.value) / its::boost_interval{scalar, scalar};

			its::require_contains(actual, expected);
		}
	}

	for (auto const& denominator : its::nonzero_denominator_intervals()) {
		for (auto const scalar : {-2.0, 0.1, 0.2, 2.0}) {
			INFO("scalar numerator: " << scalar);
			INFO("denominator case: " << denominator.name);

			auto const actual = scalar / denominator.value;
			auto const expected = its::boost_interval{scalar, scalar} / its::to_boost(denominator.value);

			its::require_contains(actual, expected);
		}
	}
}

TEST_CASE("division by zero-containing denominator follows whole-real policy",
		  "[intervals][oracle]")
{
	auto rounding = its::active_rounding::create();
	REQUIRE(rounding);

	auto const infinity = std::numeric_limits<double>::infinity();
	auto const numerators = its::finite_intervals();
	auto const zero_crossing_denominators = std::vector<its::interval_case>{
		{"signed zero", {-0.0, 0.0}},
		{"zero adjacent", {std::nextafter(0.0, -infinity), std::nextafter(0.0, infinity)}},
		{"crossing zero", {-2.0, 3.0}},
	};

	for (auto const& numerator : numerators) {
		for (auto const& denominator : zero_crossing_denominators) {
			INFO("numerator case: " << numerator.name);
			INFO("denominator case: " << denominator.name);

			auto const actual = numerator.value / denominator.value;

			REQUIRE_FALSE(actual.is_empty());
			REQUIRE(actual.lower_unchecked() == -infinity);
			REQUIRE(actual.upper_unchecked() == infinity);
			its::require_contains(actual, -4.0);
			its::require_contains(actual, 0.0);
			its::require_contains(actual, 4.0);
		}
	}
}

TEST_CASE("elementary interval functions contain Boost.Interval oracle results",
		  "[intervals][oracle]")
{
	auto rounding = its::active_rounding::create();
	REQUIRE(rounding);

	for (auto const& test_case : its::representative_intervals()) {
		INFO("interval case: " << test_case.name);

		its::require_contains(
			quest_qsvt::intervals::abs(test_case.value),
			boost::numeric::abs(its::to_boost(test_case.value)));
		its::require_contains(
			quest_qsvt::intervals::exp(test_case.value),
			boost::numeric::exp(its::to_boost(test_case.value)));
	}

	for (auto const& test_case : its::representative_intervals()) {
		INFO("sqrt interval case: " << test_case.name);

		auto const actual = quest_qsvt::intervals::sqrt(test_case.value);
		if (test_case.value.upper_unchecked() < 0.0) {
			REQUIRE(actual.is_empty());
		} else {
			auto const domain = its::quest_interval{
				std::max(0.0, test_case.value.lower_unchecked()),
				test_case.value.upper_unchecked()};
			its::require_contains(actual, boost::numeric::sqrt(its::to_boost(domain)));
		}
	}

	for (auto const& test_case : its::representative_intervals()) {
		INFO("log interval case: " << test_case.name);

		auto const actual = quest_qsvt::intervals::log(test_case.value);
		if (test_case.value.upper_unchecked() <= 0.0) {
			REQUIRE(actual.is_empty());
		} else if (test_case.value.lower_unchecked() <= 0.0) {
			REQUIRE_FALSE(actual.is_empty());
			REQUIRE(actual.lower_unchecked() == -std::numeric_limits<double>::infinity());

			auto const positive_domain = its::quest_interval{
				std::nextafter(0.0, std::numeric_limits<double>::infinity()),
				test_case.value.upper_unchecked()};
			its::require_contains(
				actual, boost::numeric::log(its::to_boost(positive_domain)));
		} else {
			its::require_contains(
				actual, boost::numeric::log(its::to_boost(test_case.value)));
		}
	}
}

TEST_CASE("empty interval propagation matches existing operation semantics",
		  "[intervals][oracle]")
{
	auto rounding = its::active_rounding::create();
	REQUIRE(rounding);

	auto const empty = its::quest_interval::empty();
	auto const finite = its::quest_interval{-1.0, 2.0};
	auto const positive = its::quest_interval{0.25, 4.0};

	its::require_empty_propagates(empty + finite);
	its::require_empty_propagates(finite + empty);
	its::require_empty_propagates(empty - finite);
	its::require_empty_propagates(finite - empty);
	its::require_empty_propagates(empty * finite);
	its::require_empty_propagates(finite * empty);
	its::require_empty_propagates(empty / positive);
	its::require_empty_propagates(finite / empty);
	its::require_empty_propagates(quest_qsvt::intervals::abs(empty));
	its::require_empty_propagates(quest_qsvt::intervals::sqrt(empty));
	its::require_empty_propagates(quest_qsvt::intervals::exp(empty));
	its::require_empty_propagates(quest_qsvt::intervals::log(empty));
	its::require_empty_propagates(quest_qsvt::intervals::sqrt(its::quest_interval{-4.0, -1.0}));
	its::require_empty_propagates(quest_qsvt::intervals::log(its::quest_interval{-4.0, 0.0}));
}

TEST_CASE("non-exact decimal and scalar conversions are contained",
		  "[intervals][oracle]")
{
	auto rounding = its::active_rounding::create();
	REQUIRE(rounding);

	auto const decimal_sum = its::quest_interval::point(0.1) + its::quest_interval::point(0.2);
	its::require_contains(decimal_sum, 0.3);

	constexpr auto non_exact_integer = std::int64_t{9'007'199'254'740'993};
	auto const integer_interval = its::quest_interval::point(0.0) + non_exact_integer;
	REQUIRE_FALSE(integer_interval.singleton());
	its::require_contains(integer_interval, 9'007'199'254'740'993.0L);

	auto const long_double_value = std::nextafter(1.0L, 2.0L);
	auto const long_double_interval = its::quest_interval::point(0.0) + long_double_value;
	STATIC_REQUIRE(std::same_as<decltype(long_double_interval),
								quest_qsvt::intervals::interval<long double> const>);
	REQUIRE(long_double_interval.singleton());
	REQUIRE(long_double_interval.lower() == long_double_value);
}

#include "support/interval_oracle.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <limits>
#include <vector>

namespace {

namespace its = quest_qsvt::intervals::test_support;

struct addition_oracle {
	static constexpr auto name = "addition";

	[[nodiscard]] static auto quest(its::quest_interval lhs,
	                                its::quest_interval rhs)
			-> its::quest_interval {
		return lhs + rhs;
	}

	[[nodiscard]] static auto scalar(long double lhs, long double rhs)
			-> long double {
		return lhs + rhs;
	}

	[[nodiscard]] static auto endpoint_bounds(its::quest_interval lhs,
	                                          its::quest_interval rhs)
			-> std::array<long double, 2> {
		return {static_cast<long double>(lhs.lower_unchecked()) +
		            static_cast<long double>(rhs.lower_unchecked()),
		        static_cast<long double>(lhs.upper_unchecked()) +
		            static_cast<long double>(rhs.upper_unchecked())};
	}

	[[nodiscard]] static auto quest_interval_scalar(its::quest_interval lhs,
	                                                double rhs)
			-> its::quest_interval {
		return lhs + rhs;
	}

	[[nodiscard]] static auto quest_scalar_interval(double lhs,
	                                                its::quest_interval rhs)
			-> its::quest_interval {
		return lhs + rhs;
	}
};

struct subtraction_oracle {
	static constexpr auto name = "subtraction";

	[[nodiscard]] static auto quest(its::quest_interval lhs,
	                                its::quest_interval rhs)
			-> its::quest_interval {
		return lhs - rhs;
	}

	[[nodiscard]] static auto scalar(long double lhs, long double rhs)
			-> long double {
		return lhs - rhs;
	}

	[[nodiscard]] static auto endpoint_bounds(its::quest_interval lhs,
	                                          its::quest_interval rhs)
			-> std::array<long double, 2> {
		return {static_cast<long double>(lhs.lower_unchecked()) -
		            static_cast<long double>(rhs.upper_unchecked()),
		        static_cast<long double>(lhs.upper_unchecked()) -
		            static_cast<long double>(rhs.lower_unchecked())};
	}

	[[nodiscard]] static auto quest_interval_scalar(its::quest_interval lhs,
	                                                double rhs)
			-> its::quest_interval {
		return lhs - rhs;
	}

	[[nodiscard]] static auto quest_scalar_interval(double lhs,
	                                                its::quest_interval rhs)
			-> its::quest_interval {
		return lhs - rhs;
	}
};

struct multiplication_oracle {
	static constexpr auto name = "multiplication";

	[[nodiscard]] static auto quest(its::quest_interval lhs,
	                                its::quest_interval rhs)
			-> its::quest_interval {
		return lhs * rhs;
	}

	[[nodiscard]] static auto scalar(long double lhs, long double rhs)
			-> long double {
		return lhs * rhs;
	}

	[[nodiscard]] static auto endpoint_bounds(its::quest_interval lhs,
	                                          its::quest_interval rhs)
			-> std::array<long double, 4> {
		auto const lhs_lower = static_cast<long double>(lhs.lower_unchecked());
		auto const lhs_upper = static_cast<long double>(lhs.upper_unchecked());
		auto const rhs_lower = static_cast<long double>(rhs.lower_unchecked());
		auto const rhs_upper = static_cast<long double>(rhs.upper_unchecked());
		return {lhs_lower * rhs_lower, lhs_lower * rhs_upper, lhs_upper * rhs_lower,
		        lhs_upper * rhs_upper};
	}

	[[nodiscard]] static auto quest_interval_scalar(its::quest_interval lhs,
	                                                double rhs)
			-> its::quest_interval {
		return lhs * rhs;
	}

	[[nodiscard]] static auto quest_scalar_interval(double lhs,
	                                                its::quest_interval rhs)
			-> its::quest_interval {
		return lhs * rhs;
	}
};

struct division_oracle {
	static constexpr auto name = "division";

	[[nodiscard]] static auto quest(its::quest_interval lhs,
	                                its::quest_interval rhs)
			-> its::quest_interval {
		return lhs / rhs;
	}

	[[nodiscard]] static auto scalar(long double lhs, long double rhs)
			-> long double {
		return lhs / rhs;
	}

	[[nodiscard]] static auto endpoint_bounds(its::quest_interval lhs,
	                                          its::quest_interval rhs)
			-> std::array<long double, 4> {
		auto const lhs_lower = static_cast<long double>(lhs.lower_unchecked());
		auto const lhs_upper = static_cast<long double>(lhs.upper_unchecked());
		auto const rhs_lower = static_cast<long double>(rhs.lower_unchecked());
		auto const rhs_upper = static_cast<long double>(rhs.upper_unchecked());
		return {lhs_lower / rhs_lower, lhs_lower / rhs_upper, lhs_upper / rhs_lower,
		        lhs_upper / rhs_upper};
	}
};

[[nodiscard]] auto finite_samples(its::quest_interval value)
		-> std::vector<long double> {
	if (value.is_empty()) {
		return {};
	}

	auto samples = std::vector<long double>{};
	if (std::isfinite(value.lower_unchecked())) {
		samples.push_back(static_cast<long double>(value.lower_unchecked()));
	}
	if (std::isfinite(value.upper_unchecked())) {
		samples.push_back(static_cast<long double>(value.upper_unchecked()));
	}
	if (std::isfinite(value.lower_unchecked()) &&
	    std::isfinite(value.upper_unchecked())) {
		samples.push_back((static_cast<long double>(value.lower_unchecked()) +
		                   static_cast<long double>(value.upper_unchecked())) /
		                  2.0L);
	}
	if (value.lower_unchecked() <= 0.0 && 0.0 <= value.upper_unchecked()) {
		samples.push_back(0.0L);
	}
	if (value.lower_unchecked() <= 1.0 && 1.0 <= value.upper_unchecked()) {
		samples.push_back(1.0L);
	}
	if (value.lower_unchecked() <= -1.0 && -1.0 <= value.upper_unchecked()) {
		samples.push_back(-1.0L);
	}

	std::ranges::sort(samples);
	auto const last = std::ranges::unique(samples).begin();
	samples.erase(last, samples.end());
	return samples;
}

template <typename Operation>
void require_endpoint_formula_contained(its::quest_interval actual,
                                        its::quest_interval lhs,
                                        its::quest_interval rhs) {
	auto const candidates = Operation::endpoint_bounds(lhs, rhs);
	auto finite_candidates = std::vector<long double>{};
	for (auto const candidate : candidates) {
		if (std::isfinite(candidate)) {
			finite_candidates.push_back(candidate);
		}
	}

	if (finite_candidates.empty()) {
		return;
	}

	auto const [lower, upper] = std::ranges::minmax(finite_candidates);
	its::require_contains(actual, lower);
	its::require_contains(actual, upper);
}

template <typename Operation>
void require_sample_images_contained(its::quest_interval actual,
                                     its::quest_interval lhs,
                                     its::quest_interval rhs) {
	for (auto const lhs_sample : finite_samples(lhs)) {
		for (auto const rhs_sample : finite_samples(rhs)) {
			if constexpr (std::same_as<Operation, division_oracle>) {
				if (rhs_sample == 0.0L) {
					continue;
				}
			}

			auto const expected = Operation::scalar(lhs_sample, rhs_sample);
			if (std::isfinite(expected)) {
				its::require_contains(actual, expected);
			}
		}
	}
}

template <typename Operation>
void require_binary_contains_oracle(its::interval_case const& lhs_case,
                                    its::interval_case const& rhs_case) {
	INFO("operation: " << Operation::name);
	INFO("lhs case: " << lhs_case.name);
	INFO("rhs case: " << rhs_case.name);

	auto const actual = Operation::quest(lhs_case.value, rhs_case.value);

	REQUIRE_FALSE(actual.is_empty());
	REQUIRE(actual.lower_unchecked() <= actual.upper_unchecked());
	require_endpoint_formula_contained<Operation>(actual, lhs_case.value,
	                                              rhs_case.value);
	require_sample_images_contained<Operation>(actual, lhs_case.value,
	                                           rhs_case.value);
}

template <typename Operation>
void require_scalar_contains_oracle(its::interval_case const& interval_case,
                                    double scalar) {
	INFO("operation: " << Operation::name);
	INFO("interval case: " << interval_case.name);
	INFO("scalar: " << scalar);

	auto const scalar_interval = its::quest_interval::point(scalar);
	auto const interval_scalar =
			Operation::quest_interval_scalar(interval_case.value, scalar);
	auto const scalar_interval_result =
			Operation::quest_scalar_interval(scalar, interval_case.value);

	REQUIRE_FALSE(interval_scalar.is_empty());
	REQUIRE_FALSE(scalar_interval_result.is_empty());
	require_endpoint_formula_contained<Operation>(
			interval_scalar, interval_case.value, scalar_interval);
	require_sample_images_contained<Operation>(
			interval_scalar, interval_case.value, scalar_interval);

	if constexpr (std::same_as<Operation, addition_oracle> ||
	              std::same_as<Operation, multiplication_oracle>) {
		require_endpoint_formula_contained<Operation>(
				scalar_interval_result, interval_case.value, scalar_interval);
		require_sample_images_contained<Operation>(
				scalar_interval_result, interval_case.value, scalar_interval);
	} else {
		require_endpoint_formula_contained<Operation>(
				scalar_interval_result, scalar_interval, interval_case.value);
		require_sample_images_contained<Operation>(
				scalar_interval_result, scalar_interval, interval_case.value);
	}
}

}  // namespace

TEMPLATE_TEST_CASE(
		"bare interval arithmetic contains independent formula and sample oracles",
		"[intervals][oracle]",
		addition_oracle,
		subtraction_oracle,
		multiplication_oracle) {
	auto rounding = its::active_rounding::create();
	REQUIRE(rounding);

	for (auto const& lhs : its::representative_intervals()) {
		for (auto const& rhs : its::representative_intervals()) {
			require_binary_contains_oracle<TestType>(lhs, rhs);
		}
	}
}

TEST_CASE(
		"bare interval division contains independent formula and sample oracles "
		"for nonzero denominators",
		"[intervals][oracle]") {
	auto rounding = its::active_rounding::create();
	REQUIRE(rounding);

	for (auto const& lhs : its::representative_intervals()) {
		for (auto const& rhs : its::nonzero_denominator_intervals()) {
			require_binary_contains_oracle<division_oracle>(lhs, rhs);
		}
	}
}

TEMPLATE_TEST_CASE(
		"scalar interval arithmetic contains independent formula and sample "
		"oracles",
		"[intervals][oracle]",
		addition_oracle,
		subtraction_oracle,
		multiplication_oracle) {
	auto rounding = its::active_rounding::create();
	REQUIRE(rounding);

	for (auto const& test_case : its::representative_intervals()) {
		for (auto const scalar : {-2.0, -0.0, 0.1, 0.2, 2.0}) {
			require_scalar_contains_oracle<TestType>(test_case, scalar);
		}
	}
}

TEST_CASE(
		"scalar interval division contains independent formula and sample oracles "
		"for nonzero divisors",
		"[intervals][oracle]") {
	auto rounding = its::active_rounding::create();
	REQUIRE(rounding);

	for (auto const& test_case : its::representative_intervals()) {
		for (auto const scalar : {-2.0, 0.1, 0.2, 2.0}) {
			INFO("interval numerator case: " << test_case.name);
			INFO("scalar denominator: " << scalar);

			auto const actual = test_case.value / scalar;
			auto const scalar_interval = its::quest_interval::point(scalar);

			REQUIRE_FALSE(actual.is_empty());
			require_endpoint_formula_contained<division_oracle>(
					actual, test_case.value, scalar_interval);
			require_sample_images_contained<division_oracle>(actual, test_case.value,
			                                                 scalar_interval);
		}
	}

	for (auto const& denominator : its::nonzero_denominator_intervals()) {
		for (auto const scalar : {-2.0, 0.1, 0.2, 2.0}) {
			INFO("scalar numerator: " << scalar);
			INFO("denominator case: " << denominator.name);

			auto const actual = scalar / denominator.value;
			auto const scalar_interval = its::quest_interval::point(scalar);

			REQUIRE_FALSE(actual.is_empty());
			require_endpoint_formula_contained<division_oracle>(
					actual, scalar_interval, denominator.value);
			require_sample_images_contained<division_oracle>(actual, scalar_interval,
			                                                 denominator.value);
		}
	}
}

TEST_CASE("division by zero-containing denominator follows whole-real policy",
          "[intervals][oracle]") {
	auto rounding = its::active_rounding::create();
	REQUIRE(rounding);

	auto const infinity = std::numeric_limits<double>::infinity();
	auto const numerators = its::finite_intervals();
	auto const zero_crossing_denominators = std::vector<its::interval_case>{
			{"signed zero", {-0.0, 0.0}},
			{"zero adjacent",
	     {std::nextafter(0.0, -infinity), std::nextafter(0.0, infinity)}},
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

TEST_CASE("elementary interval functions contain independent scalar images",
          "[intervals][oracle]") {
	auto rounding = its::active_rounding::create();
	REQUIRE(rounding);

	for (auto const& test_case : its::representative_intervals()) {
		INFO("interval case: " << test_case.name);

		auto const actual_abs = quest_qsvt::intervals::abs(test_case.value);
		auto const actual_exp = quest_qsvt::intervals::exp(test_case.value);

		REQUIRE_FALSE(actual_abs.is_empty());
		REQUIRE_FALSE(actual_exp.is_empty());
		REQUIRE(actual_abs.lower_unchecked() >= 0.0);
		REQUIRE(actual_exp.lower_unchecked() >= 0.0);

		for (auto const sample : finite_samples(test_case.value)) {
			its::require_contains(actual_abs, std::fabs(sample));
			its::require_contains(actual_exp, std::exp(sample));
		}
	}

	for (auto const& test_case : its::representative_intervals()) {
		INFO("sqrt interval case: " << test_case.name);

		auto const actual = quest_qsvt::intervals::sqrt(test_case.value);
		if (test_case.value.upper_unchecked() < 0.0) {
			REQUIRE(actual.is_empty());
		} else {
			REQUIRE_FALSE(actual.is_empty());
			REQUIRE(actual.lower_unchecked() >= 0.0);
			if (test_case.value.lower_unchecked() <= 0.0) {
				its::require_contains(actual, 0.0);
			}
			for (auto const sample : finite_samples(test_case.value)) {
				if (sample >= 0.0L) {
					its::require_contains(actual, std::sqrt(sample));
				}
			}
		}
	}

	for (auto const& test_case : its::representative_intervals()) {
		INFO("log interval case: " << test_case.name);

		auto const actual = quest_qsvt::intervals::log(test_case.value);
		if (test_case.value.upper_unchecked() <= 0.0) {
			REQUIRE(actual.is_empty());
		} else {
			REQUIRE_FALSE(actual.is_empty());
			if (test_case.value.lower_unchecked() <= 0.0) {
				REQUIRE(actual.lower_unchecked() ==
				        -std::numeric_limits<double>::infinity());
			}
			for (auto const sample : finite_samples(test_case.value)) {
				if (sample > 0.0L) {
					its::require_contains(actual, std::log(sample));
				}
			}
		}
	}
}

TEST_CASE("empty interval propagation matches existing operation semantics",
          "[intervals][oracle]") {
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
	its::require_empty_propagates(
			quest_qsvt::intervals::sqrt(its::quest_interval{-4.0, -1.0}));
	its::require_empty_propagates(
			quest_qsvt::intervals::log(its::quest_interval{-4.0, 0.0}));
}

TEST_CASE("non-exact decimal and scalar conversions are contained",
          "[intervals][oracle]") {
	auto rounding = its::active_rounding::create();
	REQUIRE(rounding);

	auto const decimal_sum =
			its::quest_interval::point(0.1) + its::quest_interval::point(0.2);
	its::require_contains(decimal_sum, 0.3);

	constexpr auto non_exact_integer = std::int64_t{9'007'199'254'740'993};
	auto const integer_interval =
			its::quest_interval::point(0.0) + non_exact_integer;
	REQUIRE_FALSE(integer_interval.singleton());
	its::require_contains(integer_interval, 9'007'199'254'740'993.0L);

	auto const long_double_value = std::nextafter(1.0L, 2.0L);
	auto const long_double_interval =
			its::quest_interval::point(0.0) + long_double_value;
	STATIC_REQUIRE(
			std::same_as<decltype(long_double_interval),
	                 quest_qsvt::intervals::interval<long double> const>);
	REQUIRE(long_double_interval.singleton());
	REQUIRE(long_double_interval.lower() == long_double_value);
}

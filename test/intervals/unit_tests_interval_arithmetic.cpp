#include <intervals/arithmetic.hpp>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <type_traits>

TEST_CASE("interval arithmetic supports unary plus and minus", "[intervals]") {
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::same_interval;

	auto const x = interval<double>{-1.25, 3.5};

	REQUIRE(same_interval(+x, x));
	REQUIRE(same_interval(-x, interval<double>{-3.5, 1.25}));
	REQUIRE((-interval<double>::empty()).is_empty());
}

TEST_CASE("interval arithmetic adds intervals and scalar endpoints",
          "[intervals]") {
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::same_interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const x = interval<double>{1.0, 2.0};
	auto const y = interval<double>{3.0, 5.0};

	REQUIRE(same_interval(x + y, interval<double>{4.0, 7.0}));
	REQUIRE(same_interval(x + 2, interval<double>{3.0, 4.0}));
	REQUIRE(same_interval(2 + x, interval<double>{3.0, 4.0}));
}

TEST_CASE("interval arithmetic supports same-endpoint compound assignment",
          "[intervals]") {
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::same_interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto value = interval<double>{2.0, 3.0};
	value += interval<double>{0.5, 1.0};
	REQUIRE(same_interval(value, interval<double>{2.5, 4.0}));

	value -= interval<double>{0.5, 1.0};
	REQUIRE(value.contains(interval<double>{1.5, 3.5}));

	value *= interval<double>{-2.0, 4.0};
	REQUIRE(value.contains(interval<double>{-7.0, 14.0}));

	value /= interval<double>{2.0, 4.0};
	REQUIRE(value.contains(interval<double>{-3.5, 7.0}));

	value += 1.0;
	REQUIRE(value.contains(interval<double>{-2.5, 8.0}));

	value *= 2.0;
	REQUIRE(value.contains(interval<double>{-5.0, 16.0}));
}

TEST_CASE("interval arithmetic subtracts intervals and scalar endpoints",
          "[intervals]") {
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::same_interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const x = interval<double>{4.0, 8.0};
	auto const y = interval<double>{1.0, 3.0};

	REQUIRE(same_interval(x - y, interval<double>{1.0, 7.0}));
	REQUIRE(same_interval(x - 2.0, interval<double>{2.0, 6.0}));
	REQUIRE(same_interval(10.0 - y, interval<double>{7.0, 9.0}));
}

TEST_CASE("interval arithmetic multiplies intervals across sign cases",
          "[intervals]") {
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::same_interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	REQUIRE(same_interval(interval<double>{2.0, 3.0} * interval<double>{4.0, 5.0},
	                      interval<double>{8.0, 15.0}));
	REQUIRE(
			same_interval(interval<double>{-3.0, -2.0} * interval<double>{4.0, 5.0},
	                  interval<double>{-15.0, -8.0}));
	REQUIRE(
			same_interval(interval<double>{-2.0, 3.0} * interval<double>{-5.0, 7.0},
	                  interval<double>{-15.0, 21.0}));
	REQUIRE(same_interval(interval<double>{-2.0, 3.0} * 2.0,
	                      interval<double>{-4.0, 6.0}));
	REQUIRE(same_interval(2.0 * interval<double>{-2.0, 3.0},
	                      interval<double>{-4.0, 6.0}));
}

TEST_CASE(
		"interval arithmetic divides by nonzero intervals and scalar endpoints",
		"[intervals]") {
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::same_interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const quotient = interval<double>{2.0, 6.0} / interval<double>{2.0, 4.0};
	REQUIRE(quotient.contains(interval<double>{0.5, 3.0}));

	REQUIRE(same_interval(interval<double>{2.0, 6.0} / 2.0,
	                      interval<double>{1.0, 3.0}));

	auto const scalar_quotient = 8.0 / interval<double>{2.0, 4.0};
	REQUIRE(scalar_quotient.contains(interval<double>{2.0, 4.0}));

	auto const negative_denominator =
			interval<double>{2.0, 6.0} / interval<double>{-4.0, -2.0};
	REQUIRE(negative_denominator.contains(interval<double>{-3.0, -0.5}));
}

TEST_CASE(
		"interval division by zero-containing denominator returns unbounded "
		"interval",
		"[intervals]") {
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::same_interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const quotient =
			interval<double>{1.0, 2.0} / interval<double>{-1.0, 1.0};

	REQUIRE(std::isinf(quotient.lower()));
	REQUIRE(std::isinf(quotient.upper()));
	REQUIRE(quotient.lower() < 0.0);
	REQUIRE(quotient.upper() > 0.0);

	auto const singleton_zero =
			interval<double>{1.0, 2.0} / interval<double>::point(0.0);
	REQUIRE(std::isinf(singleton_zero.lower()));
	REQUIRE(std::isinf(singleton_zero.upper()));
	REQUIRE(singleton_zero.lower() < 0.0);
	REQUIRE(singleton_zero.upper() > 0.0);
}

TEST_CASE("interval arithmetic handles unbounded operands", "[intervals]") {
	using quest_qsvt::intervals::interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const infinity = std::numeric_limits<double>::infinity();

	auto const finite_plus_unbounded =
			interval<double>{1.0, 2.0} + interval<double>{-infinity, 5.0};
	REQUIRE(std::isinf(finite_plus_unbounded.lower()));
	REQUIRE(finite_plus_unbounded.lower() < 0.0);
	REQUIRE(finite_plus_unbounded.upper() == 7.0);

	auto const zero_times_unbounded =
			interval<double>::point(0.0) * interval<double>{-infinity, infinity};
	REQUIRE(same_interval(zero_times_unbounded, interval<double>::point(0.0)));

	auto const crossing_times_unbounded =
			interval<double>{-1.0, 1.0} * interval<double>{-infinity, infinity};
	REQUIRE(std::isinf(crossing_times_unbounded.lower()));
	REQUIRE(std::isinf(crossing_times_unbounded.upper()));
	REQUIRE(crossing_times_unbounded.lower() < 0.0);
	REQUIRE(crossing_times_unbounded.upper() > 0.0);
}

TEST_CASE("empty intervals are absorbing for arithmetic", "[intervals]") {
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::same_interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const empty = interval<double>::empty();
	auto const x = interval<double>{1.0, 2.0};

	REQUIRE((empty + x).is_empty());
	REQUIRE((x - empty).is_empty());
	REQUIRE((empty * x).is_empty());
	REQUIRE((empty / interval<double>{-1.0, 1.0}).is_empty());
	REQUIRE((x / empty).is_empty());
}

TEST_CASE("interval arithmetic encloses inexact decimal addition",
          "[intervals]") {
	using quest_qsvt::intervals::interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const sum = interval<double>::point(0.1) + interval<double>::point(0.2);

	REQUIRE(sum.contains(0.3));
	REQUIRE(sum.lower() <= 0.3);
	REQUIRE(0.3 <= sum.upper());
	REQUIRE(sum.lower() <= sum.upper());
}

TEST_CASE("interval scalar overloads enclose non-exact scalar conversions",
          "[intervals]") {
	using quest_qsvt::intervals::interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	constexpr auto non_exact_integer = 9'007'199'254'740'993LL;
	auto const integer_sum = interval<double>::point(0.0) + non_exact_integer;

	STATIC_REQUIRE(std::same_as<decltype(integer_sum), interval<double> const>);
	REQUIRE_FALSE(integer_sum.singleton());
	REQUIRE(integer_sum.lower() <= 9'007'199'254'740'992.0);
	REQUIRE(9'007'199'254'740'994.0 <= integer_sum.upper());

	auto const long_double_value = std::nextafter(1.0L, 2.0L);
	auto const long_double_sum = interval<double>::point(0.0) + long_double_value;

	STATIC_REQUIRE(
			std::same_as<decltype(long_double_sum), interval<long double> const>);
	REQUIRE(long_double_sum.singleton());
	REQUIRE(long_double_sum.lower() == long_double_value);
}

TEST_CASE(
		"mixed endpoint interval arithmetic returns the supported common endpoint",
		"[intervals]") {
	using quest_qsvt::intervals::interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const single_precision = interval<float>{1.0F, 2.0F};
	auto const double_precision = interval<double>{0.5, 1.25};

	auto const sum = single_precision + double_precision;
	STATIC_REQUIRE(std::same_as<decltype(sum), interval<double> const>);
	REQUIRE(same_interval(sum, interval<double>{1.5, 3.25}));

	auto const product = single_precision * double_precision;
	STATIC_REQUIRE(std::same_as<decltype(product), interval<double> const>);
	REQUIRE(same_interval(product, interval<double>{0.5, 2.5}));
}

TEST_CASE("scalar interval arithmetic uses the supported common endpoint",
          "[intervals]") {
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::same_interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const promoted = interval<float>{1.0F, 2.0F} + 0.25;
	STATIC_REQUIRE(std::same_as<decltype(promoted), interval<double> const>);
	REQUIRE(same_interval(promoted, interval<double>{1.25, 2.25}));

	auto const long_double_value = std::nextafter(1.0L, 2.0L);
	auto const long_double_sum = interval<double>::point(0.0) + long_double_value;
	STATIC_REQUIRE(
			std::same_as<decltype(long_double_sum), interval<long double> const>);
	REQUIRE(long_double_sum.singleton());
	REQUIRE(long_double_sum.lower() == long_double_value);
}

TEST_CASE("interval reciprocal, powers, and measurements cover sign cases",
          "[intervals]") {
	using quest_qsvt::intervals::cube;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::magnitude;
	using quest_qsvt::intervals::mignitude;
	using quest_qsvt::intervals::pow;
	using quest_qsvt::intervals::radius;
	using quest_qsvt::intervals::reciprocal;
	using quest_qsvt::intervals::same_interval;
	using quest_qsvt::intervals::square;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const reciprocal_result = reciprocal(interval<double>{2.0, 4.0});
	REQUIRE(reciprocal_result.contains(interval<double>{0.25, 0.5}));

	auto const reciprocal_crossing_zero = reciprocal(interval<double>{-1.0, 1.0});
	REQUIRE(std::isinf(reciprocal_crossing_zero.lower()));
	REQUIRE(std::isinf(reciprocal_crossing_zero.upper()));

	REQUIRE(same_interval(square(interval<double>{-2.0, 3.0}),
	                      interval<double>{0.0, 9.0}));
	REQUIRE(same_interval(cube(interval<double>{-2.0, 3.0}),
	                      interval<double>{-8.0, 27.0}));
	REQUIRE(same_interval(pow(interval<double>{-2.0, 3.0}, 0),
	                      interval<double>::point(1.0)));
	REQUIRE(same_interval(pow(interval<double>{-2.0, 3.0}, 2),
	                      interval<double>{0.0, 9.0}));
	REQUIRE(pow(interval<double>{2.0, 4.0}, -1)
	            .contains(interval<double>{0.25, 0.5}));

	auto const x = interval<double>{-2.0, 5.0};
	REQUIRE(radius(x) == 3.5);
	REQUIRE(magnitude(x) == 5.0);
	REQUIRE(mignitude(x) == 0.0);
	REQUIRE(mignitude(interval<double>{2.0, 5.0}) == 2.0);
}

TEST_CASE("interval radius avoids overflow for symmetric maximum finite bounds",
          "[intervals]") {
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::radius;

	constexpr auto max = std::numeric_limits<double>::max();
	auto const x = interval<double>{-max, max};

	REQUIRE(std::isfinite(radius(x)));
	REQUIRE(radius(x) == max);
}

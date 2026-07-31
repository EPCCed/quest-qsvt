#include <intervals/decorated_arithmetic.hpp>
#include <intervals/decorated_math.hpp>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <numbers>

TEST_CASE(
		"same_decorated_interval preserves structural equality for canonical "
		"decorations",
		"[intervals]") {
	using quest_qsvt::intervals::decorated_interval;
	using quest_qsvt::intervals::decoration;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::same_decorated_interval;
	using quest_qsvt::intervals::same_interval;

	auto const x =
			decorated_interval<double>{interval<double>{1.0, 2.0}, decoration::dac};
	REQUIRE(same_decorated_interval(
			x,
			decorated_interval<double>{interval<double>{1.0, 2.0}, decoration::dac}));
	REQUIRE_FALSE(same_decorated_interval(
			x,
			decorated_interval<double>{interval<double>{1.0, 2.0}, decoration::def}));
	REQUIRE(same_decorated_interval(
			decorated_interval<double>{interval<double>::empty(), decoration::com},
			decorated_interval<double>{interval<double>::empty(), decoration::trv}));
}

TEST_CASE(
		"decorated interval addition and multiplication propagate minimum "
		"decorations",
		"[intervals]") {
	using quest_qsvt::intervals::decorated_interval;
	using quest_qsvt::intervals::decoration;
	using quest_qsvt::intervals::interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const x =
			decorated_interval<double>{interval<double>{1.0, 2.0}, decoration::com};
	auto const y =
			decorated_interval<double>{interval<double>{3.0, 5.0}, decoration::def};
	auto const z =
			decorated_interval<double>{interval<double>{-2.0, 4.0}, decoration::dac};

	auto const sum = x + y;
	REQUIRE(same_interval(sum.bare(), interval<double>{4.0, 7.0}));
	REQUIRE(sum.decoration_value() == decoration::def);

	auto const product = y * z;
	REQUIRE(same_interval(product.bare(), interval<double>{-10.0, 20.0}));
	REQUIRE(product.decoration_value() == decoration::def);
}

TEST_CASE(
		"decorated interval division by zero-containing denominator lowers to "
		"trivial",
		"[intervals]") {
	using quest_qsvt::intervals::decorated_interval;
	using quest_qsvt::intervals::decoration;
	using quest_qsvt::intervals::interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const numerator =
			decorated_interval<double>{interval<double>{1.0, 2.0}, decoration::com};
	auto const denominator =
			decorated_interval<double>{interval<double>{-1.0, 1.0}, decoration::com};
	auto const quotient = numerator / denominator;

	REQUIRE(std::isinf(quotient.bare().lower()));
	REQUIRE(std::isinf(quotient.bare().upper()));
	REQUIRE(quotient.bare().lower() < 0.0);
	REQUIRE(quotient.bare().upper() > 0.0);
	REQUIRE(quotient.decoration_value() == decoration::trv);
}

TEST_CASE(
		"decorated interval division by zero-containing denominator does not "
		"require rounding guard",
		"[intervals]") {
	using quest_qsvt::intervals::decorated_interval;
	using quest_qsvt::intervals::decoration;
	using quest_qsvt::intervals::interval;

	auto const numerator =
			decorated_interval<double>{interval<double>{1.0, 2.0}, decoration::com};
	auto const denominator =
			decorated_interval<double>{interval<double>{-1.0, 1.0}, decoration::dac};
	auto const quotient = numerator / denominator;

	REQUIRE(std::isinf(quotient.bare().lower()));
	REQUIRE(std::isinf(quotient.bare().upper()));
	REQUIRE(quotient.decoration_value() == decoration::trv);
}

TEST_CASE(
		"decorated interval NaI propagates without reading invalid bare bounds",
		"[intervals]") {
	using quest_qsvt::intervals::decorated_interval;
	using quest_qsvt::intervals::decoration;
	using quest_qsvt::intervals::interval;

	auto const nai = decorated_interval<double>::nai();
	auto const x =
			decorated_interval<double>{interval<double>{1.0, 2.0}, decoration::com};

	REQUIRE((+nai).is_nai());
	REQUIRE((-nai).is_nai());
	REQUIRE((nai + x).is_nai());
	REQUIRE((x - nai).is_nai());
	REQUIRE((nai * x).is_nai());
	REQUIRE((x / nai).is_nai());
}

TEST_CASE(
		"decorated reciprocal, powers, and sign-safe powers propagate decorations",
		"[intervals]") {
	using quest_qsvt::intervals::cube;
	using quest_qsvt::intervals::decorated_interval;
	using quest_qsvt::intervals::decoration;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::pow;
	using quest_qsvt::intervals::reciprocal;
	using quest_qsvt::intervals::same_interval;
	using quest_qsvt::intervals::square;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const x =
			decorated_interval<double>{interval<double>{2.0, 4.0}, decoration::dac};
	auto const reciprocal_result = reciprocal(x);
	REQUIRE(reciprocal_result.bare().contains(interval<double>{0.25, 0.5}));
	REQUIRE(reciprocal_result.decoration_value() == decoration::dac);

	auto const crossing_zero = reciprocal(
			decorated_interval<double>{interval<double>{-1.0, 1.0}, decoration::com});
	REQUIRE(std::isinf(crossing_zero.bare().lower()));
	REQUIRE(std::isinf(crossing_zero.bare().upper()));
	REQUIRE(crossing_zero.decoration_value() == decoration::trv);

	auto const square_result = square(
			decorated_interval<double>{interval<double>{-2.0, 3.0}, decoration::def});
	REQUIRE(same_interval(square_result.bare(), interval<double>{0.0, 9.0}));
	REQUIRE(square_result.decoration_value() == decoration::def);

	auto const cube_result = cube(x);
	REQUIRE(same_interval(cube_result.bare(), interval<double>{8.0, 64.0}));
	REQUIRE(cube_result.decoration_value() == decoration::dac);

	REQUIRE(same_interval(pow(x, 0).bare(), interval<double>::point(1.0)));
	REQUIRE(pow(x, -1).bare().contains(interval<double>{0.25, 0.5}));
	REQUIRE(reciprocal(decorated_interval<double>::nai()).is_nai());
}

TEST_CASE(
		"decorated elementary functions lower decorations on domain violations",
		"[intervals]") {
	using quest_qsvt::intervals::decorated_interval;
	using quest_qsvt::intervals::decoration;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::log;
	using quest_qsvt::intervals::same_interval;
	using quest_qsvt::intervals::sqrt;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const sqrt_domain_crossing = sqrt(
			decorated_interval<double>{interval<double>{-1.0, 4.0}, decoration::com});
	REQUIRE(
			same_interval(sqrt_domain_crossing.bare(), interval<double>{0.0, 2.0}));
	REQUIRE(sqrt_domain_crossing.decoration_value() == decoration::trv);

	auto const sqrt_inside = sqrt(
			decorated_interval<double>{interval<double>{1.0, 4.0}, decoration::dac});
	REQUIRE(same_interval(sqrt_inside.bare(), interval<double>{1.0, 2.0}));
	REQUIRE(sqrt_inside.decoration_value() == decoration::dac);

	auto const log_domain_crossing = log(
			decorated_interval<double>{interval<double>{0.0, 1.0}, decoration::com});
	REQUIRE(log_domain_crossing.decoration_value() == decoration::trv);
	REQUIRE(std::isinf(log_domain_crossing.bare().lower()));

	REQUIRE(sqrt(decorated_interval<double>::nai()).is_nai());
}

TEST_CASE(
		"decorated expanded elementary functions propagate NaI and conservative "
		"decorations",
		"[intervals]") {
	using quest_qsvt::intervals::acos;
	using quest_qsvt::intervals::asin;
	using quest_qsvt::intervals::atan;
	using quest_qsvt::intervals::cbrt;
	using quest_qsvt::intervals::ceil;
	using quest_qsvt::intervals::cos;
	using quest_qsvt::intervals::decorated_interval;
	using quest_qsvt::intervals::decoration;
	using quest_qsvt::intervals::floor;
	using quest_qsvt::intervals::frac;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::round;
	using quest_qsvt::intervals::same_interval;
	using quest_qsvt::intervals::sin;
	using quest_qsvt::intervals::tan;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const dac_value = decorated_interval<double>{
			interval<double>{-0.25, 0.25}, decoration::dac};
	REQUIRE(cbrt(dac_value).decoration_value() == decoration::dac);
	REQUIRE(floor(dac_value).decoration_value() == decoration::dac);
	REQUIRE(ceil(dac_value).decoration_value() == decoration::dac);
	REQUIRE(round(dac_value).decoration_value() == decoration::dac);
	REQUIRE(frac(dac_value).decoration_value() == decoration::dac);
	REQUIRE(atan(dac_value).decoration_value() == decoration::dac);
	REQUIRE(sin(dac_value).decoration_value() == decoration::dac);
	REQUIRE(cos(dac_value).decoration_value() == decoration::dac);
	REQUIRE(tan(dac_value).decoration_value() == decoration::dac);

	auto const asin_crossing = asin(
			decorated_interval<double>{interval<double>{-2.0, 0.5}, decoration::com});
	REQUIRE(asin_crossing.decoration_value() == decoration::trv);
	REQUIRE(asin_crossing.bare().contains(-std::numbers::pi_v<double> / 2.0));

	auto const acos_outside = acos(
			decorated_interval<double>{interval<double>{1.25, 2.0}, decoration::com});
	REQUIRE(acos_outside.bare().is_empty());
	REQUIRE(acos_outside.decoration_value() == decoration::trv);

	auto const tan_crossing_pole = tan(
			decorated_interval<double>{interval<double>{1.5, 1.6}, decoration::com});
	REQUIRE(std::isinf(tan_crossing_pole.bare().lower()));
	REQUIRE(std::isinf(tan_crossing_pole.bare().upper()));
	REQUIRE(tan_crossing_pole.decoration_value() == decoration::trv);

	REQUIRE(same_interval(round(dac_value).bare(), interval<double>{-0.0, 0.0}));
	REQUIRE(cbrt(decorated_interval<double>::nai()).is_nai());
	REQUIRE(asin(decorated_interval<double>::nai()).is_nai());
	REQUIRE(tan(decorated_interval<double>::nai()).is_nai());
}

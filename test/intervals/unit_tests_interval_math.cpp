#include <intervals/math.hpp>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <numbers>

TEST_CASE("interval abs covers sign cases and empty input", "[intervals]") {
	using quest_qsvt::intervals::abs;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::same_interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	REQUIRE(same_interval(abs(interval<double>{1.0, 3.0}),
	                      interval<double>{1.0, 3.0}));
	REQUIRE(same_interval(abs(interval<double>{-3.0, -2.0}),
	                      interval<double>{2.0, 3.0}));
	REQUIRE(same_interval(abs(interval<double>{-2.0, 3.0}),
	                      interval<double>{0.0, 3.0}));
	REQUIRE(same_interval(abs(interval<double>{-4.0, 3.0}),
	                      interval<double>{0.0, 4.0}));
	REQUIRE(abs(interval<double>::empty()).is_empty());
}

TEST_CASE("interval sqrt clamps lower domain and encloses inexact roots",
          "[intervals]") {
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::same_interval;
	using quest_qsvt::intervals::sqrt;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const clamped = sqrt(interval<double>{-1.0, 4.0});
	REQUIRE(same_interval(clamped, interval<double>{0.0, 2.0}));

	REQUIRE(sqrt(interval<double>{-4.0, -1.0}).is_empty());
	REQUIRE(sqrt(interval<double>::empty()).is_empty());

	auto const root_two = sqrt(interval<double>{2.0, 2.0});
	REQUIRE(root_two.contains(std::sqrt(2.0)));
	REQUIRE(root_two.lower() <= root_two.upper());
}

TEST_CASE("interval exp and log apply monotone outward rounding with domains",
          "[intervals]") {
	using quest_qsvt::intervals::exp;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::log;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const exp_result = exp(interval<double>{0.0, 1.0});
	REQUIRE(exp_result.contains(interval<double>{1.0, std::exp(1.0)}));

	auto const log_result = log(interval<double>{1.0, std::exp(1.0)});
	REQUIRE(log_result.contains(interval<double>{0.0, 1.0}));

	auto const clamped = log(interval<double>{-1.0, std::exp(1.0)});
	REQUIRE(std::isinf(clamped.lower()));
	REQUIRE(clamped.lower() < 0.0);
	REQUIRE(clamped.upper() >= 1.0);

	REQUIRE(log(interval<double>{-2.0, 0.0}).is_empty());
	REQUIRE(log(interval<double>::empty()).is_empty());
	REQUIRE(exp(interval<double>::empty()).is_empty());
}

TEST_CASE(
		"interval cbrt and integer rounding functions preserve containment and "
		"empties",
		"[intervals]") {
	using quest_qsvt::intervals::cbrt;
	using quest_qsvt::intervals::ceil;
	using quest_qsvt::intervals::floor;
	using quest_qsvt::intervals::frac;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::round;
	using quest_qsvt::intervals::same_interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const cube_root = cbrt(interval<double>{-8.0, 27.0});
	REQUIRE(cube_root.contains(interval<double>{-2.0, 3.0}));
	REQUIRE(cbrt(interval<double>{2.0, 2.0}).contains(std::cbrt(2.0)));

	REQUIRE(same_interval(floor(interval<double>{-1.25, 2.75}),
	                      interval<double>{-2.0, 2.0}));
	REQUIRE(same_interval(ceil(interval<double>{-1.25, 2.75}),
	                      interval<double>{-1.0, 3.0}));
	REQUIRE(same_interval(round(interval<double>{-1.5, 2.5}),
	                      interval<double>{-2.0, 3.0}));

	auto const narrow_fraction = frac(interval<double>{2.25, 2.75});
	REQUIRE(narrow_fraction.contains(interval<double>{0.25, 0.75}));
	REQUIRE(same_interval(frac(interval<double>{-1.75, -1.25}),
	                      interval<double>{0.25, 0.75}));
	REQUIRE(same_interval(frac(interval<double>{0.75, 1.25}),
	                      interval<double>{0.0, 1.0}));
	REQUIRE(same_interval(frac(interval<double>{4.0, 5.0}),
	                      interval<double>{0.0, 1.0}));

	REQUIRE(cbrt(interval<double>::empty()).is_empty());
	REQUIRE(floor(interval<double>::empty()).is_empty());
	REQUIRE(ceil(interval<double>::empty()).is_empty());
	REQUIRE(round(interval<double>::empty()).is_empty());
	REQUIRE(frac(interval<double>::empty()).is_empty());
}

TEST_CASE("interval inverse trig functions clamp natural domains",
          "[intervals]") {
	using quest_qsvt::intervals::acos;
	using quest_qsvt::intervals::asin;
	using quest_qsvt::intervals::atan;
	using quest_qsvt::intervals::interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const asin_clamped = asin(interval<double>{-2.0, 0.5});
	REQUIRE(asin_clamped.contains(-std::numbers::pi_v<double> / 2.0));
	REQUIRE(asin_clamped.contains(std::asin(0.5)));

	auto const acos_clamped = acos(interval<double>{0.5, 2.0});
	REQUIRE(acos_clamped.contains(0.0));
	REQUIRE(acos_clamped.contains(std::acos(0.5)));

	auto const atan_result = atan(interval<double>{-1.0, 1.0});
	REQUIRE(atan_result.contains(-std::numbers::pi_v<double> / 4.0));
	REQUIRE(atan_result.contains(std::numbers::pi_v<double> / 4.0));

	REQUIRE(asin(interval<double>{1.25, 2.0}).is_empty());
	REQUIRE(acos(interval<double>{-2.0, -1.25}).is_empty());
	REQUIRE(asin(interval<double>::empty()).is_empty());
	REQUIRE(acos(interval<double>::empty()).is_empty());
	REQUIRE(atan(interval<double>::empty()).is_empty());
}

TEST_CASE("interval periodic trig functions enclose extrema and tangent poles",
          "[intervals]") {
	using quest_qsvt::intervals::cos;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::same_interval;
	using quest_qsvt::intervals::sin;
	using quest_qsvt::intervals::tan;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const quarter_turn = std::numbers::pi_v<double> / 2.0;
	auto const sine_extremum =
			sin(interval<double>{quarter_turn - 0.01, quarter_turn + 0.01});
	REQUIRE(sine_extremum.contains(1.0));
	REQUIRE(sine_extremum.upper() == 1.0);

	auto const cosine_extremum = cos(interval<double>{
			std::numbers::pi_v<double> - 0.01, std::numbers::pi_v<double> + 0.01});
	REQUIRE(cosine_extremum.contains(-1.0));
	REQUIRE(cosine_extremum.lower() == -1.0);

	REQUIRE(same_interval(sin(interval<double>{-10.0, 10.0}),
	                      interval<double>{-1.0, 1.0}));
	REQUIRE(same_interval(cos(interval<double>{-10.0, 10.0}),
	                      interval<double>{-1.0, 1.0}));

	auto const tangent_monotone = tan(interval<double>{-0.25, 0.25});
	REQUIRE(tangent_monotone.contains(std::tan(-0.25)));
	REQUIRE(tangent_monotone.contains(std::tan(0.25)));

	auto const tangent_pole =
			tan(interval<double>{quarter_turn - 0.01, quarter_turn + 0.01});
	REQUIRE(std::isinf(tangent_pole.lower()));
	REQUIRE(std::isinf(tangent_pole.upper()));
	REQUIRE(tangent_pole.lower() < 0.0);
	REQUIRE(tangent_pole.upper() > 0.0);

	REQUIRE(sin(interval<double>::empty()).is_empty());
	REQUIRE(cos(interval<double>::empty()).is_empty());
	REQUIRE(tan(interval<double>::empty()).is_empty());
}

TEST_CASE(
		"large finite trig intervals stay conservative near periodic critical "
		"points",
		"[intervals]") {
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::sin;
	using quest_qsvt::intervals::tan;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const sine_large_maximum =
			sin(interval<double>{6283185308.750382, 6283185308.750383});
	REQUIRE(sine_large_maximum.contains(1.0));

	auto const tangent_large_pole =
			tan(interval<double>{3141592655.160589, 3141592655.1605897});
	REQUIRE(std::isinf(tangent_large_pole.lower()));
	REQUIRE(std::isinf(tangent_large_pole.upper()));
	REQUIRE(tangent_large_pole.lower() < 0.0);
	REQUIRE(tangent_large_pole.upper() > 0.0);
}

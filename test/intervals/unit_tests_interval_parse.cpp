#include <intervals/parse.hpp>

#include <catch2/catch_test_macros.hpp>

#include <limits>

TEST_CASE("parse_interval accepts empty and exact scalar literals",
          "[intervals]") {
	using quest_qsvt::intervals::parse_exactness;
	using quest_qsvt::intervals::parse_interval;

	auto const empty = parse_interval<double>(" empty ");
	REQUIRE(empty);
	REQUIRE(empty->value.is_empty());
	REQUIRE(empty->exactness == parse_exactness::exact);

	auto const point = parse_interval<double>(" 1 ");
	REQUIRE(point);
	REQUIRE(point->value.singleton());
	REQUIRE(point->value.lower_unchecked() == 1.0);
	REQUIRE(point->value.upper_unchecked() == 1.0);
	REQUIRE(point->exactness == parse_exactness::exact);
}

TEST_CASE("parse_interval pads inexact decimal scalar literals outward",
          "[intervals]") {
	using quest_qsvt::intervals::parse_exactness;
	using quest_qsvt::intervals::parse_interval;

	auto const parsed = parse_interval<double>("0.1");
	REQUIRE(parsed);
	REQUIRE(parsed->exactness == parse_exactness::outward_rounded);
	REQUIRE(parsed->value.lower_unchecked() < 0.1);
	REQUIRE(0.1 < parsed->value.upper_unchecked());
	REQUIRE(parsed->value.contains(0.1));

	auto const long_double = parse_interval<long double>("0.1");
	REQUIRE(long_double);
	REQUIRE(long_double->exactness == parse_exactness::outward_rounded);
	REQUIRE_FALSE(long_double->value.singleton());

	auto const large_integer =
			parse_interval<long double>("18446744073709551617");
	REQUIRE(large_integer);
	REQUIRE(large_integer->exactness == parse_exactness::outward_rounded);
	REQUIRE_FALSE(large_integer->value.singleton());
}

TEST_CASE("parse_interval keeps exactly representable decimal literals exact",
          "[intervals]") {
	using quest_qsvt::intervals::parse_exactness;
	using quest_qsvt::intervals::parse_interval;

	auto const power_of_two = parse_interval<long double>("18446744073709551616");
	REQUIRE(power_of_two);
	REQUIRE(power_of_two->exactness == parse_exactness::exact);
	REQUIRE(power_of_two->value.singleton());
	REQUIRE(power_of_two->value.lower_unchecked() == 18446744073709551616.0L);

	auto const power_of_ten = parse_interval<double>("1e20");
	REQUIRE(power_of_ten);
	REQUIRE(power_of_ten->exactness == parse_exactness::exact);
	REQUIRE(power_of_ten->value.singleton());
	REQUIRE(power_of_ten->value.lower_unchecked() == 1e20);
}

TEST_CASE(
		"parse_interval pads inexact accepted hexadecimal scalar literals outward",
		"[intervals]") {
	using quest_qsvt::intervals::parse_exactness;
	using quest_qsvt::intervals::parse_interval;

	auto const parsed = parse_interval<long double>("0x1.00000000000000000001p0");
	REQUIRE(parsed);
	REQUIRE(parsed->exactness == parse_exactness::outward_rounded);
	REQUIRE_FALSE(parsed->value.singleton());
	REQUIRE(parsed->value.lower_unchecked() < 1.0L);
	REQUIRE(1.0L < parsed->value.upper_unchecked());

	auto const underflow = parse_interval<long double>("0x1p-20000");
	REQUIRE(underflow);
	REQUIRE(underflow->exactness == parse_exactness::outward_rounded);
	REQUIRE_FALSE(underflow->value.singleton());
	REQUIRE(underflow->value.lower_unchecked() <= 0.0L);
	REQUIRE(0.0L < underflow->value.upper_unchecked());
}

TEST_CASE("parse_interval accepts bracketed intervals with optional whitespace",
          "[intervals]") {
	using quest_qsvt::intervals::parse_exactness;
	using quest_qsvt::intervals::parse_interval;

	auto const compact = parse_interval<double>("[1,2]");
	REQUIRE(compact);
	REQUIRE(compact->value.lower_unchecked() == 1.0);
	REQUIRE(compact->value.upper_unchecked() == 2.0);
	REQUIRE(compact->exactness == parse_exactness::exact);

	auto const spaced = parse_interval<double>("[ 0.1, 0.2 ]");
	REQUIRE(spaced);
	REQUIRE(spaced->exactness == parse_exactness::outward_rounded);
	REQUIRE(spaced->value.lower_unchecked() < 0.1);
	REQUIRE(0.2 < spaced->value.upper_unchecked());
}

TEST_CASE("parse_interval accepts common infinity spellings", "[intervals]") {
	using quest_qsvt::intervals::parse_exactness;
	using quest_qsvt::intervals::parse_interval;

	auto const whole = parse_interval<double>("[-inf, infinity]");
	REQUIRE(whole);
	REQUIRE(whole->value.lower_unchecked() ==
	        -std::numeric_limits<double>::infinity());
	REQUIRE(whole->value.upper_unchecked() ==
	        std::numeric_limits<double>::infinity());
	REQUIRE(whole->exactness == parse_exactness::exact);

	auto const positive = parse_interval<double>("inf");
	REQUIRE(positive);
	REQUIRE(positive->value.singleton());
	REQUIRE(positive->value.lower_unchecked() ==
	        std::numeric_limits<double>::infinity());
}

TEST_CASE("parse_interval reports structured parse errors", "[intervals]") {
	using quest_qsvt::intervals::parse_error;
	using quest_qsvt::intervals::parse_interval;

	REQUIRE(parse_interval<double>("").error() == parse_error::empty_input);
	REQUIRE(parse_interval<double>("[1 2]").error() ==
	        parse_error::invalid_literal);
	REQUIRE(parse_interval<double>("[not-a-number, 2]").error() ==
	        parse_error::invalid_endpoint);
	REQUIRE(parse_interval<double>("[2, 1]").error() ==
	        parse_error::inverted_bounds);
	REQUIRE(parse_interval<float>("[1.00000001, 1.0]").error() ==
	        parse_error::inverted_bounds);
	auto const inverted_decimal =
			parse_interval<long double>("[1.00000000000000000001, 1.0]");
	REQUIRE_FALSE(inverted_decimal);
	REQUIRE(inverted_decimal.error() == parse_error::inverted_bounds);
	auto const inverted_hex =
			parse_interval<long double>("[0x1.00000000000000000001p0, 0x1p0]");
	REQUIRE_FALSE(inverted_hex);
	REQUIRE(inverted_hex.error() == parse_error::inverted_bounds);
	auto const inverted_hex_without_exponent =
			parse_interval<long double>("[0x1.00000000000000000001, 0x1]");
	REQUIRE_FALSE(inverted_hex_without_exponent);
	REQUIRE(inverted_hex_without_exponent.error() ==
	        parse_error::inverted_bounds);
	auto const huge_exponent_inverted =
			parse_interval<long double>("[1e-1000000, 0]");
	REQUIRE_FALSE(huge_exponent_inverted);
	REQUIRE(huge_exponent_inverted.error() == parse_error::inverted_bounds);
	auto const huge_same_sign_decimal =
			parse_interval<long double>("[2e-1000000, 1e-1000000]");
	REQUIRE_FALSE(huge_same_sign_decimal);
	REQUIRE(huge_same_sign_decimal.error() == parse_error::inverted_bounds);
	auto const huge_same_sign_hex =
			parse_interval<long double>("[0x2p-20000, 0x1p-20000]");
	REQUIRE_FALSE(huge_same_sign_hex);
	REQUIRE(huge_same_sign_hex.error() == parse_error::inverted_bounds);
	auto const huge_mixed_radix =
			parse_interval<long double>("[1e-100000, 0x1p-400000]");
	REQUIRE_FALSE(huge_mixed_radix);
	REQUIRE(huge_mixed_radix.error() == parse_error::inverted_bounds);
	auto const close_mixed_radix =
			parse_interval<long double>("[1e-100000, 0x1p-332193]");
	REQUIRE_FALSE(close_mixed_radix);
	REQUIRE(close_mixed_radix.error() == parse_error::inverted_bounds);
	REQUIRE(parse_interval<double>("[1, 2] trailing").error() ==
	        parse_error::trailing_characters);
	REQUIRE(parse_interval<double>("1 trailing").error() ==
	        parse_error::trailing_characters);
	REQUIRE(parse_interval<double>("nan").error() ==
	        parse_error::invalid_endpoint);
}

#include <intervals/format.hpp>
#include <intervals/parse.hpp>
#include <intervals/sign.hpp>

#include <fmt/format.h>
#include <catch2/catch_test_macros.hpp>

TEST_CASE("fmt formats bare intervals and decorated intervals", "[intervals]") {
	using quest_qsvt::intervals::decorated_interval;
	using quest_qsvt::intervals::decoration;
	using quest_qsvt::intervals::interval;

	REQUIRE(fmt::format("{}", interval<double>::empty()) == "empty");
	REQUIRE(fmt::format("{}", interval<double>{1.0, 2.0}) == "[1, 2]");
	REQUIRE(fmt::format("{:.1f}", interval<double>{1.0, 2.0}) == "[1.0, 2.0]");
	REQUIRE(fmt::format("{}", decorated_interval<double>{
																interval<double>{1.0, 2.0},
																decoration::com}) == "[1, 2]_com");
	REQUIRE(fmt::format("{:.1f}", decorated_interval<double>{
																		interval<double>{1.0, 2.0},
																		decoration::dac}) == "[1.0, 2.0]_dac");
	REQUIRE(fmt::format("{}", decorated_interval<double>::nai()) == "nai");
}

TEST_CASE("fmt formats signs and finite sets", "[intervals]") {
	using quest_qsvt::intervals::set;
	using quest_qsvt::intervals::sign;

	REQUIRE(fmt::format("{}", sign::negative) == "negative");
	REQUIRE(fmt::format("{}", sign::zero) == "zero");
	REQUIRE(fmt::format("{}", sign::positive) == "positive");
	REQUIRE(fmt::format("{}", set<bool>{}) == "{}");
	REQUIRE(fmt::format("{}", set<bool>{true}) == "{true}");
	REQUIRE(fmt::format("{}", set<bool>{false, true}) == "{false, true}");
	REQUIRE(fmt::format("{}", set<sign>{sign::negative, sign::positive}) ==
	        "{negative, positive}");
}

TEST_CASE("fmt formats interval parse result types", "[intervals]") {
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::parse_error;
	using quest_qsvt::intervals::parse_exactness;
	using quest_qsvt::intervals::parsed_interval;

	REQUIRE(fmt::format("{}", parse_exactness::exact) == "exact");
	REQUIRE(fmt::format("{}", parse_exactness::outward_rounded) ==
	        "outward_rounded");
	REQUIRE(fmt::format("{}", parse_error::empty_input) == "empty_input");
	REQUIRE(fmt::format("{}", parse_error::invalid_literal) == "invalid_literal");
	REQUIRE(fmt::format("{}", parse_error::invalid_endpoint) ==
	        "invalid_endpoint");
	REQUIRE(fmt::format("{}", parse_error::inverted_bounds) == "inverted_bounds");
	REQUIRE(fmt::format("{}", parse_error::trailing_characters) ==
	        "trailing_characters");
	REQUIRE(fmt::format("{}", parsed_interval<double>{interval<double>{1.0, 2.0},
	                                                  parse_exactness::exact}) ==
	        "[1, 2]_exact");
}

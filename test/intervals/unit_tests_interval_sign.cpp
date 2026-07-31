#include <intervals/sign.hpp>

#include <catch2/catch_test_macros.hpp>

#include <limits>

TEST_CASE("sign values support unary and multiplicative algebra",
          "[intervals]") {
	using quest_qsvt::intervals::sign;

	REQUIRE(+sign::negative == sign::negative);
	REQUIRE(-sign::negative == sign::positive);
	REQUIRE(-sign::zero == sign::zero);
	REQUIRE(sign::negative * sign::negative == sign::positive);
	REQUIRE(sign::negative * sign::positive == sign::negative);
	REQUIRE(sign::zero * sign::positive == sign::zero);
}

TEST_CASE("scalar sign classification is optional for NaN", "[intervals]") {
	using quest_qsvt::intervals::sgn;
	using quest_qsvt::intervals::sign;

	REQUIRE(sgn(-4).value() == sign::negative);
	REQUIRE(sgn(0.0).value() == sign::zero);
	REQUIRE(sgn(2.5F).value() == sign::positive);
	REQUIRE_FALSE(sgn(std::numeric_limits<double>::quiet_NaN()).has_value());
	REQUIRE((sign::negative * -2.0).value() == sign::positive);
	REQUIRE_FALSE(
			(sign::positive * std::numeric_limits<double>::quiet_NaN()).has_value());
}

TEST_CASE("interval sign classification includes every possible sign",
          "[intervals]") {
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::sgn;
	using quest_qsvt::intervals::sign;

	REQUIRE(sgn(interval<double>::empty()).empty());
	REQUIRE(sgn(interval<double>{-3.0, -0.5}).to_bits() ==
	        quest_qsvt::intervals::sign_set{sign::negative}.to_bits());
	REQUIRE(sgn(interval<double>{0.0, 4.0})
	            .contains(quest_qsvt::intervals::sign_set{
									sign::zero,
									sign::positive,
							}));
	REQUIRE(sgn(interval<double>{-1.0, 1.0})
	            .contains(quest_qsvt::intervals::sign_set{
									sign::negative,
									sign::zero,
									sign::positive,
							}));
}

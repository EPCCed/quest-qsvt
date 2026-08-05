#include <intervals/decorated.hpp>

#include <catch2/catch_test_macros.hpp>

#include <string_view>

TEST_CASE("interval decorations expose IEEE-style ordering and spellings",
          "[intervals]") {
	using quest_qsvt::intervals::decoration;
	using quest_qsvt::intervals::is_valid_decoration;
	using quest_qsvt::intervals::min_decoration;
	using quest_qsvt::intervals::to_string;

	STATIC_REQUIRE(to_string(decoration::ill) == std::string_view{"ill"});
	STATIC_REQUIRE(to_string(decoration::trv) == std::string_view{"trv"});
	STATIC_REQUIRE(to_string(decoration::def) == std::string_view{"def"});
	STATIC_REQUIRE(to_string(decoration::dac) == std::string_view{"dac"});
	STATIC_REQUIRE(to_string(decoration::com) == std::string_view{"com"});

	STATIC_REQUIRE(is_valid_decoration(decoration::ill));
	STATIC_REQUIRE(is_valid_decoration(decoration::trv));
	STATIC_REQUIRE(is_valid_decoration(decoration::def));
	STATIC_REQUIRE(is_valid_decoration(decoration::dac));
	STATIC_REQUIRE(is_valid_decoration(decoration::com));
	STATIC_REQUIRE_FALSE(is_valid_decoration(static_cast<decoration>(255)));

	STATIC_REQUIRE(min_decoration(decoration::com, decoration::dac) ==
	               decoration::dac);
	STATIC_REQUIRE(min_decoration(decoration::def, decoration::trv) ==
	               decoration::trv);
	STATIC_REQUIRE(min_decoration(decoration::ill, decoration::com) ==
	               decoration::ill);
}

TEST_CASE("decorated intervals canonicalize invalid and empty states",
          "[intervals]") {
	using quest_qsvt::intervals::decorated_interval;
	using quest_qsvt::intervals::decoration;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::same_decorated_interval;
	using quest_qsvt::intervals::same_interval;

	auto const default_constructed = decorated_interval<double>{};
	REQUIRE(default_constructed.is_nai());
	REQUIRE(default_constructed.is_empty());
	REQUIRE(same_interval(default_constructed.bare(), interval<double>::empty()));
	REQUIRE(default_constructed.decoration_value() == decoration::ill);

	auto const explicit_ill =
			decorated_interval<double>{interval<double>{1.0, 2.0}, decoration::ill};
	REQUIRE(explicit_ill.is_nai());
	REQUIRE(same_interval(explicit_ill.bare(), interval<double>::empty()));
	REQUIRE(explicit_ill.decoration_value() == decoration::ill);

	auto const empty_com =
			decorated_interval<double>{interval<double>::empty(), decoration::com};
	REQUIRE_FALSE(empty_com.is_nai());
	REQUIRE(empty_com.is_empty());
	REQUIRE(empty_com.decoration_value() == decoration::trv);
}

TEST_CASE(
		"decorated intervals default to common decoration for non-empty bare "
		"intervals",
		"[intervals]") {
	using quest_qsvt::intervals::decorated_interval;
	using quest_qsvt::intervals::decoration;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::same_decorated_interval;
	using quest_qsvt::intervals::same_interval;

	auto const bare = interval<double>{-1.0, 3.0};
	auto const decorated = decorated_interval<double>{bare};

	REQUIRE(same_interval(decorated.bare(), bare));
	REQUIRE(decorated.decoration_value() == decoration::com);
	REQUIRE_FALSE(decorated.is_empty());
	REQUIRE_FALSE(decorated.is_nai());
	REQUIRE(same_decorated_interval(
			decorated, decorated_interval<double>{bare, decoration::com}));
}

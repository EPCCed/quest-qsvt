#include <intervals/core.hpp>
#include <intervals/set_ops.hpp>

#include <catch2/catch_test_macros.hpp>

#include <limits>

TEST_CASE("intervals represent empty and point sets", "[intervals]") {
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::same_interval;

	auto const empty = interval<double>{};
	REQUIRE(empty.is_empty());
	REQUIRE(interval<double>::empty().is_empty());
	REQUIRE(interval<double>{2.0, 1.0}.is_empty());

	auto const point = interval<double>::point(3.5);
	REQUIRE_FALSE(point.is_empty());
	REQUIRE(point.singleton());
	REQUIRE(point.lower() == 3.5);
	REQUIRE(point.upper() == 3.5);

	auto const scalar_point = interval<double>{1.25};
	REQUIRE_FALSE(scalar_point.is_empty());
	REQUIRE(scalar_point.singleton());
	REQUIRE(scalar_point.lower() == 1.25);
	REQUIRE(scalar_point.upper() == 1.25);

	auto const nan = std::numeric_limits<double>::quiet_NaN();
	REQUIRE(interval<double>{nan}.is_empty());
	REQUIRE(interval<double>::point(nan).is_empty());

	auto const unordered = interval<double>::from_unordered_bounds(4.0, -2.0);
	REQUIRE(same_interval(unordered, interval<double>{-2.0, 4.0}));
}

TEST_CASE("intervals expose scalar observations for non-empty bounds",
          "[intervals]") {
	using quest_qsvt::intervals::interval;

	auto const x = interval<double>{1.5, 5.5};

	REQUIRE_FALSE(x.is_empty());
	REQUIRE(x.lower() == 1.5);
	REQUIRE(x.upper() == 5.5);
	REQUIRE(x.width() == 4.0);
	REQUIRE(x.midpoint() == 3.5);
	REQUIRE(quest_qsvt::intervals::lower(x) == 1.5);
	REQUIRE(quest_qsvt::intervals::upper(x) == 5.5);
	REQUIRE(quest_qsvt::intervals::width(x) == 4.0);
	REQUIRE(quest_qsvt::intervals::midpoint(x) == 3.5);
}

TEST_CASE("interval containment supports scalar values and intervals",
          "[intervals]") {
	using quest_qsvt::intervals::contains;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::zero_in;

	auto const x = interval<double>{-1.0, 3.0};

	REQUIRE(x.contains(-1.0));
	REQUIRE(x.contains(0.0));
	REQUIRE(x.contains(3.0));
	REQUIRE_FALSE(x.contains(3.5));
	REQUIRE(contains(x, 2.0));
	REQUIRE(zero_in(x));

	REQUIRE(x.contains(interval<double>{-0.5, 2.5}));
	REQUIRE(x.contains(interval<double>::empty()));
	REQUIRE_FALSE(x.contains(interval<double>{-2.0, 2.5}));
	REQUIRE_FALSE(interval<double>::empty().contains(x));
}

TEST_CASE("interval core supports constexpr construction and predicates",
          "[intervals]") {
	using quest_qsvt::intervals::bisect;
	using quest_qsvt::intervals::contains;
	using quest_qsvt::intervals::intersection;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::overlap;
	using quest_qsvt::intervals::same_interval;

	constexpr auto empty = interval<double>{};
	constexpr auto x = interval<double>{0.0, 1.0};
	constexpr auto invalid = interval<double>{2.0, 1.0};
	constexpr auto split = bisect(x);

	STATIC_REQUIRE(empty.is_empty());
	STATIC_REQUIRE(invalid.is_empty());
	STATIC_REQUIRE(!x.is_empty());
	STATIC_REQUIRE(x.contains(0.25));
	STATIC_REQUIRE(contains(x, 1.0));
	STATIC_REQUIRE(overlap(x, interval<double>{1.0, 2.0}));
	STATIC_REQUIRE(same_interval(intersection(x, interval<double>{0.5, 2.0}),
	                             interval<double>{0.5, 1.0}));
	STATIC_REQUIRE(same_interval(split.first, interval<double>{0.0, 0.5}));
	STATIC_REQUIRE(same_interval(split.second, interval<double>{0.5, 1.0}));
}

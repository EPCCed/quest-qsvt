#include <intervals.hpp>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <string_view>

TEST_CASE("intervals aggregate header exposes a smoke-test API", "[intervals]")
{
	STATIC_REQUIRE(noexcept(quest_qsvt::intervals::version()));
	STATIC_REQUIRE(quest_qsvt::intervals::version() == std::string_view{"0.1.0"});
}

TEST_CASE("interval endpoints are limited to real scalar types", "[intervals]")
{
	STATIC_REQUIRE(quest_qsvt::intervals::detail::interval_endpoint<double>);
	STATIC_REQUIRE_FALSE(quest_qsvt::intervals::detail::interval_endpoint<int>);
}

TEST_CASE("intervals represent empty and point sets", "[intervals]")
{
	using quest_qsvt::intervals::interval;

	auto const empty = interval<double>{};
	REQUIRE(empty.is_empty());
	REQUIRE(interval<double>::empty().is_empty());
	REQUIRE(interval<double>{2.0, 1.0}.is_empty());

	auto const point = interval<double>::point(3.5);
	REQUIRE_FALSE(point.is_empty());
	REQUIRE(point.singleton());
	REQUIRE(point.lower() == 3.5);
	REQUIRE(point.upper() == 3.5);

	auto const unordered = interval<double>::from_unordered_bounds(4.0, -2.0);
	REQUIRE(unordered == interval<double>{-2.0, 4.0});
}

TEST_CASE("intervals expose scalar observations for non-empty bounds", "[intervals]")
{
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

TEST_CASE("interval containment supports scalar values and intervals", "[intervals]")
{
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

TEST_CASE("closed intervals overlap when their sets intersect", "[intervals]")
{
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::overlap;

	auto const x = interval<double>{1.0, 3.0};

	REQUIRE(x.overlaps(interval<double>{2.0, 4.0}));
	REQUIRE(x.overlaps(interval<double>{3.0, 5.0}));
	REQUIRE(overlap(x, interval<double>{0.0, 1.0}));
	REQUIRE_FALSE(x.overlaps(interval<double>{3.1, 5.0}));
	REQUIRE_FALSE(overlap(x, interval<double>::empty()));
}

TEST_CASE("hull covers overlapping and disjoint intervals", "[intervals]")
{
	using quest_qsvt::intervals::hull;
	using quest_qsvt::intervals::interval;

	REQUIRE(hull(interval<double>{1.0, 3.0}, interval<double>{2.0, 5.0}) ==
			interval<double>{1.0, 5.0});
	REQUIRE(hull(interval<double>{1.0, 2.0}, interval<double>{4.0, 5.0}) ==
			interval<double>{1.0, 5.0});
	REQUIRE(hull(interval<double>::empty(), interval<double>{4.0, 5.0}) ==
			interval<double>{4.0, 5.0});
	REQUIRE(hull(interval<double>::empty(), interval<double>::empty()).is_empty());
}

TEST_CASE("intersection returns the common set or empty", "[intervals]")
{
	using quest_qsvt::intervals::intersection;
	using quest_qsvt::intervals::interval;

	REQUIRE(intersection(interval<double>{1.0, 4.0}, interval<double>{3.0, 5.0}) ==
			interval<double>{3.0, 4.0});
	auto const adjacent = intersection(interval<double>{1.0, 2.0}, interval<double>{2.0, 3.0});
	REQUIRE_FALSE(adjacent.is_empty());
	REQUIRE(adjacent == interval<double>{2.0, 2.0});
	REQUIRE(intersection(interval<double>{1.0, 2.0}, interval<double>{3.0, 5.0}).is_empty());
	REQUIRE(intersection(interval<double>{1.0, 2.0}, interval<double>::empty()).is_empty());
}

TEST_CASE("bisect splits an interval at its midpoint", "[intervals]")
{
	using quest_qsvt::intervals::bisect;
	using quest_qsvt::intervals::hull;
	using quest_qsvt::intervals::interval;

	auto const x = interval<double>{1.0, 5.0};
	auto const [left, right] = bisect(x);

	REQUIRE(left == interval<double>{1.0, 3.0});
	REQUIRE(right == interval<double>{3.0, 5.0});
	REQUIRE(hull(left, right) == x);

	auto const [empty_left, empty_right] = bisect(interval<double>::empty());
	REQUIRE(empty_left.is_empty());
	REQUIRE(empty_right.is_empty());
}

TEST_CASE("bisect handles symmetric max finite bounds without midpoint overflow", "[intervals]")
{
	using quest_qsvt::intervals::bisect;
	using quest_qsvt::intervals::hull;
	using quest_qsvt::intervals::interval;

	constexpr auto max = std::numeric_limits<double>::max();
	auto const x = interval<double>{-max, max};

	REQUIRE(std::isfinite(x.midpoint()));
	REQUIRE(x.midpoint() == 0.0);

	auto const [left, right] = bisect(x);

	REQUIRE_FALSE(left.is_empty());
	REQUIRE_FALSE(right.is_empty());
	REQUIRE(std::isfinite(left.upper()));
	REQUIRE(left.upper() == right.lower());
	REQUIRE(left.upper() == 0.0);
	REQUIRE(hull(left, right) == x);
}

TEST_CASE("interval core supports constexpr construction and predicates", "[intervals]")
{
	using quest_qsvt::intervals::bisect;
	using quest_qsvt::intervals::contains;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::intersection;
	using quest_qsvt::intervals::overlap;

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
	STATIC_REQUIRE(intersection(x, interval<double>{0.5, 2.0}) == interval<double>{0.5, 1.0});
	STATIC_REQUIRE(split.first == interval<double>{0.0, 0.5});
	STATIC_REQUIRE(split.second == interval<double>{0.5, 1.0});
}

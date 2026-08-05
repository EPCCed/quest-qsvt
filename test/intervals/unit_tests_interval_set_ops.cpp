#include <intervals/set_ops.hpp>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <limits>
#include <vector>

TEST_CASE("same_interval preserves structural equality for canonical intervals",
          "[intervals]") {
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::same_interval;

	REQUIRE(
			same_interval(interval<double>{1.0, 2.0}, interval<double>{1.0, 2.0}));
	REQUIRE_FALSE(
			same_interval(interval<double>{1.0, 2.0}, interval<double>{1.0, 3.0}));
	REQUIRE(same_interval(interval<double>{2.0, 1.0}, interval<double>::empty()));
}

TEST_CASE("closed intervals overlap when their sets intersect", "[intervals]") {
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::overlap;

	auto const x = interval<double>{1.0, 3.0};

	REQUIRE(x.overlaps(interval<double>{2.0, 4.0}));
	REQUIRE(x.overlaps(interval<double>{3.0, 5.0}));
	REQUIRE(overlap(x, interval<double>{0.0, 1.0}));
	REQUIRE_FALSE(x.overlaps(interval<double>{3.1, 5.0}));
	REQUIRE_FALSE(overlap(x, interval<double>::empty()));
}

TEST_CASE("hull covers overlapping and disjoint intervals", "[intervals]") {
	using quest_qsvt::intervals::hull;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::same_interval;

	REQUIRE(same_interval(
			hull(interval<double>{1.0, 3.0}, interval<double>{2.0, 5.0}),
			interval<double>{1.0, 5.0}));
	REQUIRE(same_interval(
			hull(interval<double>{1.0, 2.0}, interval<double>{4.0, 5.0}),
			interval<double>{1.0, 5.0}));
	REQUIRE(
			same_interval(hull(interval<double>::empty(), interval<double>{4.0, 5.0}),
	                  interval<double>{4.0, 5.0}));
	REQUIRE(
			hull(interval<double>::empty(), interval<double>::empty()).is_empty());
}

TEST_CASE("intersection returns the common set or empty", "[intervals]") {
	using quest_qsvt::intervals::intersection;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::same_interval;

	REQUIRE(same_interval(
			intersection(interval<double>{1.0, 4.0}, interval<double>{3.0, 5.0}),
			interval<double>{3.0, 4.0}));
	auto const adjacent =
			intersection(interval<double>{1.0, 2.0}, interval<double>{2.0, 3.0});
	REQUIRE_FALSE(adjacent.is_empty());
	REQUIRE(same_interval(adjacent, interval<double>{2.0, 2.0}));
	REQUIRE(intersection(interval<double>{1.0, 2.0}, interval<double>{3.0, 5.0})
	            .is_empty());
	REQUIRE(intersection(interval<double>{1.0, 2.0}, interval<double>::empty())
	            .is_empty());
}

TEST_CASE("n-ary hull and intersection accept initializer lists and ranges",
          "[intervals]") {
	using quest_qsvt::intervals::hull;
	using quest_qsvt::intervals::intersection;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::same_interval;

	REQUIRE(
			same_interval(hull({interval<double>{2.0, 3.0}, interval<double>::empty(),
	                        interval<double>{-1.0, 0.0}}),
	                  interval<double>{-1.0, 3.0}));

	REQUIRE(same_interval(
			intersection({interval<double>{-2.0, 4.0}, interval<double>{1.0, 5.0},
	                  interval<double>{2.0, 3.0}}),
			interval<double>{2.0, 3.0}));

	std::array const hull_range{interval<double>{4.0, 5.0},
	                            interval<double>{-2.0, -1.0},
	                            interval<double>{1.0, 3.0}};
	REQUIRE(same_interval(hull(hull_range), interval<double>{-2.0, 5.0}));

	std::vector const intersection_range{interval<double>{-2.0, 4.0},
	                                     interval<double>{1.0, 5.0},
	                                     interval<double>::empty()};
	REQUIRE(intersection(intersection_range).is_empty());

	std::vector<interval<double>> const empty_range;
	REQUIRE(hull(empty_range).is_empty());
	REQUIRE(intersection(empty_range).is_empty());
}

TEST_CASE("bisect splits an interval at its midpoint", "[intervals]") {
	using quest_qsvt::intervals::bisect;
	using quest_qsvt::intervals::hull;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::same_interval;

	auto const x = interval<double>{1.0, 5.0};
	auto const [left, right] = bisect(x);

	REQUIRE(same_interval(left, interval<double>{1.0, 3.0}));
	REQUIRE(same_interval(right, interval<double>{3.0, 5.0}));
	REQUIRE(same_interval(hull(left, right), x));

	auto const [empty_left, empty_right] = bisect(interval<double>::empty());
	REQUIRE(empty_left.is_empty());
	REQUIRE(empty_right.is_empty());
}

TEST_CASE(
		"bisect handles symmetric max finite bounds without midpoint overflow",
		"[intervals]") {
	using quest_qsvt::intervals::bisect;
	using quest_qsvt::intervals::hull;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::same_interval;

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
	REQUIRE(same_interval(hull(left, right), x));
}

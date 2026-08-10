#include <intervals/interval_union.hpp>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <type_traits>

TEST_CASE("interval unions normalize only overlapping or exactly touching sets",
          "[intervals][interval_union]") {
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::interval_union;
	using quest_qsvt::intervals::same_interval;

	auto const after_two =
			std::nextafter(2.0, std::numeric_limits<double>::infinity());
	auto const values = interval_union<double>{
			interval<double>{4.0, 5.0},      interval<double>::empty(),
			interval<double>{1.0, 2.0},      interval<double>{-2.0, -1.0},
			interval<double>{1.5, 2.0},      interval<double>{2.0, 3.0},
			interval<double>{after_two, 4.5}};

	REQUIRE(values.size() == 2);
	auto component = values.begin();
	REQUIRE(same_interval(*component, interval<double>{-2.0, -1.0}));
	++component;
	REQUIRE(same_interval(*component, interval<double>{1.0, 5.0}));

	auto const exact_gap = interval_union<double>{
			interval<double>{1.0, 2.0}, interval<double>{after_two, 3.0}};
	REQUIRE(exact_gap.size() == 2);
}

TEST_CASE("interval unions expose deterministic read-only containment",
          "[intervals][interval_union]") {
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::interval_union;

	auto const values = interval_union<double>{interval<double>{-3.0, -1.0},
	                                           interval<double>{2.0, 4.0}};

	STATIC_REQUIRE(
			std::is_const_v<std::remove_reference_t<decltype(*values.begin())>>);
	REQUIRE_FALSE(values.empty());
	REQUIRE(values.contains(-2.0));
	REQUIRE(values.contains(4.0));
	REQUIRE_FALSE(values.contains(0.0));
	REQUIRE(values.contains(interval<double>{-2.5, -1.5}));
	REQUIRE_FALSE(values.contains(interval<double>{-2.0, 3.0}));
	REQUIRE(values.contains(interval<double>::empty()));
	REQUIRE(interval_union<double>{}.empty());
}

TEST_CASE("interval union intersection retains every exact component",
          "[intervals][interval_union]") {
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::interval_union;
	using quest_qsvt::intervals::same_interval;

	auto const values = interval_union<double>{interval<double>{-4.0, -2.0},
	                                           interval<double>{-1.0, 1.0},
	                                           interval<double>{3.0, 5.0}};
	auto const clipped = values.intersection(interval<double>{-3.0, 4.0});

	REQUIRE(clipped.size() == 3);
	auto component = clipped.begin();
	REQUIRE(same_interval(*component++, interval<double>{-3.0, -2.0}));
	REQUIRE(same_interval(*component++, interval<double>{-1.0, 1.0}));
	REQUIRE(same_interval(*component, interval<double>{3.0, 4.0}));
	REQUIRE(values.intersection(interval<double>::empty()).empty());
}

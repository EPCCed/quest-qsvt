#include <intervals.hpp>
#include <intervals/constraints.hpp>

#include <catch2/catch_test_macros.hpp>

#include <type_traits>

namespace {

enum class branch { left, right };

}  // namespace

template <>
struct quest_qsvt::intervals::finite_set_traits<branch> {
	inline static constexpr auto values = std::array{branch::left, branch::right};
};

TEST_CASE("interval relations expose set-valued truth without implicit bool",
          "[intervals]") {
	using quest_qsvt::intervals::always;
	using quest_qsvt::intervals::contingent;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::never;
	using quest_qsvt::intervals::possibly;
	using quest_qsvt::intervals::vacuous;

	auto const overlapping =
			interval<double>{0.0, 2.0} == interval<double>{1.0, 3.0};
	STATIC_REQUIRE_FALSE(std::is_convertible_v<decltype(overlapping), bool>);

	REQUIRE(contingent(overlapping));
	REQUIRE(always(interval<double>{1.0, 2.0} <= interval<double>{2.0, 4.0}));
	REQUIRE(never(interval<double>{4.0, 5.0} < interval<double>{1.0, 2.0}));
	REQUIRE(possibly(interval<double>{4.0, 5.0} != interval<double>{1.0, 2.0}));
	REQUIRE(vacuous(interval<double>::empty() == interval<double>{1.0, 2.0}));
}

TEST_CASE("interval relations support scalar operands and if_else",
          "[intervals]") {
	using quest_qsvt::intervals::always;
	using quest_qsvt::intervals::contingent;
	using quest_qsvt::intervals::if_else;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::set;

	auto const x = interval<double>{1.0, 3.0};

	REQUIRE(contingent(x < 2.0));
	REQUIRE(always(4.0 > x));

	auto const branch_result = if_else(x < 2.0, branch::left, branch::right);
	REQUIRE(branch_result.to_bits() ==
	        set<branch>{branch::left, branch::right}.to_bits());
}

TEST_CASE("equality constraints narrow both sides to their intersection",
          "[intervals]") {
	using quest_qsvt::intervals::constrain;
	using quest_qsvt::intervals::constraint_status;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::same_interval;

	auto const result =
			constrain(interval<double>{0.0, 3.0} == interval<double>{2.0, 5.0});

	REQUIRE(result.left.status == constraint_status::narrowed);
	REQUIRE(result.right.status == constraint_status::narrowed);
	REQUIRE(same_interval(result.left.value, interval<double>{2.0, 3.0}));
	REQUIRE(same_interval(result.right.value, interval<double>{2.0, 3.0}));
}

TEST_CASE("ordering constraints narrow conservatively without expanding inputs",
          "[intervals]") {
	using quest_qsvt::intervals::constrain;
	using quest_qsvt::intervals::constraint_status;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::same_interval;

	auto const left = interval<double>{0.0, 10.0};
	auto const right = interval<double>{-5.0, 7.0};
	auto const result = constrain(left < right);

	REQUIRE(result.left.status == constraint_status::narrowed);
	REQUIRE(result.right.status == constraint_status::narrowed);
	REQUIRE(same_interval(result.left.value, interval<double>{0.0, 7.0}));
	REQUIRE(same_interval(result.right.value, interval<double>{0.0, 7.0}));
	REQUIRE(left.contains(result.left.value));
	REQUIRE(right.contains(result.right.value));
}

TEST_CASE("unsatisfiable constraints return empty values", "[intervals]") {
	using quest_qsvt::intervals::constrain;
	using quest_qsvt::intervals::constrain_left;
	using quest_qsvt::intervals::constraint_status;
	using quest_qsvt::intervals::interval;

	auto const singleton_inequality =
			constrain(interval<double>::point(2.0) != interval<double>::point(2.0));
	REQUIRE(singleton_inequality.left.status == constraint_status::unsatisfiable);
	REQUIRE(singleton_inequality.right.status ==
	        constraint_status::unsatisfiable);
	REQUIRE(singleton_inequality.left.value.is_empty());
	REQUIRE(singleton_inequality.right.value.is_empty());

	auto const impossible_order =
			constrain_left(interval<double>{4.0, 5.0} < 3.0);
	REQUIRE(impossible_order.status == constraint_status::unsatisfiable);
	REQUIRE(impossible_order.value.is_empty());
}

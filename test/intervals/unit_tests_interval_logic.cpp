#include <intervals/logic.hpp>
#include <intervals/set.hpp>

#include <catch2/catch_test_macros.hpp>

#include <array>

namespace {

enum class branch_value { left, right };

}  // namespace

template <>
struct quest_qsvt::intervals::finite_set_traits<branch_value> {
	inline static constexpr auto values =
			std::array{branch_value::left, branch_value::right};
};

TEST_CASE("plain bool logic predicates are exact", "[intervals]") {
	using namespace quest_qsvt::intervals;

	REQUIRE(possibly(true));
	REQUIRE_FALSE(possibly_not(true));
	REQUIRE(always(true));
	REQUIRE_FALSE(never(true));
	REQUIRE_FALSE(contingent(true));
	REQUIRE_FALSE(vacuous(true));
}

TEST_CASE(
		"set-valued bool predicates distinguish true false and vacuous states",
		"[intervals]") {
	using quest_qsvt::intervals::always;
	using quest_qsvt::intervals::contingent;
	using quest_qsvt::intervals::never;
	using quest_qsvt::intervals::possibly;
	using quest_qsvt::intervals::possibly_not;
	using quest_qsvt::intervals::set;
	using quest_qsvt::intervals::vacuous;

	REQUIRE(always(set<bool>{true}));
	REQUIRE(never(set<bool>{false}));
	REQUIRE(contingent(set<bool>{false, true}));
	REQUIRE(possibly(set<bool>{false, true}));
	REQUIRE(possibly_not(set<bool>{false, true}));
	REQUIRE(vacuous(set<bool>{}));
	REQUIRE_FALSE(always(set<bool>{}));
	REQUIRE_FALSE(never(set<bool>{}));
}

TEST_CASE("set-valued logical operators enumerate possible boolean outcomes",
          "[intervals]") {
	using quest_qsvt::intervals::always;
	using quest_qsvt::intervals::contingent;
	using quest_qsvt::intervals::never;
	using quest_qsvt::intervals::set;

	auto const truth = set<bool>{true};
	auto const falsity = set<bool>{false};
	auto const unknown = set<bool>{false, true};

	REQUIRE(never(!truth));
	REQUIRE(contingent(truth & unknown));
	REQUIRE(contingent(falsity | unknown));
	REQUIRE(contingent(truth ^ unknown));
	REQUIRE(never(true & falsity));
	REQUIRE(always(false | truth));
}

TEST_CASE("if_else unions branches that a set-valued condition can select",
          "[intervals]") {
	using quest_qsvt::intervals::if_else;
	using quest_qsvt::intervals::set;

	auto const left = set<branch_value>{branch_value::left};
	auto const right = set<branch_value>{branch_value::right};

	REQUIRE(if_else(set<bool>{true}, left, right).to_bits() == left.to_bits());
	REQUIRE(if_else(set<bool>{false}, left, right).to_bits() == right.to_bits());
	REQUIRE(if_else(set<bool>{false, true}, left, right)
	            .contains(set<branch_value>{
									branch_value::left,
									branch_value::right,
							}));
	REQUIRE(if_else(false, branch_value::left, right).to_bits() ==
	        right.to_bits());
}

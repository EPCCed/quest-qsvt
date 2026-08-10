#include <intervals/arithmetic.hpp>
#include <intervals/extended_arithmetic.hpp>
#include <intervals/rounding.hpp>

#include <catch2/catch_test_macros.hpp>

#include <limits>

namespace {

using quest_qsvt::intervals::ExtendedDefinedness;
using quest_qsvt::intervals::ExtendedDomainEvidence;
using quest_qsvt::intervals::interval;
using quest_qsvt::intervals::interval_union;
using quest_qsvt::intervals::same_interval;

auto require_component(interval_union<double> const& values, std::size_t index)
		-> interval<double> {
	REQUIRE(index < values.size());
	auto component = values.begin();
	std::ranges::advance(component, static_cast<std::ptrdiff_t>(index));
	return *component;
}

}  // namespace

TEST_CASE("extended reciprocal preserves every defined branch with provenance",
          "[intervals][extended_arithmetic]") {
	using quest_qsvt::intervals::extended_reciprocal;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	SECTION("nonzero operands are totally defined") {
		auto const negative = extended_reciprocal(interval<double>{-2.0, -1.0});
		REQUIRE(negative.definedness() == ExtendedDefinedness::Total);
		REQUIRE(negative.evidence() == ExtendedDomainEvidence::None);
		REQUIRE(same_interval(require_component(negative.values(), 0),
		                      interval<double>{-1.0, -0.5}));

		auto const positive = extended_reciprocal(interval<double>{1.0, 2.0});
		REQUIRE(positive.definedness() == ExtendedDefinedness::Total);
		REQUIRE(same_interval(require_component(positive.values(), 0),
		                      interval<double>{0.5, 1.0}));

		auto const nondyadic = extended_reciprocal(interval<double>{3.0, 10.0});
		auto const nondyadic_component = require_component(nondyadic.values(), 0);
		REQUIRE(nondyadic_component.lower_unchecked() == 0x1.9999999999999p-4);
		REQUIRE(nondyadic_component.upper_unchecked() == 0x1.5555555555556p-2);
	}

	SECTION("zero-containing operands retain each defined side") {
		auto const infinity = std::numeric_limits<double>::infinity();
		auto const split = extended_reciprocal(interval<double>{-2.0, 4.0});
		REQUIRE(split.definedness() == ExtendedDefinedness::Partial);
		REQUIRE(
				split.has_evidence(ExtendedDomainEvidence::UndefinedDivisionByZero));
		REQUIRE(split.values().size() == 2);
		REQUIRE(same_interval(require_component(split.values(), 0),
		                      interval<double>{-infinity, -0.5}));
		REQUIRE(same_interval(require_component(split.values(), 1),
		                      interval<double>{0.25, infinity}));

		auto const negative = extended_reciprocal(interval<double>{-2.0, 0.0});
		REQUIRE(same_interval(require_component(negative.values(), 0),
		                      interval<double>{-infinity, -0.5}));
		auto const positive = extended_reciprocal(interval<double>{0.0, 4.0});
		REQUIRE(same_interval(require_component(positive.values(), 0),
		                      interval<double>{0.25, infinity}));
	}

	SECTION("empty and zero operands have explicit no-value states") {
		auto const zero = extended_reciprocal(interval<double>::point(0.0));
		REQUIRE(zero.values().empty());
		REQUIRE(zero.definedness() == ExtendedDefinedness::None);
		REQUIRE(zero.has_evidence(ExtendedDomainEvidence::UndefinedDivisionByZero));

		auto const empty = extended_reciprocal(interval<double>::empty());
		REQUIRE(empty.values().empty());
		REQUIRE(empty.definedness() == ExtendedDefinedness::None);
		REQUIRE(empty.has_evidence(ExtendedDomainEvidence::EmptyOperand));
	}
}

TEST_CASE("extended division separates set values from domain provenance",
          "[intervals][extended_arithmetic]") {
	using quest_qsvt::intervals::extended_divide;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);
	auto const infinity = std::numeric_limits<double>::infinity();

	SECTION("nonzero denominators are totally defined") {
		auto const total =
				extended_divide(interval<double>{2.0, 4.0}, interval<double>{1.0, 2.0});
		REQUIRE(total.definedness() == ExtendedDefinedness::Total);
		REQUIRE(total.evidence() == ExtendedDomainEvidence::None);
		REQUIRE(same_interval(require_component(total.values(), 0),
		                      interval<double>{1.0, 4.0}));

		auto const nondyadic = extended_divide(interval<double>::point(1.0),
		                                       interval<double>::point(3.0));
		auto const nondyadic_component = require_component(nondyadic.values(), 0);
		REQUIRE(nondyadic_component.lower_unchecked() == 0x1.5555555555555p-2);
		REQUIRE(nondyadic_component.upper_unchecked() == 0x1.5555555555556p-2);
	}

	SECTION("defined quotient branches are outward enclosures") {
		auto const split = extended_divide(interval<double>{2.0, 4.0},
		                                   interval<double>{-1.0, 1.0});
		REQUIRE(split.definedness() == ExtendedDefinedness::Partial);
		REQUIRE(split.values().size() == 2);
		REQUIRE(same_interval(require_component(split.values(), 0),
		                      interval<double>{-infinity, -2.0}));
		REQUIRE(same_interval(require_component(split.values(), 1),
		                      interval<double>{2.0, infinity}));
		REQUIRE(
				split.has_evidence(ExtendedDomainEvidence::UndefinedDivisionByZero));
		REQUIRE_FALSE(
				split.has_evidence(ExtendedDomainEvidence::IndeterminateZeroOverZero));
	}

	SECTION("undefined and indeterminate zero pairs are independent") {
		auto const undefined = extended_divide(interval<double>{1.0, 2.0},
		                                       interval<double>::point(0.0));
		REQUIRE(undefined.values().empty());
		REQUIRE(undefined.definedness() == ExtendedDefinedness::None);
		REQUIRE(undefined.has_evidence(
				ExtendedDomainEvidence::UndefinedDivisionByZero));
		REQUIRE_FALSE(undefined.has_evidence(
				ExtendedDomainEvidence::IndeterminateZeroOverZero));

		auto const indeterminate = extended_divide(interval<double>::point(0.0),
		                                           interval<double>::point(0.0));
		REQUIRE(indeterminate.values().empty());
		REQUIRE(indeterminate.definedness() == ExtendedDefinedness::None);
		REQUIRE(indeterminate.has_evidence(
				ExtendedDomainEvidence::IndeterminateZeroOverZero));
		REQUIRE_FALSE(indeterminate.has_evidence(
				ExtendedDomainEvidence::UndefinedDivisionByZero));
	}

	SECTION("defined zero values do not erase indeterminate provenance") {
		auto const zero = extended_divide(interval<double>::point(0.0),
		                                  interval<double>{-1.0, 1.0});
		REQUIRE(zero.definedness() == ExtendedDefinedness::Partial);
		REQUIRE(zero.values().size() == 1);
		REQUIRE(same_interval(require_component(zero.values(), 0),
		                      interval<double>::point(0.0)));
		REQUIRE(
				zero.has_evidence(ExtendedDomainEvidence::IndeterminateZeroOverZero));

		auto const whole = extended_divide(interval<double>{-1.0, 1.0},
		                                   interval<double>{-1.0, 1.0});
		REQUIRE(whole.values().size() == 1);
		REQUIRE(same_interval(require_component(whole.values(), 0),
		                      interval<double>{-infinity, infinity}));
		REQUIRE(
				whole.has_evidence(ExtendedDomainEvidence::UndefinedDivisionByZero));
		REQUIRE(
				whole.has_evidence(ExtendedDomainEvidence::IndeterminateZeroOverZero));
	}

	SECTION("empty inputs identify their operand position") {
		auto const empty_numerator =
				extended_divide(interval<double>::empty(), interval<double>{1.0, 2.0});
		REQUIRE(empty_numerator.values().empty());
		REQUIRE(
				empty_numerator.has_evidence(ExtendedDomainEvidence::EmptyNumerator));

		auto const empty_denominator =
				extended_divide(interval<double>{1.0, 2.0}, interval<double>::empty());
		REQUIRE(empty_denominator.values().empty());
		REQUIRE(empty_denominator.has_evidence(
				ExtendedDomainEvidence::EmptyDenominator));
	}
}

TEST_CASE("ordinary interval division remains connected at zero",
          "[intervals][extended_arithmetic]") {
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);
	auto const infinity = std::numeric_limits<double>::infinity();

	REQUIRE(
			same_interval(interval<double>{2.0, 4.0} / interval<double>{-1.0, 1.0},
	                  interval<double>{-infinity, infinity}));
}

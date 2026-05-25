#include <intervals.hpp>

#include <catch2/catch_test_macros.hpp>
#include <fmt/format.h>

#include <cfenv>
#include <cmath>
#include <limits>
#include <string_view>
#include <type_traits>
#include <utility>

namespace {

class restore_rounding_mode {
public:
	restore_rounding_mode() noexcept
		: saved_mode_{std::fegetround()}
	{}

	~restore_rounding_mode() noexcept
	{
		if (saved_mode_ >= 0) {
			static_cast<void>(std::fesetround(saved_mode_));
		}
	}

	restore_rounding_mode(restore_rounding_mode const&) = delete;
	auto operator=(restore_rounding_mode const&) -> restore_rounding_mode& = delete;

private:
	int saved_mode_{};
};

} // namespace

TEST_CASE("intervals aggregate header exposes a smoke-test API", "[intervals]")
{
	STATIC_REQUIRE(noexcept(quest_qsvt::intervals::version()));
	STATIC_REQUIRE(quest_qsvt::intervals::version() == std::string_view{"0.1.0"});
}

TEST_CASE("endpoint traits expose directed-rounding support for builtin floating endpoints",
		  "[intervals]")
{
	using quest_qsvt::intervals::directed_rounding_endpoint;
	using quest_qsvt::intervals::endpoint_traits;

	STATIC_REQUIRE(endpoint_traits<float>::supports_directed_rounding);
	STATIC_REQUIRE(endpoint_traits<double>::supports_directed_rounding);
	STATIC_REQUIRE(endpoint_traits<long double>::supports_directed_rounding);
	STATIC_REQUIRE(directed_rounding_endpoint<float>);
	STATIC_REQUIRE(directed_rounding_endpoint<double>);
	STATIC_REQUIRE(directed_rounding_endpoint<long double>);

	STATIC_REQUIRE_FALSE(endpoint_traits<int>::supports_directed_rounding);
	STATIC_REQUIRE_FALSE(directed_rounding_endpoint<int>);
}

TEST_CASE("interval endpoints are limited to real scalar types", "[intervals]")
{
	STATIC_REQUIRE(quest_qsvt::intervals::detail::interval_endpoint<double>);
	STATIC_REQUIRE_FALSE(quest_qsvt::intervals::detail::interval_endpoint<int>);
}

TEST_CASE("scoped rounding switches to upward and restores the previous mode", "[intervals]")
{
	restore_rounding_mode restore_mode;

	REQUIRE(std::fesetround(FE_TONEAREST) == 0);
	REQUIRE_FALSE(quest_qsvt::intervals::rounding_mode_is_upward());

	{
		auto rounding = quest_qsvt::intervals::scoped_rounding::create();
		REQUIRE(rounding.has_value());
		REQUIRE(std::fegetround() == FE_UPWARD);
		REQUIRE(quest_qsvt::intervals::rounding_mode_is_upward());
	}

	REQUIRE(std::fegetround() == FE_TONEAREST);
}

TEST_CASE("nested scoped rounding guards restore in stack order", "[intervals]")
{
	restore_rounding_mode restore_mode;

	REQUIRE(std::fesetround(FE_DOWNWARD) == 0);

	{
		auto outer = quest_qsvt::intervals::scoped_rounding::create();
		REQUIRE(outer.has_value());
		REQUIRE(std::fegetround() == FE_UPWARD);

		{
			auto inner = quest_qsvt::intervals::scoped_rounding::create();
			REQUIRE(inner.has_value());
			REQUIRE(std::fegetround() == FE_UPWARD);
		}

		REQUIRE(std::fegetround() == FE_UPWARD);
	}

	REQUIRE(std::fegetround() == FE_DOWNWARD);
}

TEST_CASE("move-constructed scoped rounding guard owns restoration", "[intervals]")
{
	restore_rounding_mode restore_mode;

	REQUIRE(std::fesetround(FE_DOWNWARD) == 0);

	{
		auto moved_to = [&] {
			auto moved_from = quest_qsvt::intervals::scoped_rounding::create();
			REQUIRE(moved_from.has_value());
			REQUIRE(std::fegetround() == FE_UPWARD);
			return quest_qsvt::intervals::scoped_rounding{std::move(moved_from.value())};
		}();

		REQUIRE(std::fegetround() == FE_UPWARD);
	}

	REQUIRE(std::fegetround() == FE_DOWNWARD);
}

TEST_CASE("scoped rounding guard cannot be copied", "[intervals]")
{
	STATIC_REQUIRE_FALSE(std::is_copy_constructible_v<quest_qsvt::intervals::scoped_rounding>);
	STATIC_REQUIRE_FALSE(std::is_copy_assignable_v<quest_qsvt::intervals::scoped_rounding>);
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

TEST_CASE("interval decorations expose IEEE-style ordering and spellings", "[intervals]")
{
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

	STATIC_REQUIRE(min_decoration(decoration::com, decoration::dac) == decoration::dac);
	STATIC_REQUIRE(min_decoration(decoration::def, decoration::trv) == decoration::trv);
	STATIC_REQUIRE(min_decoration(decoration::ill, decoration::com) == decoration::ill);
}

TEST_CASE("decorated intervals canonicalize invalid and empty states", "[intervals]")
{
	using quest_qsvt::intervals::decorated_interval;
	using quest_qsvt::intervals::decoration;
	using quest_qsvt::intervals::interval;

	auto const default_constructed = decorated_interval<double>{};
	REQUIRE(default_constructed.is_nai());
	REQUIRE(default_constructed.is_empty());
	REQUIRE(default_constructed.bare() == interval<double>::empty());
	REQUIRE(default_constructed.decoration_value() == decoration::ill);

	auto const explicit_ill = decorated_interval<double>{interval<double>{1.0, 2.0}, decoration::ill};
	REQUIRE(explicit_ill.is_nai());
	REQUIRE(explicit_ill.bare() == interval<double>::empty());
	REQUIRE(explicit_ill.decoration_value() == decoration::ill);

	auto const empty_com = decorated_interval<double>{interval<double>::empty(), decoration::com};
	REQUIRE_FALSE(empty_com.is_nai());
	REQUIRE(empty_com.is_empty());
	REQUIRE(empty_com.decoration_value() == decoration::trv);
}

TEST_CASE("decorated intervals default to common decoration for non-empty bare intervals",
		  "[intervals]")
{
	using quest_qsvt::intervals::decorated_interval;
	using quest_qsvt::intervals::decoration;
	using quest_qsvt::intervals::interval;

	auto const bare = interval<double>{-1.0, 3.0};
	auto const decorated = decorated_interval<double>{bare};

	REQUIRE(decorated.bare() == bare);
	REQUIRE(decorated.decoration_value() == decoration::com);
	REQUIRE_FALSE(decorated.is_empty());
	REQUIRE_FALSE(decorated.is_nai());
	REQUIRE(decorated == decorated_interval<double>{bare, decoration::com});
}

TEST_CASE("decorated interval addition and multiplication propagate minimum decorations",
		  "[intervals]")
{
	using quest_qsvt::intervals::decorated_interval;
	using quest_qsvt::intervals::decoration;
	using quest_qsvt::intervals::interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const x = decorated_interval<double>{interval<double>{1.0, 2.0}, decoration::com};
	auto const y = decorated_interval<double>{interval<double>{3.0, 5.0}, decoration::def};
	auto const z = decorated_interval<double>{interval<double>{-2.0, 4.0}, decoration::dac};

	auto const sum = x + y;
	REQUIRE(sum.bare() == interval<double>{4.0, 7.0});
	REQUIRE(sum.decoration_value() == decoration::def);

	auto const product = y * z;
	REQUIRE(product.bare() == interval<double>{-10.0, 20.0});
	REQUIRE(product.decoration_value() == decoration::def);
}

TEST_CASE("decorated interval division by zero-containing denominator lowers to trivial",
		  "[intervals]")
{
	using quest_qsvt::intervals::decorated_interval;
	using quest_qsvt::intervals::decoration;
	using quest_qsvt::intervals::interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const numerator = decorated_interval<double>{interval<double>{1.0, 2.0}, decoration::com};
	auto const denominator =
		decorated_interval<double>{interval<double>{-1.0, 1.0}, decoration::com};
	auto const quotient = numerator / denominator;

	REQUIRE(std::isinf(quotient.bare().lower()));
	REQUIRE(std::isinf(quotient.bare().upper()));
	REQUIRE(quotient.bare().lower() < 0.0);
	REQUIRE(quotient.bare().upper() > 0.0);
	REQUIRE(quotient.decoration_value() == decoration::trv);
}

TEST_CASE("decorated interval division by zero-containing denominator does not require rounding guard",
		  "[intervals]")
{
	using quest_qsvt::intervals::decorated_interval;
	using quest_qsvt::intervals::decoration;
	using quest_qsvt::intervals::interval;

	auto const numerator = decorated_interval<double>{interval<double>{1.0, 2.0}, decoration::com};
	auto const denominator =
		decorated_interval<double>{interval<double>{-1.0, 1.0}, decoration::dac};
	auto const quotient = numerator / denominator;

	REQUIRE(std::isinf(quotient.bare().lower()));
	REQUIRE(std::isinf(quotient.bare().upper()));
	REQUIRE(quotient.decoration_value() == decoration::trv);
}

TEST_CASE("decorated interval NaI propagates without reading invalid bare bounds", "[intervals]")
{
	using quest_qsvt::intervals::decorated_interval;
	using quest_qsvt::intervals::decoration;
	using quest_qsvt::intervals::interval;

	auto const nai = decorated_interval<double>::nai();
	auto const x = decorated_interval<double>{interval<double>{1.0, 2.0}, decoration::com};

	REQUIRE((+nai).is_nai());
	REQUIRE((-nai).is_nai());
	REQUIRE((nai + x).is_nai());
	REQUIRE((x - nai).is_nai());
	REQUIRE((nai * x).is_nai());
	REQUIRE((x / nai).is_nai());
}

TEST_CASE("interval arithmetic supports unary plus and minus", "[intervals]")
{
	using quest_qsvt::intervals::interval;

	auto const x = interval<double>{-1.25, 3.5};

	REQUIRE(+x == x);
	REQUIRE(-x == interval<double>{-3.5, 1.25});
	REQUIRE((-interval<double>::empty()).is_empty());
}

TEST_CASE("interval arithmetic adds intervals and scalar endpoints", "[intervals]")
{
	using quest_qsvt::intervals::interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const x = interval<double>{1.0, 2.0};
	auto const y = interval<double>{3.0, 5.0};

	REQUIRE(x + y == interval<double>{4.0, 7.0});
	REQUIRE(x + 2 == interval<double>{3.0, 4.0});
	REQUIRE(2 + x == interval<double>{3.0, 4.0});
}

TEST_CASE("interval arithmetic subtracts intervals and scalar endpoints", "[intervals]")
{
	using quest_qsvt::intervals::interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const x = interval<double>{4.0, 8.0};
	auto const y = interval<double>{1.0, 3.0};

	REQUIRE(x - y == interval<double>{1.0, 7.0});
	REQUIRE(x - 2.0 == interval<double>{2.0, 6.0});
	REQUIRE(10.0 - y == interval<double>{7.0, 9.0});
}

TEST_CASE("interval arithmetic multiplies intervals across sign cases", "[intervals]")
{
	using quest_qsvt::intervals::interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	REQUIRE(interval<double>{2.0, 3.0} * interval<double>{4.0, 5.0} ==
			interval<double>{8.0, 15.0});
	REQUIRE(interval<double>{-3.0, -2.0} * interval<double>{4.0, 5.0} ==
			interval<double>{-15.0, -8.0});
	REQUIRE(interval<double>{-2.0, 3.0} * interval<double>{-5.0, 7.0} ==
			interval<double>{-15.0, 21.0});
	REQUIRE(interval<double>{-2.0, 3.0} * 2.0 == interval<double>{-4.0, 6.0});
	REQUIRE(2.0 * interval<double>{-2.0, 3.0} == interval<double>{-4.0, 6.0});
}

TEST_CASE("interval arithmetic divides by nonzero intervals and scalar endpoints", "[intervals]")
{
	using quest_qsvt::intervals::interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const quotient = interval<double>{2.0, 6.0} / interval<double>{2.0, 4.0};
	REQUIRE(quotient.contains(interval<double>{0.5, 3.0}));

	REQUIRE(interval<double>{2.0, 6.0} / 2.0 == interval<double>{1.0, 3.0});

	auto const scalar_quotient = 8.0 / interval<double>{2.0, 4.0};
	REQUIRE(scalar_quotient.contains(interval<double>{2.0, 4.0}));

	auto const negative_denominator = interval<double>{2.0, 6.0} / interval<double>{-4.0, -2.0};
	REQUIRE(negative_denominator.contains(interval<double>{-3.0, -0.5}));
}

TEST_CASE("interval division by zero-containing denominator returns unbounded interval",
		  "[intervals]")
{
	using quest_qsvt::intervals::interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const quotient = interval<double>{1.0, 2.0} / interval<double>{-1.0, 1.0};

	REQUIRE(std::isinf(quotient.lower()));
	REQUIRE(std::isinf(quotient.upper()));
	REQUIRE(quotient.lower() < 0.0);
	REQUIRE(quotient.upper() > 0.0);

	auto const singleton_zero = interval<double>{1.0, 2.0} / interval<double>::point(0.0);
	REQUIRE(std::isinf(singleton_zero.lower()));
	REQUIRE(std::isinf(singleton_zero.upper()));
	REQUIRE(singleton_zero.lower() < 0.0);
	REQUIRE(singleton_zero.upper() > 0.0);
}

TEST_CASE("interval arithmetic handles unbounded operands", "[intervals]")
{
	using quest_qsvt::intervals::interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const infinity = std::numeric_limits<double>::infinity();

	auto const finite_plus_unbounded = interval<double>{1.0, 2.0} + interval<double>{-infinity, 5.0};
	REQUIRE(std::isinf(finite_plus_unbounded.lower()));
	REQUIRE(finite_plus_unbounded.lower() < 0.0);
	REQUIRE(finite_plus_unbounded.upper() == 7.0);

	auto const zero_times_unbounded =
		interval<double>::point(0.0) * interval<double>{-infinity, infinity};
	REQUIRE(zero_times_unbounded == interval<double>::point(0.0));

	auto const crossing_times_unbounded =
		interval<double>{-1.0, 1.0} * interval<double>{-infinity, infinity};
	REQUIRE(std::isinf(crossing_times_unbounded.lower()));
	REQUIRE(std::isinf(crossing_times_unbounded.upper()));
	REQUIRE(crossing_times_unbounded.lower() < 0.0);
	REQUIRE(crossing_times_unbounded.upper() > 0.0);
}

TEST_CASE("empty intervals are absorbing for arithmetic", "[intervals]")
{
	using quest_qsvt::intervals::interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const empty = interval<double>::empty();
	auto const x = interval<double>{1.0, 2.0};

	REQUIRE((empty + x).is_empty());
	REQUIRE((x - empty).is_empty());
	REQUIRE((empty * x).is_empty());
	REQUIRE((empty / interval<double>{-1.0, 1.0}).is_empty());
	REQUIRE((x / empty).is_empty());
}

TEST_CASE("interval abs covers sign cases and empty input", "[intervals]")
{
	using quest_qsvt::intervals::abs;
	using quest_qsvt::intervals::interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	REQUIRE(abs(interval<double>{1.0, 3.0}) == interval<double>{1.0, 3.0});
	REQUIRE(abs(interval<double>{-3.0, -2.0}) == interval<double>{2.0, 3.0});
	REQUIRE(abs(interval<double>{-2.0, 3.0}) == interval<double>{0.0, 3.0});
	REQUIRE(abs(interval<double>{-4.0, 3.0}) == interval<double>{0.0, 4.0});
	REQUIRE(abs(interval<double>::empty()).is_empty());
}

TEST_CASE("interval sqrt clamps lower domain and encloses inexact roots", "[intervals]")
{
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::sqrt;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const clamped = sqrt(interval<double>{-1.0, 4.0});
	REQUIRE(clamped == interval<double>{0.0, 2.0});

	REQUIRE(sqrt(interval<double>{-4.0, -1.0}).is_empty());
	REQUIRE(sqrt(interval<double>::empty()).is_empty());

	auto const root_two = sqrt(interval<double>{2.0, 2.0});
	REQUIRE(root_two.contains(std::sqrt(2.0)));
	REQUIRE(root_two.lower() <= root_two.upper());
}

TEST_CASE("interval exp and log apply monotone outward rounding with domains", "[intervals]")
{
	using quest_qsvt::intervals::exp;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::log;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const exp_result = exp(interval<double>{0.0, 1.0});
	REQUIRE(exp_result.contains(interval<double>{1.0, std::exp(1.0)}));

	auto const log_result = log(interval<double>{1.0, std::exp(1.0)});
	REQUIRE(log_result.contains(interval<double>{0.0, 1.0}));

	auto const clamped = log(interval<double>{-1.0, std::exp(1.0)});
	REQUIRE(std::isinf(clamped.lower()));
	REQUIRE(clamped.lower() < 0.0);
	REQUIRE(clamped.upper() >= 1.0);

	REQUIRE(log(interval<double>{-2.0, 0.0}).is_empty());
	REQUIRE(log(interval<double>::empty()).is_empty());
	REQUIRE(exp(interval<double>::empty()).is_empty());
}

TEST_CASE("decorated elementary functions lower decorations on domain violations",
		  "[intervals]")
{
	using quest_qsvt::intervals::decorated_interval;
	using quest_qsvt::intervals::decoration;
	using quest_qsvt::intervals::interval;
	using quest_qsvt::intervals::log;
	using quest_qsvt::intervals::sqrt;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const sqrt_domain_crossing =
		sqrt(decorated_interval<double>{interval<double>{-1.0, 4.0}, decoration::com});
	REQUIRE(sqrt_domain_crossing.bare() == interval<double>{0.0, 2.0});
	REQUIRE(sqrt_domain_crossing.decoration_value() == decoration::trv);

	auto const sqrt_inside =
		sqrt(decorated_interval<double>{interval<double>{1.0, 4.0}, decoration::dac});
	REQUIRE(sqrt_inside.bare() == interval<double>{1.0, 2.0});
	REQUIRE(sqrt_inside.decoration_value() == decoration::dac);

	auto const log_domain_crossing =
		log(decorated_interval<double>{interval<double>{0.0, 1.0}, decoration::com});
	REQUIRE(log_domain_crossing.decoration_value() == decoration::trv);
	REQUIRE(std::isinf(log_domain_crossing.bare().lower()));

	REQUIRE(sqrt(decorated_interval<double>::nai()).is_nai());
}

TEST_CASE("fmt formats bare intervals and decorated intervals", "[intervals]")
{
	using quest_qsvt::intervals::decorated_interval;
	using quest_qsvt::intervals::decoration;
	using quest_qsvt::intervals::interval;

	REQUIRE(fmt::format("{}", interval<double>::empty()) == "empty");
	REQUIRE(fmt::format("{}", interval<double>{1.0, 2.0}) == "[1, 2]");
	REQUIRE(fmt::format("{:.1f}", interval<double>{1.0, 2.0}) == "[1.0, 2.0]");
	REQUIRE(fmt::format("{}", decorated_interval<double>{interval<double>{1.0, 2.0},
														 decoration::com}) == "[1, 2]_com");
	REQUIRE(fmt::format("{:.1f}", decorated_interval<double>{interval<double>{1.0, 2.0},
														   decoration::dac}) == "[1.0, 2.0]_dac");
	REQUIRE(fmt::format("{}", decorated_interval<double>::nai()) == "nai");
}

TEST_CASE("interval arithmetic encloses inexact decimal addition", "[intervals]")
{
	using quest_qsvt::intervals::interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	auto const sum = interval<double>::point(0.1) + interval<double>::point(0.2);

	REQUIRE(sum.contains(0.3));
	REQUIRE(sum.lower() <= 0.3);
	REQUIRE(0.3 <= sum.upper());
	REQUIRE(sum.lower() <= sum.upper());
}

TEST_CASE("interval scalar overloads enclose non-exact scalar conversions", "[intervals]")
{
	using quest_qsvt::intervals::interval;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	constexpr auto non_exact_integer = 9'007'199'254'740'993LL;
	auto const integer_sum = interval<double>::point(0.0) + non_exact_integer;

	REQUIRE_FALSE(integer_sum.singleton());
	REQUIRE(integer_sum.lower() <= 9'007'199'254'740'992.0);
	REQUIRE(9'007'199'254'740'994.0 <= integer_sum.upper());

	auto const long_double_value = std::nextafter(1.0L, 2.0L);
	auto const long_double_sum = interval<double>::point(0.0) + long_double_value;

	REQUIRE(static_cast<long double>(long_double_sum.lower()) <= long_double_value);
	REQUIRE(long_double_value <= static_cast<long double>(long_double_sum.upper()));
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

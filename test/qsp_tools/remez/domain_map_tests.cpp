#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <complex>
#include <concepts>
#include <string>
#include <utility>

#include "remez.hpp"

namespace {
using qsp_tools::critical_point::interval_t;
using qsp_tools::remez::RemezDomainMap;
using qsp_tools::remez::RemezPolynomial;

template <typename Scalar>
concept MappableArgument = requires(RemezDomainMap<double> const& map,
                                    Scalar const& argument) {
	map.standard_argument(argument);
};
}  // namespace

TEMPLATE_TEST_CASE("Remez integer point evaluation retains real coordinates",
                   "[unit][remez][domain-map][integral]", float, double,
                   long double) {
	using Real = TestType;
	auto const map =
			RemezDomainMap<Real>::create(interval_t<Real>{Real{-0.25}, Real{0.75}});
	REQUIRE(map);

	// Check the public result contract before invoking the old integral path,
	// whose fractional radius truncates to zero. This keeps RED a test failure.
	constexpr auto owns_real =
			std::same_as<decltype(map->standard_argument(0)), Real>;
	REQUIRE(owns_real);
	if constexpr (owns_real) {
		SECTION("fractional center and radius preserve the mapped value") {
			REQUIRE(map->standard_argument(0) == Real{-0.5});
		}

		SECTION("nonzero integral radius does not truncate the quotient") {
			auto const shifted =
					RemezDomainMap<Real>::create(interval_t<Real>{Real{2}, Real{6}});
			REQUIRE(shifted);
			REQUIRE(shifted->standard_argument(3) == Real{-0.5});
		}

		SECTION("polynomial evaluation preserves mapped coordinates and value") {
			auto coefficients = typename RemezPolynomial<Real>::vector_type{2};
			coefficients << Real{0.125}, Real{0.5};
			auto const polynomial = RemezPolynomial<Real>::create(
					std::move(coefficients), interval_t<Real>{Real{2}, Real{6}});
			REQUIRE(polynomial);
			REQUIRE(std::same_as<decltype(polynomial->evaluate(3)), Real>);
			REQUIRE(polynomial->evaluate(3) == Real{-0.125});
		}
	}
}

TEST_CASE("Remez domain mapping rejects unsupported scalar conversions",
          "[unit][remez][domain-map][constraints]") {
	REQUIRE_FALSE(MappableArgument<std::string>);
	REQUIRE_FALSE(MappableArgument<std::complex<int>>);
}

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <complex>
#include <concepts>
#include <cstdint>
#include <limits>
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

template <typename Scalar>
concept EvaluatableArgument = requires(RemezPolynomial<double> const& polynomial,
                                       Scalar const& argument) {
	polynomial.evaluate(argument);
};

auto linear_polynomial() -> RemezPolynomial<double> {
	auto coefficients = Eigen::VectorXd{2};
	coefficients << 0.125, 0.5;
	auto polynomial = RemezPolynomial<double>::create(
			std::move(coefficients), interval_t<double>{-0.25, 0.75});
	REQUIRE(polynomial);
	return std::move(*polynomial);
}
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
			REQUIRE(map->standard_argument(0U) == Real{-0.5});
			REQUIRE(map->standard_argument(char{0}) == Real{-0.5});
			REQUIRE(map->standard_argument(false) == Real{-0.5});
			REQUIRE(map->standard_argument(true) == Real{1.5});
			auto const point = 0;
			REQUIRE(map->template standard_argument<int const&>(point) ==
			        Real{-0.5});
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
	REQUIRE_FALSE(EvaluatableArgument<std::string>);
	REQUIRE_FALSE(EvaluatableArgument<std::complex<int>>);
	using Expression = decltype(std::declval<autodiff::dual>() * 2.0);
	REQUIRE_FALSE(MappableArgument<Expression>);
	REQUIRE_FALSE(EvaluatableArgument<Expression>);
}

TEMPLATE_TEST_CASE("Remez integral range follows explicit real conversion",
                   "[unit][remez][domain-map][integral]", float, double,
                   long double) {
	using Real = TestType;
	auto const map =
			RemezDomainMap<Real>::create(interval_t<Real>{Real{-1}, Real{1}});
	REQUIRE(map);
	auto const check = [&]<std::integral Integer>(Integer point) {
		REQUIRE(std::same_as<decltype(map->standard_argument(point)), Real>);
		// The identity map isolates the specified conversion contract, including
		// integers whose rounded Real value lies outside the integer range.
		REQUIRE(map->standard_argument(point) == static_cast<Real>(point));
	};
	check(std::numeric_limits<std::int64_t>::min());
	check(std::numeric_limits<std::int64_t>::max());
	check(std::numeric_limits<std::uint64_t>::max());
	check(std::uint64_t{16777217});
	check(std::uint64_t{9007199254740993});
}

TEMPLATE_TEST_CASE("Remez floating and complex maps retain their scalar types",
                   "[unit][remez][domain-map][scalar]", float, double,
                   long double) {
	using Real = TestType;
	using Complex = std::complex<Real>;
	auto const map =
			RemezDomainMap<Real>::create(interval_t<Real>{Real{-0.25}, Real{0.75}});
	REQUIRE(map);
	REQUIRE(std::same_as<decltype(map->standard_argument(Real{})), Real>);
	REQUIRE(map->standard_argument(Real{}) == Real{-0.5});
	auto const point = Complex{Real{}, Real{0.25}};
	REQUIRE(std::same_as<decltype(map->standard_argument(point)), Complex>);
	REQUIRE(map->standard_argument(point) == Complex{Real{-0.5}, Real{0.5}});

	auto coefficients = typename RemezPolynomial<Real>::vector_type{2};
	coefficients << Real{0.125}, Real{0.5};
	auto const polynomial =
			RemezPolynomial<Real>::create(std::move(coefficients), map->domain());
	REQUIRE(polynomial);
	REQUIRE(std::same_as<decltype(polynomial->evaluate(point)), Complex>);
	REQUIRE(polynomial->evaluate(point) == Complex{Real{-0.125}, Real{0.25}});
}

TEST_CASE("Remez mapping and evaluation preserve interval enclosures",
          "[unit][remez][domain-map][interval]") {
	using Interval = interval_t<double>;
	auto const polynomial = linear_polynomial();
	auto const& map = polynomial.domain_map();
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);

	for (auto const point : {Interval::point(0.0), Interval{0.0, 0.5}}) {
		auto const mapped = map.standard_argument(point);
		auto const evaluated = polynomial.evaluate(point);
		REQUIRE(std::same_as<std::remove_cv_t<decltype(mapped)>, Interval>);
		REQUIRE(std::same_as<std::remove_cv_t<decltype(evaluated)>, Interval>);
		REQUIRE(mapped.contains(-0.5));
		REQUIRE(evaluated.contains(-0.125));
		if (point.lower_unchecked() != point.upper_unchecked()) {
			REQUIRE(mapped.contains(0.5));
			REQUIRE(evaluated.contains(0.375));
		}
	}
}

TEMPLATE_TEST_CASE("Remez autodiff results own values and derivatives",
                   "[unit][remez][domain-map][autodiff]", autodiff::dual,
                   autodiff::dual2nd) {
	using Dual = TestType;
	auto input = Dual{0.0};
	autodiff::seed(autodiff::wrt(input));
	auto const results = [&] {
		auto coefficients = Eigen::VectorXd{3};
		coefficients << 0.125, 0.5, 0.125;
		auto const polynomial = RemezPolynomial<double>::create(
				std::move(coefficients), interval_t<double>{-0.25, 0.75});
		REQUIRE(polynomial);
		auto const mapped = polynomial->domain_map().standard_argument(input);
		auto const evaluated = polynomial->evaluate(input);
		REQUIRE(std::same_as<std::remove_cv_t<decltype(mapped)>, Dual>);
		REQUIRE(std::same_as<std::remove_cv_t<decltype(evaluated)>, Dual>);
		return std::pair{mapped, evaluated};
	}();
	input = 7.0;
	REQUIRE(autodiff::val(results.first) == -0.5);
	REQUIRE(autodiff::derivative<1>(results.first) == 2.0);
	REQUIRE(autodiff::val(results.second) == -0.1875);
	REQUIRE(autodiff::derivative<1>(results.second) == 0.5);
	if constexpr (std::same_as<Dual, autodiff::dual2nd>) {
		REQUIRE(autodiff::derivative<2>(results.first) == 0.0);
		REQUIRE(autodiff::derivative<2>(results.second) == 2.0);
	}
}

TEST_CASE("Remez interval autodiff mapping retains second-order enclosures",
          "[unit][remez][domain-map][autodiff][interval]") {
	using Interval = interval_t<double>;
	using Dual = autodiff::HigherOrderDual<2, Interval>;
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	REQUIRE(rounding);
	auto const results = [] {
		auto const polynomial = linear_polynomial();
		auto input = Dual{Interval{0.0, 0.5}};
		autodiff::seed(autodiff::wrt(input));
		auto const mapped = polynomial.domain_map().standard_argument(input);
		auto const evaluated = polynomial.evaluate(input);
		REQUIRE(std::same_as<std::remove_cv_t<decltype(mapped)>, Dual>);
		REQUIRE(std::same_as<std::remove_cv_t<decltype(evaluated)>, Dual>);
		return std::pair{mapped, evaluated};
	}();
	REQUIRE(autodiff::val(results.first).contains(-0.5));
	REQUIRE(autodiff::val(results.first).contains(0.5));
	REQUIRE(autodiff::derivative<1>(results.first).contains(2.0));
	REQUIRE(autodiff::derivative<2>(results.first).contains(0.0));
	REQUIRE(autodiff::val(results.second).contains(-0.125));
	REQUIRE(autodiff::val(results.second).contains(0.375));
	REQUIRE(autodiff::derivative<1>(results.second).contains(1.0));
	REQUIRE(autodiff::derivative<2>(results.second).contains(0.0));
}

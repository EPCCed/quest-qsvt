#include "foundation_test_support.hpp"

using namespace qsp_disc_norm_foundation_test;

TEST_CASE("Certified disc-norm configuration validates every scalar and count",
          "[unit][supnorm][disc][certified][foundation][config]") {
	using Options = polynomial::SupNormOptions<double>;
	using Config = polynomial::SupNormConfig<double>;
	auto const nan = std::numeric_limits<double>::quiet_NaN();
	auto const infinity = std::numeric_limits<double>::infinity();

	CHECK(Config::create(Options{}).has_value());
	CHECK_FALSE(Config::create(Options{.absolute_tolerance = -1.0}).has_value());
	CHECK_FALSE(Config::create(Options{.relative_tolerance = nan}).has_value());
	CHECK_FALSE(
			Config::create(Options{.coefficient_threshold = infinity}).has_value());
	CHECK_FALSE(Config::create(Options{.minimum_grid_size = 0}).has_value());
	CHECK(Config::create(Options{.maximum_grid_size = 0}).has_value());
	CHECK(Config::create(Options{.minimum_grid_size = 16, .maximum_grid_size = 8})
	          .has_value());
	CHECK_FALSE(
			Config::create(
					Options{.minimum_grid_size = std::numeric_limits<std::size_t>::max()})
					.has_value());
	CHECK(Config::create(
						Options{.maximum_adaptive_work = 0, .maximum_workspace_bytes = 0})
	          .has_value());
	CHECK_FALSE(
			Config::create(
					Options{.tail_policy = polynomial::CoefficientTailPolicy::Threshold,
	                .coefficient_threshold = -1.0})
					.has_value());
}

TEST_CASE("Certified disc-norm input validates data and survives moves",
          "[unit][supnorm][disc][certified][foundation][typestate]") {
	using Polynomial = polynomial::Monomial<std::complex<double>>;
	Polynomial const value{{{1.0, -0.25}, {0.5, 0.75}}};
	auto input = require_value(polynomial::make_certified_disc_norm_input(
			value, std::complex{0.25, -0.5}, 1.25));
	auto moved = std::move(input);

	CHECK(input.basis() == polynomial::Basis::Monomial);
	CHECK(moved.basis() == polynomial::Basis::Monomial);
	CHECK(input.center() == moved.center());
	CHECK(input.radius() == moved.radius());
	CHECK(std::ranges::equal(input.coefficients(), moved.coefficients()));
	auto assigned = require_value(polynomial::make_certified_disc_norm_input(
			Polynomial{{std::complex{2.0, 0.0}}}, std::complex{1.0, 0.0}, 0.5));
	assigned = std::move(moved);
	CHECK(std::ranges::equal(assigned.coefficients(), input.coefficients()));
	CHECK(std::ranges::equal(moved.coefficients(), input.coefficients()));

	auto const infinity = std::numeric_limits<double>::infinity();
	auto const nan = std::numeric_limits<double>::quiet_NaN();
	for (auto coefficient :
	     {std::complex{infinity, 0.0}, std::complex{0.0, infinity},
	      std::complex{nan, 0.0}, std::complex{0.0, nan}}) {
		Polynomial nonfinite{{{1.0, 0.0}, coefficient}};
		auto result = polynomial::make_certified_disc_norm_input(
				nonfinite, std::complex{0.0, 0.0}, 1.0);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error() == polynomial::SupNormFailure::NonFiniteCoefficient);
	}
	for (auto center :
	     {std::complex{nan, 0.0}, std::complex{0.0, nan},
	      std::complex{infinity, 0.0}, std::complex{0.0, infinity}}) {
		auto result =
				polynomial::make_certified_disc_norm_input(value, center, 1.0);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error() == polynomial::SupNormFailure::NonFiniteCenter);
	}
	for (auto radius : {-1.0, nan, infinity}) {
		auto result = polynomial::make_certified_disc_norm_input(
				value, std::complex{0.0, 0.0}, radius);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error() == polynomial::SupNormFailure::InvalidRadius);
	}

	auto const invalid_convention = polynomial::BasisParams<double>::hermite(
			static_cast<polynomial::HermiteConvention>(255));
	polynomial::Hermite<std::complex<double>> invalid_params{
			{{1.0, 0.0}}, 0, invalid_convention};
	auto invalid = polynomial::make_certified_disc_norm_input(
			invalid_params, std::complex{0.0, 0.0}, 1.0);
	REQUIRE_FALSE(invalid.has_value());
	CHECK(invalid.error() == polynomial::SupNormFailure::InvalidBasisParameters);
}

TEMPLATE_TEST_CASE(
		"Fixed endpoints run nontrivial native recurrences",
		"[unit][supnorm][disc][certified][foundation][endpoints-native]",
		float,
		long double) {
	using Real = TestType;
	using Complex = std::complex<Real>;
	auto config = require_value(polynomial::SupNormConfig<Real>::create(
			{.maximum_grid_size = 0,
	     .maximum_workspace_bytes = std::numeric_limits<std::size_t>::max()}));
	auto check = [&](auto const& value, Complex center, Real radius,
	                 polynomial::Basis expected_basis) {
		auto report = require_value(certify(value, center, radius, config));
		CHECK(std::isfinite(report.lower_bound()));
		CHECK(std::isfinite(report.upper_bound()));
		CHECK(report.lower_bound() <= report.upper_bound());
		CHECK(report.support().source_basis() == expected_basis);
		CHECK(report.work().native_recurrence_steps() > 0);
		CHECK(report.termination() == polynomial::SupNormTermination::GridLimit);
		REQUIRE(report.resource_evidence());
		CHECK(report.resource_evidence()->kind() ==
		      polynomial::SupNormResourceKind::GridSize);
	};

	check(polynomial::Chebyshev<Complex>{{Complex{Real{1}, Real{0}},
	                                      Complex{Real{0.5}, Real{-0.25}},
	                                      Complex{Real{-0.125}, Real{0.25}}}},
	      Complex{static_cast<Real>(0.2), static_cast<Real>(-0.1)}, Real{0.75},
	      polynomial::Basis::Chebyshev);
	check(polynomial::Laurent<Complex>{std::initializer_list<Complex>{
																				 Complex{Real{1}, Real{0}},
																				 Complex{Real{0.25}, Real{0}}},
	                                   -1},
	      Complex{Real{2}, Real{0}}, Real{0.25}, polynomial::Basis::Laurent);
}

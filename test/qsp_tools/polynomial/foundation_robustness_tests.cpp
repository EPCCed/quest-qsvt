#include "foundation_test_support.hpp"

using namespace qsp_disc_norm_foundation_test;

TEST_CASE("Native recurrence overflow is a typed arithmetic failure",
          "[unit][supnorm][disc][certified][foundation][overflow]") {
	using Complex = std::complex<double>;
	Eigen::VectorX<Complex> coefficients = Eigen::VectorX<Complex>::Zero(20);
	coefficients[19] = Complex{1.0, 0.0};
	polynomial::Chebyshev<Complex> const value{coefficients};
	auto result =
			certify(value, Complex{std::numeric_limits<double>::max() / 2.0, 0.0},
	            std::numeric_limits<double>::max() / 4.0);
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error() == polynomial::SupNormFailure::OutwardArithmeticFailure);
}

TEST_CASE("Outward disc-norm gap decisions use directed one-sided bounds",
          "[unit][supnorm][disc][certified][foundation][gap]") {
	auto const upper = std::nextafter(1.0, 2.0);
	auto const ulp = upper - 1.0;
	auto exact_config = require_value(polynomial::SupNormConfig<double>::create(
			{.absolute_tolerance = ulp, .relative_tolerance = 0.0}));
	auto below_config = require_value(polynomial::SupNormConfig<double>::create(
			{.absolute_tolerance = std::nextafter(ulp, 0.0),
	     .relative_tolerance = 0.0}));

	auto exact = require_value(polynomial::SupNormGapCertificate<double>::create(
			1.0, upper, exact_config));
	auto below = require_value(polynomial::SupNormGapCertificate<double>::create(
			1.0, upper, below_config));
	CHECK(exact.certified());
	CHECK_FALSE(below.certified());
	CHECK(exact.gap_upper_bound() <= exact.tolerance_lower_bound());
}

#include "foundation_test_support.hpp"

using namespace qsp_disc_norm_foundation_test;

TEST_CASE("Threshold evidence uses source monomial radius weights",
          "[unit][supnorm][disc][certified][foundation][tail]") {
	using Complex = std::complex<double>;
	auto const small = 1.0 / 128.0;
	auto const threshold = 1.0 / 64.0;
	polynomial::Monomial<Complex> const value{
			{Complex{1.0, 0.0}, Complex{-1.0, 0.0}, Complex{small, 0.0}}};
	auto config = require_value(polynomial::SupNormConfig<double>::create(
			{.tail_policy = polynomial::CoefficientTailPolicy::Threshold,
	     .coefficient_threshold = threshold,
	     .maximum_grid_size = 0,
	     .maximum_workspace_bytes = std::numeric_limits<std::size_t>::max()}));
	auto report = require_value(certify(value, Complex{2.0, 0.0}, 0.5, config));

	CHECK(report.tail().discarded_coefficient_count() == 1);
	CHECK(report.tail().applied());
	CHECK(report.tail().discarded_l1_upper_bound() >= small);
	// rho=max_|z-(2,0)|<=1/2 |z|=5/2, so |a2|rho^2=25/512.
	CHECK(report.tail().disc_weighted_upper_bound() >= 25.0 / 512.0);
	REQUIRE(report.support().retained_nonzero_support());
	CHECK(report.support().retained_nonzero_support()->last_exponent() == 1);
	auto const monomial_reference = independent_boundary_sample(
			[](HighComplex z) {
				return HighPrecision{1} - z +
		           ((HighPrecision{1} / HighPrecision{128}) * z * z);
			},
			{2.0, 0.0}, 0.5);
	CHECK(HighPrecision{report.upper_bound()} >= monomial_reference);

	auto chebyshev_report = require_value(certify(
			polynomial::Chebyshev<Complex>{{Complex{1.0, 0.0}, Complex{small, 0.0}}},
			Complex{}, 1.0, config));
	CHECK(chebyshev_report.support().source_basis() ==
	      polynomial::Basis::Chebyshev);
	CHECK(chebyshev_report.support().working_basis() ==
	      polynomial::Basis::Monomial);
	REQUIRE(chebyshev_report.support().converted_nonzero_support());
	CHECK(chebyshev_report.support()
	          .converted_nonzero_support()
	          ->first_exponent() == 0);
	CHECK(
			chebyshev_report.support().converted_nonzero_support()->last_exponent() ==
			1);
	CHECK(
			chebyshev_report.support().converted_nonzero_support()->nonzero_count() ==
			2);
	REQUIRE(chebyshev_report.support().retained_nonzero_support());
	CHECK(
			chebyshev_report.support().retained_nonzero_support()->first_exponent() ==
			0);
	CHECK(
			chebyshev_report.support().retained_nonzero_support()->last_exponent() ==
			0);
	CHECK(
			chebyshev_report.support().retained_nonzero_support()->nonzero_count() ==
			1);
	CHECK(chebyshev_report.tail().applied());
	CHECK(chebyshev_report.tail().discarded_coefficient_count() == 1);
	CHECK(chebyshev_report.tail().discarded_l1_upper_bound() >= small);
	CHECK(chebyshev_report.tail().disc_weighted_upper_bound() >= small);
	CHECK(chebyshev_report.termination() ==
	      polynomial::SupNormTermination::GridLimit);
	CHECK(HighPrecision{chebyshev_report.upper_bound()} >=
	      HighPrecision{129} / HighPrecision{128});
	REQUIRE(chebyshev_report.witness());
	CHECK(chebyshev_report.witness()->kind() ==
	      polynomial::SupNormWitnessKind::CenterPoint);
	CHECK(chebyshev_report.witness()->display_point() == Complex{});
	CHECK(chebyshev_report.lower_bound() == 1.0);
	CHECK(chebyshev_report.lower_bound() ==
	      chebyshev_report.witness()->magnitude_lower_bound());

	polynomial::Laurent<Complex> const laurent{
			{Complex{small, 0.0}, Complex{1.0, 0.0}, Complex{0.5, 0.0}}, -1};
	auto laurent_report =
			require_value(certify(laurent, Complex{2.0, 0.0}, 0.5, config));
	CHECK(laurent_report.tail().applied());
	CHECK(laurent_report.tail().discarded_coefficient_count() == 1);
	// delta=min_|z-(2,0)|<=1/2 |z|=3/2, so |a-1|/delta=1/192.
	CHECK(laurent_report.tail().disc_weighted_upper_bound() >= 1.0 / 192.0);
	auto const laurent_reference = independent_boundary_sample(
			[](HighComplex z) {
				return ((HighPrecision{1} / HighPrecision{128}) / z) +
		           HighPrecision{1} + (HighPrecision{0.5} * z);
			},
			{2.0, 0.0}, 0.5);
	CHECK(HighPrecision{laurent_report.upper_bound()} >= laurent_reference);

	SECTION("discarded terms cannot inflate the lower witness") {
		polynomial::Monomial<Complex> const cancellation{
				{Complex{1.0, 0.0}, Complex{-0.5, 0.0}}};
		auto cancellation_config =
				require_value(polynomial::SupNormConfig<double>::create(
						{.tail_policy = polynomial::CoefficientTailPolicy::Threshold,
		         .coefficient_threshold = 0.5,
		         .maximum_grid_size = 0,
		         .maximum_workspace_bytes =
		             std::numeric_limits<std::size_t>::max()}));
		auto cancellation_report = require_value(
				certify(cancellation, Complex{}, 1.0, cancellation_config));
		REQUIRE(cancellation_report.witness());
		CHECK(cancellation_report.tail().discarded_coefficient_count() == 1);
		CHECK(cancellation_report.lower_bound() == 0.5);
		CHECK(cancellation_report.lower_bound() ==
		      cancellation_report.witness()->magnitude_lower_bound());
	}
}

TEST_CASE("Threshold trimming rejects unsupported native-basis weights",
          "[unit][supnorm][disc][certified][foundation][tail-orthogonal]") {
	using Complex = std::complex<double>;
	auto config = require_value(polynomial::SupNormConfig<double>::create(
			{.tail_policy = polynomial::CoefficientTailPolicy::Threshold,
	     .coefficient_threshold = 0.01}));
	auto result = polynomial::make_certified_disc_norm_input(
										polynomial::Chebyshev<Complex>{
												{Complex{}, Complex{}, Complex{0.01, 0.0}}},
										Complex{}, 0.0)
	                  .and_then([&](auto input) {
											return polynomial::certify_sup_norm_on_disc(
													std::move(input), config);
										});
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error() ==
	      polynomial::SupNormFailure::UnsupportedCertifiedBasis);
}

TEST_CASE("Threshold trimming never weights exact-zero Laurent terms",
          "[unit][supnorm][disc][certified][foundation][tail-zero]") {
	using Complex = std::complex<double>;
	polynomial::Laurent<Complex> const value{{Complex{}, Complex{1.0, 0.0}}, -1};
	auto config = require_value(polynomial::SupNormConfig<double>::create(
			{.tail_policy = polynomial::CoefficientTailPolicy::Threshold,
	     .coefficient_threshold = 0.01}));
	auto report = require_value(certify(value, Complex{}, 1.0, config));
	CHECK(report.termination() ==
	      polynomial::SupNormTermination::AnalyticCompletion);
	CHECK(report.lower_bound() == 1.0);
	CHECK(report.upper_bound() == 1.0);
	CHECK(report.tail().discarded_coefficient_count() == 1);
	CHECK(report.tail().discarded_l1_upper_bound() == 0.0);
	CHECK(report.tail().disc_weighted_upper_bound() == 0.0);
}

TEST_CASE("Threshold zero and constant paths do not require radial geometry",
          "[unit][supnorm][disc][certified][foundation][tail-lazy]") {
	using Complex = std::complex<double>;
	auto const maximum = std::numeric_limits<double>::max();
	auto config = require_value(polynomial::SupNormConfig<double>::create(
			{.tail_policy = polynomial::CoefficientTailPolicy::Threshold,
	     .coefficient_threshold = 0.01}));

	auto zero = require_value(certify(polynomial::Monomial<Complex>{{Complex{}}},
	                                  Complex{maximum, maximum}, 0.0, config));
	CHECK(zero.lower_bound() == 0.0);
	CHECK(zero.upper_bound() == 0.0);

	auto constant =
			require_value(certify(polynomial::Monomial<Complex>{{Complex{1.0, 0.0}}},
	                          Complex{maximum, maximum}, 0.0, config));
	CHECK(constant.lower_bound() == 1.0);
	CHECK(constant.upper_bound() == 1.0);
}

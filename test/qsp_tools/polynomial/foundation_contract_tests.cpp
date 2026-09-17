#include "foundation_test_support.hpp"

using namespace qsp_disc_norm_foundation_test;

TEST_CASE("Certified disc-norm evidence types are separated and immutable",
          "[unit][supnorm][disc][certified][foundation][types]") {
	using Input = polynomial::CertifiedDiscNormInput<double>;
	using Report = polynomial::SupNormEnclosure<double>;
	using Estimate = polynomial::SupNormEstimate<double>;
	using Witness = polynomial::SupNormWitness<double>;
	using Rectangle = polynomial::ComplexRectangle<double>;
	using ResourceEvidence = polynomial::SupNormResourceEvidence;

	STATIC_REQUIRE_FALSE(std::default_initializable<Input>);
	STATIC_REQUIRE(std::copy_constructible<Input>);
	STATIC_REQUIRE(std::move_constructible<Input>);
	STATIC_REQUIRE(std::copy_constructible<Report>);
	STATIC_REQUIRE(std::move_constructible<Report>);
	STATIC_REQUIRE_FALSE(std::default_initializable<Report>);
	STATIC_REQUIRE_FALSE(std::convertible_to<Estimate, Report>);
	STATIC_REQUIRE_FALSE(std::constructible_from<Report, Estimate>);
	STATIC_REQUIRE_FALSE(std::constructible_from<Report, double, double>);
	STATIC_REQUIRE_FALSE(std::default_initializable<ResourceEvidence>);
	STATIC_REQUIRE_FALSE(std::is_aggregate_v<ResourceEvidence>);
	STATIC_REQUIRE_FALSE(std::is_aggregate_v<Report>);
	STATIC_REQUIRE_FALSE(HasPublicBoundsFactory<Report>);
	STATIC_REQUIRE_FALSE(ExposesDiscNormStorage<double>);
	STATIC_REQUIRE_FALSE(
			std::constructible_from<Witness, polynomial::SupNormWitnessKind,
	                            std::optional<polynomial::DyadicAngleProvenance>,
	                            Rectangle, std::complex<double>, double>);
	STATIC_REQUIRE_FALSE(
			std::constructible_from<Input, polynomial::Monomial<std::complex<double>>,
	                            std::complex<double>, double>);
	STATIC_REQUIRE_FALSE(DirectlyDiscCertifiable<Estimate>);
	STATIC_REQUIRE_FALSE(
			DirectlyDiscCertifiable<polynomial::Monomial<std::complex<double>>>);

	using FloatFunction = std::expected<polynomial::SupNormEnclosure<float>,
	                                    polynomial::SupNormFailure> (*)(
			polynomial::CertifiedDiscNormInput<float>,
			polynomial::SupNormConfig<float> const&);
	using DoubleFunction = std::expected<polynomial::SupNormEnclosure<double>,
	                                     polynomial::SupNormFailure> (*)(
			polynomial::CertifiedDiscNormInput<double>,
			polynomial::SupNormConfig<double> const&);
	using LongDoubleFunction =
			std::expected<polynomial::SupNormEnclosure<long double>,
	                  polynomial::SupNormFailure> (*)(
					polynomial::CertifiedDiscNormInput<long double>,
					polynomial::SupNormConfig<long double> const&);
	STATIC_REQUIRE(requires {
		static_cast<FloatFunction>(&polynomial::certify_sup_norm_on_disc);
		static_cast<DoubleFunction>(&polynomial::certify_sup_norm_on_disc);
		static_cast<LongDoubleFunction>(&polynomial::certify_sup_norm_on_disc);
	});
}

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
	assigned = std::move(assigned);
	CHECK(std::ranges::equal(assigned.coefficients(), input.coefficients()));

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

TEMPLATE_TEST_CASE("Fixed certified disc-norm endpoints link and run",
                   "[unit][supnorm][disc][certified][foundation][endpoints]",
                   float,
                   double,
                   long double) {
	using Real = TestType;
	using Complex = std::complex<Real>;
	polynomial::Monomial<Complex> const value{{Complex{Real{3}, Real{4}}}};
	auto report = require_value(certify(value, std::complex<Real>{}, Real{1}));
	CHECK(report.lower_bound() == Real{5});
	CHECK(report.upper_bound() == Real{5});
	CHECK(report.center() == Complex{});
	CHECK(report.radius() == Real{1});
	CHECK(report.rigor() == polynomial::SupNormRigor::Exact);
	CHECK(report.termination() ==
	      polynomial::SupNormTermination::AnalyticCompletion);
	REQUIRE(report.gap_certificate());
	CHECK(report.gap_certificate()->certified());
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
	      Complex{Real{0.2}, Real{-0.1}}, Real{0.75},
	      polynomial::Basis::Chebyshev);
	check(polynomial::Laurent<Complex>{std::initializer_list<Complex>{
																				 Complex{Real{1}, Real{0}},
																				 Complex{Real{0.25}, Real{0}}},
	                                   -1},
	      Complex{Real{2}, Real{0}}, Real{0.25}, polynomial::Basis::Laurent);
}

#include "foundation_test_support.hpp"

using namespace qsp_disc_norm_foundation_test;

TEST_CASE(
		"Certified disc norm handles zero constants point discs and monomials",
		"[unit][supnorm][disc][certified][foundation][analytic]") {
	using Complex = std::complex<double>;

	SECTION("zero") {
		polynomial::Laurent<Complex> const zero{
				std::initializer_list<Complex>{Complex{}}, -8};
		auto report = require_value(certify(zero, Complex{0.0, 0.0}, 1.0));
		CHECK(report.lower_bound() == 0.0);
		CHECK(report.upper_bound() == 0.0);
		CHECK(report.rigor() == polynomial::SupNormRigor::Exact);
		CHECK(report.termination() ==
		      polynomial::SupNormTermination::AnalyticCompletion);
		CHECK_FALSE(report.support().source_nonzero_support().has_value());
	}

	SECTION("radius zero uses an outward point evaluation") {
		polynomial::Chebyshev<Complex> const value{
				{{0.25, -0.5}, {0.75, 0.125}, {-0.2, 0.3}}};
		auto const center = Complex{0.4, -0.2};
		auto const reference = std::abs(value.evaluate(center));
		auto report = require_value(certify(value, center, 0.0));
		CHECK(contains(report, reference));
		CHECK(report.termination() ==
		      polynomial::SupNormTermination::AnalyticCompletion);
		REQUIRE(report.witness());
		CHECK(report.witness()->kind() ==
		      polynomial::SupNormWitnessKind::CenterPoint);
		CHECK_FALSE(report.witness()->angle().has_value());
	}

	SECTION("positive monomial on an arbitrary disc") {
		polynomial::Monomial<Complex> const value{
				{Complex{}, Complex{}, Complex{}, Complex{2.0, 0.0}}};
		auto report = require_value(certify(value, Complex{3.0, 4.0}, 1.0));
		CHECK(contains(report, 432.0));
		CHECK(report.termination() ==
		      polynomial::SupNormTermination::AnalyticCompletion);
		REQUIRE(report.witness());
		CHECK(report.witness()->kind() ==
		      polynomial::SupNormWitnessKind::AnalyticRadialOutward);
		CHECK_FALSE(report.witness()->angle().has_value());
		CHECK(report.witness()->point().real().contains(3.6));
		CHECK(report.witness()->point().imaginary().contains(4.8));
		REQUIRE(report.support().source_nonzero_support());
		CHECK(report.support().source_nonzero_support()->first_exponent() == 3);
	}

	SECTION("negative Laurent monomial on a pole-free disc") {
		polynomial::Laurent<Complex> const value{
				std::initializer_list<Complex>{Complex{2.0, 0.0}}, -2};
		auto report = require_value(certify(value, Complex{3.0, 4.0}, 1.0));
		CHECK(contains(report, 0.125));
		CHECK(report.termination() ==
		      polynomial::SupNormTermination::AnalyticCompletion);
		REQUIRE(report.witness());
		CHECK(report.witness()->kind() ==
		      polynomial::SupNormWitnessKind::AnalyticRadialInward);
		CHECK_FALSE(report.witness()->angle().has_value());
		CHECK(report.witness()->point().real().contains(2.4));
		CHECK(report.witness()->point().imaginary().contains(3.2));
	}
}

TEST_CASE("Pole-free Laurent monomials retain a positive near-tangent distance",
          "[unit][supnorm][disc][certified][foundation][analytic-delta]") {
	using Complex = std::complex<double>;
	using HighPrecision = boost::multiprecision::cpp_dec_float_100;
	auto const radius = std::nextafter(std::sqrt(2.0), 0.0);
	polynomial::Laurent<Complex> const value{
			std::initializer_list<Complex>{Complex{1.0, 0.0}}, -1};
	auto report = require_value(certify(value, Complex{1.0, 1.0}, radius));
	auto const reference =
			HighPrecision{1} / (sqrt(HighPrecision{2}) - HighPrecision{radius});

	CHECK(std::isfinite(report.lower_bound()));
	CHECK(std::isfinite(report.upper_bound()));
	CHECK(HighPrecision{report.lower_bound()} <= reference);
	CHECK(reference <= HighPrecision{report.upper_bound()});
	REQUIRE(report.witness());
	CHECK(report.witness()->kind() ==
	      polynomial::SupNormWitnessKind::AnalyticRadialInward);
}

TEST_CASE("Radius-zero native recurrences enclose independent basis formulas",
          "[unit][supnorm][disc][certified][foundation][analytic-point]") {
	using Complex = std::complex<double>;
	auto check = [](auto const& value, Complex center,
	                HighComplex reference_value) {
		auto report = require_value(certify(value, center, 0.0));
		auto const reference =
				sqrt(reference_value.real() * reference_value.real() +
		         reference_value.imag() * reference_value.imag());
		CHECK(HighPrecision{report.lower_bound()} <= reference);
		CHECK(reference <= HighPrecision{report.upper_bound()});
		REQUIRE(report.witness());
		CHECK(report.witness()->kind() ==
		      polynomial::SupNormWitnessKind::CenterPoint);
	};

	auto const center = Complex{0.4, -0.2};
	auto const z =
			HighComplex{HighPrecision{center.real()}, HighPrecision{center.imag()}};
	auto const one = HighPrecision{1};
	auto const two = HighPrecision{2};
	check(
			polynomial::Chebyshev<Complex>{{Complex{}, Complex{}, Complex{1.0, 0.0}}},
			center, (two * z * z) - one);

	auto const physicists = polynomial::BasisParams<double>::hermite(
			polynomial::HermiteConvention::Physicists);
	check(
			polynomial::Hermite<Complex>{
					{Complex{}, Complex{}, Complex{1.0, 0.0}}, 0, physicists},
			center, (HighPrecision{4} * z * z) - two);
	auto const probabilists = polynomial::BasisParams<double>::hermite(
			polynomial::HermiteConvention::Probabilists);
	check(
			polynomial::Hermite<Complex>{
					{Complex{}, Complex{}, Complex{1.0, 0.0}}, 0, probabilists},
			center, (z * z) - one);

	auto const alpha_value = 0.1;
	auto laguerre_parameters =
			require_value(polynomial::BasisParams<double>::laguerre(alpha_value));
	auto const alpha = HighPrecision{alpha_value};
	auto const alpha_plus_one = HighPrecision{alpha + one};
	auto const alpha_plus_two = HighPrecision{alpha + two};
	check(
			polynomial::Laguerre<Complex>{
					{Complex{}, Complex{1.0, 0.0}}, 0, laguerre_parameters},
			Complex{}, HighComplex{alpha_plus_one, HighPrecision{}});
	check(
			polynomial::Laguerre<Complex>{
					{Complex{}, Complex{}, Complex{1.0, 0.0}}, 0, laguerre_parameters},
			center,
			(z * z / two) - (alpha_plus_two * z) +
					HighComplex{(alpha_plus_one * alpha_plus_two) / two,
	                    HighPrecision{}});

	auto jacobi_parameters =
			require_value(polynomial::BasisParams<double>::jacobi(1.0, 0.0));
	check(
			polynomial::Jacobi<Complex>{
					{Complex{}, Complex{}, Complex{1.0, 0.0}}, 0, jacobi_parameters},
			center, (HighPrecision{2.5} * z * z) + z - HighPrecision{0.5});
	check(polynomial::Laurent<Complex>{std::initializer_list<Complex>{
																				 Complex{}, Complex{1.0, 0.0},
																				 Complex{2.0, 0.0}},
	                                   -1},
	      Complex{}, HighComplex{HighPrecision{1}, HighPrecision{}});
}

TEST_CASE("Native recurrences stop at the exact active support",
          "[unit][supnorm][disc][certified][foundation][active-support]") {
	using Complex = std::complex<double>;
	Eigen::VectorX<Complex> coefficients = Eigen::VectorX<Complex>::Zero(1024);
	coefficients[0] = Complex{1.0, 0.0};
	coefficients[1] = Complex{1.0, 0.0};
	polynomial::Chebyshev<Complex> const value{std::move(coefficients)};

	auto report =
			require_value(certify(value, Complex{}, 10.0, no_grid_config()));
	CHECK(std::isfinite(report.lower_bound()));
	CHECK(std::isfinite(report.upper_bound()));
	CHECK(contains(report, 11.0));
	REQUIRE(report.support().source_nonzero_support());
	CHECK(report.support().source_nonzero_support()->last_exponent() == 1);
	// One P1 advance for the center-point witness and one for the whole-disc
	// majorant; the 1022 exact trailing zeros perform no recurrence work.
	CHECK(report.work().native_recurrence_steps() == 2);
	CHECK(report.work().adaptive_native_recurrence_steps() == 0);
	CHECK(report.termination() == polynomial::SupNormTermination::GridLimit);
}

TEST_CASE("Analytic endpoints restore the caller rounding mode",
          "[unit][supnorm][disc][certified][foundation][analytic-rounding]") {
	using Complex = std::complex<double>;
	struct RoundingRestore {
		int original;
		~RoundingRestore() { std::fesetround(original); }
	} const restore{std::fegetround()};
	REQUIRE(std::fesetround(FE_DOWNWARD) == 0);

	auto constant = certify(polynomial::Monomial<Complex>{{Complex{3.0, 4.0}}},
	                        Complex{}, 1.0);
	REQUIRE(constant.has_value());
	CHECK(std::fegetround() == FE_DOWNWARD);
	auto point = certify(polynomial::Chebyshev<Complex>{{Complex{0.25, -0.5},
	                                                     Complex{0.75, 0.125}}},
	                     Complex{0.4, -0.2}, 0.0);
	REQUIRE(point.has_value());
	CHECK(std::fegetround() == FE_DOWNWARD);
	auto monomial =
			certify(polynomial::Monomial<Complex>{{Complex{}, Complex{1.0, 0.0}}},
	            Complex{1.0, 1.0}, 0.25);
	REQUIRE(monomial.has_value());
	CHECK(std::fegetround() == FE_DOWNWARD);
	auto native = certify(
			polynomial::Chebyshev<Complex>{
					{Complex{0.5, -0.25}, Complex{0.75, 0.5}, Complex{-0.125, 0.25}}},
			Complex{0.2, -0.1}, 0.75, no_grid_config());
	REQUIRE(native.has_value());
	CHECK(native->termination() == polynomial::SupNormTermination::GridLimit);
	CHECK(std::fegetround() == FE_DOWNWARD);
}

TEST_CASE("Analytic work evidence counts structural power and proof events",
          "[unit][supnorm][disc][certified][foundation][analytic-work]") {
	using Complex = std::complex<double>;
	using Laurent = polynomial::Laurent<Complex>;
	auto power_work = [](std::uint64_t exponent) -> std::size_t {
		return exponent == 0
		           ? 0
		           : static_cast<std::size_t>(std::popcount(exponent)) +
		                 static_cast<std::size_t>(std::bit_width(exponent)) - 1;
	};
	auto run = [](int exponent) {
		auto const center = exponent < 0 ? Complex{2.0, 0.0} : Complex{};
		return require_value(certify(
				Laurent{std::initializer_list<Complex>{Complex{1.0, 0.0}}, exponent},
				center, 1.0));
	};
	auto checked_total = [](polynomial::SupNormWork const& work) {
		return work.coefficient_scans() + work.native_recurrence_steps() +
		       work.point_evaluations() + work.interval_operations() +
		       work.exact_geometry_proofs() + work.fft_twiddles() +
		       work.fft_butterflies() + work.arcs_constructed() +
		       work.arcs_evaluated() + work.arc_refinements() +
		       work.uniform_rebuilds();
	};

	auto positive_one = run(1);
	auto positive_power = run(8);
	auto positive_mixed = run(13);
	auto positive_large = run(std::numeric_limits<int>::max());
	CHECK(positive_power.work().interval_operations() -
	          positive_one.work().interval_operations() ==
	      power_work(8) - power_work(1));
	CHECK(positive_mixed.work().interval_operations() -
	          positive_one.work().interval_operations() ==
	      power_work(13) - power_work(1));
	CHECK(
			positive_large.work().interval_operations() -
					positive_one.work().interval_operations() ==
			power_work(static_cast<std::uint64_t>(std::numeric_limits<int>::max())) -
					power_work(1));
	auto const positive_fixed_work =
			positive_one.work().interval_operations() - power_work(1);
	CHECK(positive_large.work().interval_operations() ==
	      positive_fixed_work + power_work(static_cast<std::uint64_t>(
																	std::numeric_limits<int>::max())));
	CHECK(positive_large.work().total_work_units() ==
	      positive_large.work().coefficient_scans() +
	          positive_large.work().interval_operations());

	auto negative_one = run(-1);
	auto negative_large = run(std::numeric_limits<int>::min());
	auto const negative_large_magnitude = static_cast<std::uint64_t>(
			-static_cast<std::int64_t>(std::numeric_limits<int>::min()));
	CHECK(negative_large.work().interval_operations() -
	          negative_one.work().interval_operations() ==
	      power_work(negative_large_magnitude) - power_work(1));
	auto const negative_fixed_work =
			negative_one.work().interval_operations() - power_work(1);
	CHECK(negative_large.work().interval_operations() ==
	      negative_fixed_work + power_work(negative_large_magnitude));
	CHECK(negative_large.work().exact_geometry_proofs() == 1);
	CHECK(negative_large.work().total_work_units() ==
	      negative_large.work().coefficient_scans() +
	          negative_large.work().interval_operations() +
	          negative_large.work().exact_geometry_proofs());
	for (auto const* report : {&positive_one, &positive_power, &positive_mixed,
	                           &positive_large, &negative_one, &negative_large}) {
		CHECK(report->work().point_evaluations() == 0);
		CHECK(report->work().total_work_units() == checked_total(report->work()));
	}
	CHECK(positive_one.work().exact_geometry_proofs() == 0);
	CHECK(positive_power.work().exact_geometry_proofs() == 0);
	CHECK(positive_mixed.work().exact_geometry_proofs() == 0);
	CHECK(positive_large.work().exact_geometry_proofs() == 0);
	CHECK(negative_one.work().exact_geometry_proofs() > 0);
	CHECK(negative_large.work().exact_geometry_proofs() > 0);

	auto point = require_value(
			certify(polynomial::Chebyshev<Complex>{{Complex{}, Complex{1.0, 0.0}}},
	            Complex{0.25, -0.5}, 0.0));
	CHECK(point.work().point_evaluations() == 1);
	CHECK(point.work().native_recurrence_steps() == 1);
	CHECK(point.work().total_work_units() == checked_total(point.work()));

	auto empty = require_value(
			certify(polynomial::Monomial<Complex>{}, Complex{0.25, -0.5}, 0.0));
	CHECK(empty.work().point_evaluations() == 0);
	CHECK(empty.work().native_recurrence_steps() == 0);
	auto one_coefficient_point = require_value(
			certify(Laurent{std::initializer_list<Complex>{Complex{1.0, 0.0}}, 1},
	            Complex{0.25, -0.5}, 0.0));
	CHECK(one_coefficient_point.work().point_evaluations() == 1);
	CHECK(one_coefficient_point.work().native_recurrence_steps() == 0);
	CHECK(one_coefficient_point.work().interval_operations() >= power_work(1));
}

TEMPLATE_TEST_CASE("Laurent pole geometry is exact and precedes trimming",
                   "[unit][supnorm][disc][certified][foundation][pole]",
                   float,
                   double,
                   long double) {
	using Real = TestType;
	using Complex = std::complex<Real>;
	using Laurent = polynomial::Laurent<Complex>;
	auto const center = Complex{Real{3}, Real{4}};
	auto const below = std::nextafter(Real{5}, Real{0});
	auto const above =
			std::nextafter(Real{5}, std::numeric_limits<Real>::infinity());
	auto const coefficient = std::numeric_limits<Real>::epsilon() / Real{4};
	auto const threshold = std::numeric_limits<Real>::epsilon();
	Laurent const pole{
			std::initializer_list<Complex>{Complex{coefficient, Real{0}}}, -1};
	auto threshold_config = require_value(polynomial::SupNormConfig<Real>::create(
			{.tail_policy = polynomial::CoefficientTailPolicy::Threshold,
	     .coefficient_threshold = threshold}));

	for (auto radius : {Real{5}, above}) {
		auto report =
				require_value(certify(pole, center, radius, threshold_config));
		CHECK(std::isinf(report.lower_bound()));
		CHECK(std::isinf(report.upper_bound()));
		CHECK(report.rigor() == polynomial::SupNormRigor::Exact);
		CHECK(report.termination() == polynomial::SupNormTermination::LaurentPole);
		CHECK(report.tail().policy() ==
		      polynomial::CoefficientTailPolicy::Threshold);
		CHECK_FALSE(report.tail().applied());
		CHECK(report.tail().discarded_coefficient_count() == 0);
	}

	auto outside = require_value(certify(pole, center, below, threshold_config));
	CHECK(outside.termination() != polynomial::SupNormTermination::LaurentPole);
	CHECK(std::isfinite(outside.upper_bound()));

	auto const denormal = std::numeric_limits<Real>::denorm_min();
	auto subnormal_pole = require_value(
			certify(pole, Complex{denormal, 0.0}, denormal, threshold_config));
	CHECK(subnormal_pole.termination() ==
	      polynomial::SupNormTermination::LaurentPole);

	auto const large = std::numeric_limits<Real>::max() / Real{4};
	auto large_outside = require_value(certify(
			Laurent{std::initializer_list<Complex>{Complex{Real{1}, Real{0}}}, -1},
			Complex{large, Real{0}}, large / Real{2}));
	CHECK(large_outside.termination() !=
	      polynomial::SupNormTermination::LaurentPole);

	auto at_zero =
			require_value(certify(pole, Complex{}, Real{}, threshold_config));
	CHECK(at_zero.termination() == polynomial::SupNormTermination::LaurentPole);
}

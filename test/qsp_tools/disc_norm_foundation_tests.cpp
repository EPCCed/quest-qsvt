#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cfenv>
#include <cmath>
#include <complex>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <limits>
#include <numbers>
#include <optional>
#include <ranges>
#include <type_traits>
#include <utility>

#include <boost/multiprecision/cpp_bin_float.hpp>
#include <boost/multiprecision/cpp_complex.hpp>
#include <boost/multiprecision/cpp_dec_float.hpp>

#include "polynomial.hpp"
#include "polynomial/disc_norm.hpp"

namespace polynomial = qsp_tools::polynomial;

namespace {
template <typename Value>
concept DirectlyDiscCertifiable =
		requires(Value value,
             polynomial::SupNormConfig<typename Value::real_type> config) {
			polynomial::certify_sup_norm_on_disc(value, config);
		};

template <typename Report>
concept HasPublicBoundsFactory = requires {
	Report::create(typename Report::real_type{}, typename Report::real_type{});
};

template <typename Real>
concept ExposesDiscNormStorage =
		requires(polynomial::SupNormEnclosure<Real>& report) {
			static_cast<polynomial::detail::SupNormEnclosureStorage<Real>&>(report);
		};

template <typename Value, typename Error>
auto require_value(std::expected<Value, Error> result) -> Value {
	REQUIRE(result.has_value());
	return std::move(*result);
}

template <typename Real, polynomial::Basis B>
auto certify(polynomial::Polynomial<std::complex<Real>, B> const& value,
             std::complex<Real> center,
             Real radius,
             polynomial::SupNormConfig<Real> const& config = {})
		-> std::expected<polynomial::SupNormEnclosure<Real>,
                     polynomial::SupNormFailure> {
	return polynomial::make_certified_disc_norm_input(value, center, radius)
	    .and_then([&](auto input) {
				return polynomial::certify_sup_norm_on_disc(std::move(input), config);
			});
}

template <typename Real>
auto contains(polynomial::SupNormEnclosure<Real> const& report, Real value)
		-> bool {
	return report.lower_bound() <= value && value <= report.upper_bound();
}

using HighPrecision = boost::multiprecision::cpp_bin_float_100;
using HighComplex = boost::multiprecision::cpp_complex_100;

[[nodiscard]] auto high_magnitude(HighComplex const& value) -> HighPrecision {
	return sqrt((value.real() * value.real()) + (value.imag() * value.imag()));
}

template <typename Evaluator>
[[nodiscard]] auto independent_boundary_sample(Evaluator const& evaluate,
                                               std::complex<double> center,
                                               double radius) -> HighPrecision {
	auto best = HighPrecision{};
	auto const interior_radius = radius * (1.0 - 1.0e-12);
	for (auto index = 0; index < 4096; ++index) {
		auto const theta = (2.0 * std::numbers::pi * index) / 4096.0;
		auto const point = HighComplex{
				HighPrecision{center.real()} +
						HighPrecision{interior_radius} * HighPrecision{std::cos(theta)},
				HighPrecision{center.imag()} +
						HighPrecision{interior_radius} * HighPrecision{std::sin(theta)}};
		best = std::max(best, high_magnitude(evaluate(point)));
	}
	return best;
}

[[nodiscard]] auto no_grid_config() -> polynomial::SupNormConfig<double> {
	auto result = polynomial::SupNormConfig<double>::create(
			{.maximum_grid_size = 0,
	     .maximum_workspace_bytes = std::numeric_limits<std::size_t>::max()});
	REQUIRE(result.has_value());
	return *result;
}
}  // namespace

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

TEST_CASE("Every complex polynomial basis prepares rigorous general evidence",
          "[unit][supnorm][disc][certified][foundation][bases]") {
	using Complex = std::complex<double>;
	auto const center = Complex{0.3, -0.2};
	auto const radius = 0.4;
	auto const config = no_grid_config();
	auto check = [&](auto const& value, polynomial::Basis expected_working_basis,
	                 std::size_t expected_adaptive_scans,
	                 std::size_t expected_adaptive_recurrences,
	                 std::size_t expected_adaptive_intervals,
	                 auto const& independent_evaluate) {
		using Value = std::remove_cvref_t<decltype(value)>;
		auto const reference =
				independent_boundary_sample(independent_evaluate, center, radius);
		auto const center_value = independent_evaluate(HighComplex{
				HighPrecision{center.real()}, HighPrecision{center.imag()}});
		auto report = require_value(certify(value, center, radius, config));
		CHECK(report.lower_bound() >= 0.0);
		CHECK(report.lower_bound() <= report.upper_bound());
		CHECK(HighPrecision{report.upper_bound()} >= reference);
		CHECK(HighPrecision{report.lower_bound()} <= high_magnitude(center_value));
		CHECK(report.rigor() == polynomial::SupNormRigor::OutwardRounded);
		CHECK(report.support().source_basis() == Value::basis_v);
		CHECK(report.support().working_basis() == expected_working_basis);
		REQUIRE(report.support().source_nonzero_support());
		CHECK(report.support().source_nonzero_support()->first_exponent() == 0);
		CHECK(report.support().source_nonzero_support()->last_exponent() == 2);
		CHECK(report.support().source_nonzero_support()->nonzero_count() == 3);
		REQUIRE(report.support().converted_nonzero_support());
		CHECK(report.support().converted_nonzero_support()->first_exponent() == 0);
		CHECK(report.support().converted_nonzero_support()->last_exponent() == 2);
		CHECK(report.support().converted_nonzero_support()->nonzero_count() == 3);
		REQUIRE(report.support().retained_nonzero_support());
		CHECK(report.support().retained_nonzero_support()->first_exponent() == 0);
		CHECK(report.support().retained_nonzero_support()->last_exponent() == 2);
		CHECK(report.support().retained_nonzero_support()->nonzero_count() == 3);
		CHECK(report.tail().applied());
		CHECK(report.tail().discarded_coefficient_count() == 0);
		CHECK(report.tail().discarded_l1_upper_bound() == 0.0);
		CHECK(report.tail().disc_weighted_upper_bound() == 0.0);
		CHECK(report.termination() == polynomial::SupNormTermination::GridLimit);
		REQUIRE(report.resource_evidence());
		CHECK(report.resource_evidence()->kind() ==
		      polynomial::SupNormResourceKind::GridSize);
		CHECK(report.resource_evidence()->current() == 0);
		CHECK(report.resource_evidence()->required_next_lower_bound() ==
		      std::bit_ceil(config.minimum_grid_size()));
		CHECK(report.resource_evidence()->required_next_lower_bound() >
		      config.maximum_grid_size());
		CHECK(report.work().adaptive_work_units() ==
		      expected_adaptive_scans + expected_adaptive_recurrences +
		          expected_adaptive_intervals);
		CHECK(report.work().adaptive_coefficient_scans() ==
		      expected_adaptive_scans);
		CHECK(report.work().adaptive_native_recurrence_steps() ==
		      expected_adaptive_recurrences);
		CHECK(report.work().adaptive_point_evaluations() == 0);
		CHECK(report.work().adaptive_interval_operations() ==
		      expected_adaptive_intervals);
		CHECK(report.work().initial_grid_size() == 0);
		CHECK(report.work().final_grid_size() == 0);
		CHECK(report.work().largest_grid_size() == 0);
		CHECK(report.work().fft_twiddles() == 0);
		CHECK(report.work().fft_butterflies() == 0);
		CHECK(report.work().arcs_constructed() == 0);
		CHECK(report.work().arcs_evaluated() == 0);
		CHECK(report.work().arc_refinements() == 0);
		CHECK(report.work().current_live_arcs() == 0);
		CHECK(report.work().peak_live_arcs() == 0);
		REQUIRE(report.witness());
		CHECK(report.witness()->kind() ==
		      polynomial::SupNormWitnessKind::CenterPoint);
		CHECK_FALSE(report.witness()->angle());
		CHECK(report.witness()->point().real().contains(center.real()));
		CHECK(report.witness()->point().imaginary().contains(center.imag()));
		CHECK(report.witness()->display_point() == center);
		CHECK(report.lower_bound() == report.witness()->magnitude_lower_bound());
	};

	auto const a0 = HighComplex{HighPrecision{0.2}, HighPrecision{0.1}};
	auto const a1 = HighComplex{HighPrecision{-0.5}, HighPrecision{0.3}};
	auto const a2 = HighComplex{HighPrecision{0.4}, HighPrecision{-0.2}};
	auto const ordinary = [&](HighComplex z) {
		return a0 + (a1 * z) + (a2 * z * z);
	};
	check(polynomial::Monomial<Complex>{{Complex{0.2, 0.1}, Complex{-0.5, 0.3},
	                                     Complex{0.4, -0.2}}},
	      polynomial::Basis::Monomial, 9, 0, 21, ordinary);
	check(
			polynomial::Laurent<Complex>{
					{Complex{0.2, 0.1}, Complex{-0.5, 0.3}, Complex{0.4, -0.2}}, 0},
			polynomial::Basis::Laurent, 9, 0, 21, ordinary);
	check(polynomial::Chebyshev<Complex>{{Complex{0.2, 0.1}, Complex{-0.5, 0.3},
	                                      Complex{0.4, -0.2}}},
	      polynomial::Basis::Monomial, 15, 1, 33, [&](HighComplex z) {
					return a0 + (a1 * z) +
		             (a2 * ((HighPrecision{2} * z * z) - HighPrecision{1}));
				});
	check(polynomial::Hermite<Complex>{{Complex{0.2, 0.1}, Complex{-0.5, 0.3},
	                                    Complex{0.4, -0.2}}},
	      polynomial::Basis::Monomial, 15, 1, 33, [&](HighComplex z) {
					return a0 + (a1 * HighPrecision{2} * z) +
		             (a2 * ((HighPrecision{4} * z * z) - HighPrecision{2}));
				});
	check(polynomial::Laguerre<Complex>{{Complex{0.2, 0.1}, Complex{-0.5, 0.3},
	                                     Complex{0.4, -0.2}}},
	      polynomial::Basis::Monomial, 15, 1, 35, [&](HighComplex z) {
					return a0 + (a1 * (HighPrecision{1} - z)) +
		             (a2 * (HighPrecision{1} - (HighPrecision{2} * z) +
		                    (z * z / HighPrecision{2})));
				});
	auto jacobi =
			require_value(polynomial::BasisParams<double>::jacobi(0.25, 0.5));
	check(polynomial::Jacobi<Complex>{{Complex{0.2, 0.1}, Complex{-0.5, 0.3},
	                                   Complex{0.4, -0.2}},
	                                  0,
	                                  jacobi},
	      polynomial::Basis::Monomial, 15, 1, 40, [&](HighComplex z) {
					auto const alpha = HighPrecision{0.25};
					auto const beta = HighPrecision{0.5};
					auto const p1 =
							((alpha - beta) / HighPrecision{2}) +
							(((alpha + beta + HighPrecision{2}) / HighPrecision{2}) * z);
					auto const p2 =
							(((beta + HighPrecision{2}) * (beta + HighPrecision{1}) /
		            HighPrecision{2}) *
		               (z - HighPrecision{1}) * (z - HighPrecision{1}) +
		           ((alpha + HighPrecision{2}) * (beta + HighPrecision{2}) *
		            (z - HighPrecision{1}) * (z + HighPrecision{1})) +
		           (((alpha + HighPrecision{2}) * (alpha + HighPrecision{1}) /
		             HighPrecision{2}) *
		            (z + HighPrecision{1}) * (z + HighPrecision{1}))) /
							HighPrecision{4};
					return a0 + (a1 * p1) + (a2 * p2);
				});
}

TEST_CASE("General preparation preserves parameters and degree-two identities",
          "[unit][supnorm][disc][certified][foundation][basis-identities]") {
	using Complex = std::complex<double>;
	auto const config = no_grid_config();
	auto check_known_norm = [&](auto const& value, double exact_norm,
	                            HighComplex center_value) {
		auto report = require_value(certify(value, Complex{}, 1.0, config));
		CHECK(contains(report, exact_norm));
		CHECK(HighPrecision{report.lower_bound()} <= high_magnitude(center_value));
		CHECK(report.termination() == polynomial::SupNormTermination::GridLimit);
		REQUIRE(report.witness());
		CHECK(report.witness()->kind() ==
		      polynomial::SupNormWitnessKind::CenterPoint);
		CHECK(report.witness()->display_point() == Complex{});
		CHECK(report.lower_bound() == report.witness()->magnitude_lower_bound());
		return report;
	};

	auto chebyshev =
			check_known_norm(polynomial::Chebyshev<Complex>{{{}, {}, {1.0, 0.0}}},
	                     3.0, HighComplex{HighPrecision{1}, HighPrecision{}});
	// T2(z)=2z^2-1
	CHECK(chebyshev.support().source_basis() == polynomial::Basis::Chebyshev);

	auto const physicists = polynomial::BasisParams<double>::hermite(
			polynomial::HermiteConvention::Physicists);
	auto h2 = check_known_norm(
			polynomial::Hermite<Complex>{{{}, {}, {1.0, 0.0}}, 0, physicists}, 6.0,
			HighComplex{HighPrecision{2}, HighPrecision{}});
	// H2(z)=4z^2-2
	CHECK(h2.support().source_parameters().hermite_convention() ==
	      polynomial::HermiteConvention::Physicists);

	auto const probabilists = polynomial::BasisParams<double>::hermite(
			polynomial::HermiteConvention::Probabilists);
	auto he2 = check_known_norm(
			polynomial::Hermite<Complex>{{{}, {}, {1.0, 0.0}}, 0, probabilists}, 2.0,
			HighComplex{HighPrecision{-1}, HighPrecision{}});
	// He2(z)=z^2-1
	CHECK(he2.support().source_parameters().hermite_convention() ==
	      polynomial::HermiteConvention::Probabilists);

	auto laguerre_parameters =
			require_value(polynomial::BasisParams<double>::laguerre(1.0));
	auto laguerre = check_known_norm(
			polynomial::Laguerre<Complex>{
					{{}, {}, {1.0, 0.0}}, 0, laguerre_parameters},
			6.5, HighComplex{HighPrecision{3}, HighPrecision{}});
	// L2^1(z)=z^2/2-3z+3
	CHECK(laguerre.support().source_parameters().laguerre_alpha() == 1.0);

	auto jacobi_parameters =
			require_value(polynomial::BasisParams<double>::jacobi(1.0, 0.0));
	polynomial::Jacobi<Complex> const jacobi{
			{{}, {}, {1.0, 0.0}}, 0, jacobi_parameters};
	auto const jacobi_reference = sqrt(HighPrecision{54} / HighPrecision{5});
	auto jacobi_report = require_value(certify(jacobi, Complex{}, 1.0, config));
	CHECK(HighPrecision{jacobi_report.lower_bound()} <= jacobi_reference);
	CHECK(jacobi_reference <= HighPrecision{jacobi_report.upper_bound()});
	CHECK(HighPrecision{jacobi_report.lower_bound()} <=
	      HighPrecision{1} / HighPrecision{2});
	REQUIRE(jacobi_report.witness());
	CHECK(jacobi_report.witness()->kind() ==
	      polynomial::SupNormWitnessKind::CenterPoint);
	CHECK(jacobi_report.witness()->display_point() == Complex{});
	CHECK(jacobi_report.lower_bound() ==
	      jacobi_report.witness()->magnitude_lower_bound());
	CHECK(jacobi_report.support().source_parameters().jacobi_alpha() == 1.0);
	CHECK(jacobi_report.support().source_parameters().jacobi_beta() == 0.0);
}

TEST_CASE("General preparation accounts for degree-three recurrences",
          "[unit][supnorm][disc][certified][foundation][basis-degree-three]") {
	using Complex = std::complex<double>;
	auto const config = no_grid_config();
	auto check = [&](auto const& value, HighComplex at_i, HighComplex at_center) {
		auto report = require_value(certify(value, Complex{}, 1.0, config));
		CHECK(HighPrecision{report.upper_bound()} >= high_magnitude(at_i));
		CHECK(HighPrecision{report.lower_bound()} <= high_magnitude(at_center));
		CHECK(report.support().working_basis() == polynomial::Basis::Monomial);
		CHECK(report.work().native_recurrence_steps() == 8);
		CHECK(report.work().adaptive_native_recurrence_steps() == 2);
		CHECK(report.termination() == polynomial::SupNormTermination::GridLimit);
		REQUIRE(report.witness());
		CHECK(report.witness()->kind() ==
		      polynomial::SupNormWitnessKind::CenterPoint);
		CHECK(report.witness()->display_point() == Complex{});
		CHECK(report.lower_bound() == report.witness()->magnitude_lower_bound());
	};
	auto const i = HighComplex{HighPrecision{}, HighPrecision{1}};
	check(polynomial::Chebyshev<Complex>{{{}, {}, {}, {1.0, 0.0}}},
	      (HighPrecision{4} * i * i * i) - (HighPrecision{3} * i), HighComplex{});
	auto const physicists = polynomial::BasisParams<double>::hermite(
			polynomial::HermiteConvention::Physicists);
	check(polynomial::Hermite<Complex>{{{}, {}, {}, {1.0, 0.0}}, 0, physicists},
	      (HighPrecision{8} * i * i * i) - (HighPrecision{12} * i),
	      HighComplex{});
	auto const probabilists = polynomial::BasisParams<double>::hermite(
			polynomial::HermiteConvention::Probabilists);
	check(polynomial::Hermite<Complex>{{{}, {}, {}, {1.0, 0.0}}, 0, probabilists},
	      (i * i * i) - (HighPrecision{3} * i), HighComplex{});
	auto laguerre_parameters =
			require_value(polynomial::BasisParams<double>::laguerre(1.0));
	auto laguerre_formula = [](HighComplex z) {
		return HighPrecision{4} - (HighPrecision{6} * z) +
		       (HighPrecision{2} * z * z) - (z * z * z / HighPrecision{6});
	};
	check(
			polynomial::Laguerre<Complex>{
					{{}, {}, {}, {1.0, 0.0}}, 0, laguerre_parameters},
			laguerre_formula(i), laguerre_formula(HighComplex{}));
	auto jacobi_parameters =
			require_value(polynomial::BasisParams<double>::jacobi(1.0, 0.0));
	auto jacobi_formula = [](HighComplex z) {
		return ((HighPrecision{35} * z * z * z) + (HighPrecision{15} * z * z) -
		        (HighPrecision{15} * z) - HighPrecision{3}) /
		       HighPrecision{8};
	};
	check(
			polynomial::Jacobi<Complex>{
					{{}, {}, {}, {1.0, 0.0}}, 0, jacobi_parameters},
			jacobi_formula(i), jacobi_formula(HighComplex{}));
}

TEST_CASE("Laurent fallback distinguishes poles zeros and signed support",
          "[unit][supnorm][disc][certified][foundation][laurent]") {
	using Complex = std::complex<double>;

	polynomial::Laurent<Complex> const signed_value{
			{{0.4, -0.1}, {0.3, 0.2}, {-0.25, 0.5}}, -1};
	auto const center = Complex{2.0, 0.25};
	auto const radius = 0.5;
	auto const reference = independent_boundary_sample(
			[](HighComplex z) {
				return HighComplex{HighPrecision{0.4}, HighPrecision{-0.1}} / z +
		           HighComplex{HighPrecision{0.3}, HighPrecision{0.2}} +
		           HighComplex{HighPrecision{-0.25}, HighPrecision{0.5}} * z;
			},
			center, radius);
	auto report =
			require_value(certify(signed_value, center, radius, no_grid_config()));
	CHECK(HighPrecision{report.upper_bound()} >= reference);
	REQUIRE(report.witness());
	CHECK(report.lower_bound() == report.witness()->magnitude_lower_bound());
	CHECK(report.termination() != polynomial::SupNormTermination::LaurentPole);
	CHECK(report.termination() == polynomial::SupNormTermination::GridLimit);

	polynomial::Laurent<Complex> const zero_negative{
			{Complex{}, Complex{2.0, -1.0}}, -1};
	auto constant = require_value(certify(zero_negative, Complex{}, 1.0));
	CHECK(constant.termination() ==
	      polynomial::SupNormTermination::AnalyticCompletion);
	REQUIRE(constant.support().source_nonzero_support());
	CHECK(constant.support().source_nonzero_support()->first_exponent() == 0);

	polynomial::Laurent<Complex> const edge_and_internal_zeros{
			{Complex{}, Complex{0.5, 0.0}, Complex{}, Complex{0.25, 0.0}, Complex{}},
			-2};
	auto trimmed = require_value(certify(
			edge_and_internal_zeros, Complex{2.0, 0.0}, 0.25, no_grid_config()));
	REQUIRE(trimmed.support().source_allocated_range());
	CHECK(trimmed.support().source_allocated_range()->first_exponent() == -2);
	REQUIRE(trimmed.support().source_nonzero_support());
	CHECK(trimmed.support().source_nonzero_support()->first_exponent() == -1);
	CHECK(trimmed.support().source_nonzero_support()->last_exponent() == 1);
	CHECK(trimmed.support().source_nonzero_support()->nonzero_count() == 2);
	CHECK(trimmed.tail().applied());
	CHECK(trimmed.tail().discarded_l1_upper_bound() == 0.0);
}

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

TEST_CASE("General disc norm reports deterministic staged resource precedence",
          "[unit][supnorm][disc][certified][foundation][resources]") {
	using Complex = std::complex<double>;
	struct DyadicCellAccountingLayout {
		std::int64_t center_numerator;
		std::uint32_t denominator_power;
		std::uint64_t lineage;
	};
	struct InitialArcAccountingLayout {
		DyadicCellAccountingLayout cell;
		polynomial::ComplexRectangle<double> physical_point;
		double sample_lower;
		double range_upper;
		bool unresolved;
		std::size_t heap_position;
	};
	auto const disabled_workspace = std::numeric_limits<std::size_t>::max();
	auto const source_count = std::size_t{3};
	auto const rectangle_bytes = sizeof(polynomial::ComplexRectangle<double>);
	auto const preparation_workspace = 4 * source_count * rectangle_bytes;
	auto const retained_span = std::size_t{2};
	auto const stage_a_work = std::size_t{28};
	auto const prepared_work = std::size_t{49};
	auto const initial_grid = std::size_t{16};
	// T0-T1+T2=-z+2z^2, so each initial arc charges two source recurrences,
	// two Taylor recurrences,
	// one point, one interval operation, construction, and evaluation.
	auto const per_arc_work = std::size_t{8};
	auto const initial_work = prepared_work + (initial_grid * per_arc_work);
	auto const initial_workspace =
			std::max(preparation_workspace,
	             (retained_span * rectangle_bytes) +
	                 (initial_grid * sizeof(InitialArcAccountingLayout)) +
	                 (initial_grid * sizeof(std::size_t)));
	polynomial::Chebyshev<Complex> const value{
			{Complex{1.0, 0.0}, Complex{-1.0, 0.0}, Complex{1.0, 0.0}}};
	auto run = [&](polynomial::SupNormOptions<double> options) {
		auto config =
				require_value(polynomial::SupNormConfig<double>::create(options));
		return require_value(certify(value, Complex{}, 1.0, config));
	};
	auto check_exact_requirement = [](auto const& requirement,
	                                  std::size_t expected) {
		REQUIRE(requirement.has_value());
		REQUIRE(requirement->upper_bound().has_value());
		CHECK(requirement->lower_bound() == expected);
		CHECK(*requirement->upper_bound() == expected);
	};
	auto check_preparation_prefix = [&](auto const& resource) {
		check_exact_requirement(resource.workspace_peak_bytes_requirement(),
		                        preparation_workspace);
		CHECK_FALSE(resource.live_arcs_requirement());
		CHECK_FALSE(resource.grid_size_requirement());
		CHECK_FALSE(resource.refinement_count_requirement());
		check_exact_requirement(resource.adaptive_work_requirement(), stage_a_work);
	};
	auto check_initial_prefix = [&](auto const& resource) {
		check_exact_requirement(resource.workspace_peak_bytes_requirement(),
		                        initial_workspace);
		check_exact_requirement(resource.live_arcs_requirement(), initial_grid);
		check_exact_requirement(resource.grid_size_requirement(), initial_grid);
		CHECK_FALSE(resource.refinement_count_requirement());
		check_exact_requirement(resource.adaptive_work_requirement(), initial_work);
	};
	auto check_resource = [](auto const& report,
	                         polynomial::SupNormTermination termination,
	                         polynomial::SupNormResourceKind kind,
	                         std::size_t current, std::size_t required,
	                         std::size_t retained_adaptive_work) {
		CHECK(report.termination() == termination);
		REQUIRE(report.resource_evidence());
		CHECK(report.resource_evidence()->kind() == kind);
		CHECK(report.resource_evidence()->current() == current);
		CHECK(report.resource_evidence()->required_next_lower_bound() == required);
		CHECK(report.resource_evidence()->required_next_upper_bound() == required);
		CHECK(report.work().adaptive_work_units() == retained_adaptive_work);
	};

	auto grid = run(
			{.maximum_grid_size = 0, .maximum_workspace_bytes = disabled_workspace});
	check_resource(grid, polynomial::SupNormTermination::GridLimit,
	               polynomial::SupNormResourceKind::GridSize, 0, initial_grid,
	               prepared_work);
	check_initial_prefix(*grid.resource_evidence());
	CHECK(grid.tail().applied());
	REQUIRE(grid.support().converted_nonzero_support());
	CHECK(grid.support().converted_nonzero_support()->first_exponent() == 1);
	CHECK(grid.support().converted_nonzero_support()->last_exponent() == 2);
	CHECK(grid.support().converted_nonzero_support()->nonzero_count() == 2);
	REQUIRE(grid.support().retained_nonzero_support());
	CHECK(grid.support().retained_nonzero_support()->first_exponent() == 1);
	CHECK(grid.support().retained_nonzero_support()->last_exponent() == 2);
	CHECK(grid.support().retained_nonzero_support()->nonzero_count() == 2);
	CHECK(grid.work().adaptive_coefficient_scans() == 15);
	CHECK(grid.work().adaptive_native_recurrence_steps() == 1);
	CHECK(grid.work().adaptive_point_evaluations() == 0);
	CHECK(grid.work().adaptive_interval_operations() == 33);

	auto workspace = run({.maximum_workspace_bytes = 0});
	check_resource(workspace, polynomial::SupNormTermination::MemoryLimit,
	               polynomial::SupNormResourceKind::WorkspacePeakBytes, 0,
	               preparation_workspace, 0);
	check_preparation_prefix(*workspace.resource_evidence());
	CHECK_FALSE(workspace.tail().applied());

	auto arcs = run(
			{.maximum_arc_count = 0, .maximum_workspace_bytes = disabled_workspace});
	check_resource(arcs, polynomial::SupNormTermination::MemoryLimit,
	               polynomial::SupNormResourceKind::LiveArcs, 0, initial_grid,
	               prepared_work);
	check_initial_prefix(*arcs.resource_evidence());
	CHECK(arcs.tail().applied());

	auto work = run({.maximum_adaptive_work = 0,
	                 .maximum_workspace_bytes = disabled_workspace});
	check_resource(work, polynomial::SupNormTermination::WorkLimit,
	               polynomial::SupNormResourceKind::AdaptiveWork, 0, stage_a_work,
	               0);
	check_preparation_prefix(*work.resource_evidence());
	CHECK_FALSE(work.tail().applied());

	for (auto const* report : {&workspace, &arcs, &grid, &work}) {
		CHECK(report->lower_bound() == grid.lower_bound());
		CHECK(report->upper_bound() == grid.upper_bound());
	}
	auto simultaneous = run({.maximum_grid_size = 0,
	                         .maximum_adaptive_work = 0,
	                         .maximum_workspace_bytes = 0});
	check_resource(simultaneous, polynomial::SupNormTermination::MemoryLimit,
	               polynomial::SupNormResourceKind::WorkspacePeakBytes, 0,
	               preparation_workspace, 0);
	check_preparation_prefix(*simultaneous.resource_evidence());
	CHECK(simultaneous.rigor() == polynomial::SupNormRigor::OutwardRounded);
	CHECK(simultaneous.lower_bound() <= simultaneous.upper_bound());
	auto grid_before_later = run({.maximum_grid_size = 0,
	                              .maximum_adaptive_work = 0,
	                              .maximum_workspace_bytes = disabled_workspace});
	check_resource(grid_before_later, polynomial::SupNormTermination::WorkLimit,
	               polynomial::SupNormResourceKind::AdaptiveWork, 0, stage_a_work,
	               0);
	check_preparation_prefix(*grid_before_later.resource_evidence());
	CHECK(grid_before_later.lower_bound() == work.lower_bound());
	CHECK(grid_before_later.upper_bound() == work.upper_bound());
	CHECK(work.work().total_work_units() > 0);
	auto refinement = run({.maximum_refinements = 0});
	check_resource(refinement, polynomial::SupNormTermination::RefinementLimit,
	               polynomial::SupNormResourceKind::RefinementCount, 0, 1,
	               initial_work);
	auto const& refinement_resource = *refinement.resource_evidence();
	REQUIRE(refinement_resource.workspace_peak_bytes_requirement());
	REQUIRE(
			refinement_resource.workspace_peak_bytes_requirement()->upper_bound());
	CHECK(refinement_resource.workspace_peak_bytes_requirement()->lower_bound() ==
	      *refinement_resource.workspace_peak_bytes_requirement()->upper_bound());
	CHECK(refinement_resource.workspace_peak_bytes_requirement()->lower_bound() >=
	      initial_workspace);
	check_exact_requirement(refinement_resource.live_arcs_requirement(),
	                        initial_grid + 2);
	CHECK_FALSE(refinement_resource.grid_size_requirement());
	check_exact_requirement(refinement_resource.refinement_count_requirement(),
	                        1);
	check_exact_requirement(refinement_resource.adaptive_work_requirement(),
	                        initial_work + (2 * per_arc_work) + 1);
	CHECK(refinement.tail().applied());
	CHECK(refinement.work().adaptive_coefficient_scans() == 15);
	CHECK(refinement.work().adaptive_native_recurrence_steps() == 65);
	CHECK(refinement.work().adaptive_point_evaluations() == initial_grid);
	CHECK(refinement.work().adaptive_interval_operations() == 49);
	CHECK(refinement.work().arcs_constructed() == initial_grid);
	CHECK(refinement.work().arcs_evaluated() == initial_grid);
	CHECK(refinement.work().arc_refinements() == 0);
}

TEST_CASE(
		"Disc-norm preflight uses retained span and the full initial grid bound",
		"[unit][supnorm][disc][certified][foundation][resources][preflight]") {
	using Complex = std::complex<double>;
	struct DyadicCellAccountingLayout {
		std::int64_t center_numerator;
		std::uint32_t denominator_power;
		std::uint64_t lineage;
	};
	struct InitialArcAccountingLayout {
		DyadicCellAccountingLayout cell;
		polynomial::ComplexRectangle<double> physical_point;
		double sample_lower;
		double range_upper;
		bool unresolved;
		std::size_t heap_position;
	};
	auto const disabled_workspace = std::numeric_limits<std::size_t>::max();
	auto const rectangle_bytes = sizeof(polynomial::ComplexRectangle<double>);
	auto const conversion_workspace = [](std::size_t count) {
		return std::max(4 * count * rectangle_bytes,
		                (count * rectangle_bytes) + count);
	};
	auto const prepared_workspace =
			[conversion_workspace](std::size_t count, std::size_t active_span) {
				return std::max(conversion_workspace(count),
		                    ((2 * count + active_span) * rectangle_bytes) + count);
			};
	auto const prepared_coefficient_bytes = [](std::size_t count,
	                                           std::size_t active_span) {
		return std::max(4 * count * rectangle_bytes,
		                (2 * count + active_span) * rectangle_bytes);
	};
	auto const conversion_work = [](std::size_t count,
	                                std::size_t active_basis_count) {
		auto const scans = (3 * count) + active_basis_count;
		auto const recurrence =
				active_basis_count > 2 ? active_basis_count - 2 : std::size_t{};
		auto const intervals =
				(active_basis_count * (active_basis_count + 1)) + count;
		return scans + recurrence + intervals;
	};
	auto check_exact = [](auto const& requirement, std::size_t expected) {
		REQUIRE(requirement.has_value());
		REQUIRE(requirement->upper_bound().has_value());
		CHECK(requirement->lower_bound() == expected);
		CHECK(*requirement->upper_bound() == expected);
	};
	auto check_preparation_prefix = [&](auto const& resource,
	                                    std::size_t workspace, std::size_t work) {
		check_exact(resource.workspace_peak_bytes_requirement(), workspace);
		CHECK_FALSE(resource.live_arcs_requirement().has_value());
		CHECK_FALSE(resource.grid_size_requirement().has_value());
		CHECK_FALSE(resource.refinement_count_requirement().has_value());
		check_exact(resource.adaptive_work_requirement(), work);
	};
	auto check_initial_prefix = [&](auto const& resource, std::size_t workspace,
	                                std::size_t grid, std::size_t work) {
		check_exact(resource.workspace_peak_bytes_requirement(), workspace);
		check_exact(resource.live_arcs_requirement(), grid);
		check_exact(resource.grid_size_requirement(), grid);
		CHECK_FALSE(resource.refinement_count_requirement().has_value());
		check_exact(resource.adaptive_work_requirement(), work);
	};

	SECTION("preparation workspace is exact despite retained edge zeros") {
		constexpr auto source_count = std::size_t{65};
		Eigen::VectorX<Complex> edge_zero_coefficients =
				Eigen::VectorX<Complex>::Zero(source_count);
		edge_zero_coefficients[10] = Complex{1.0, 0.0};
		edge_zero_coefficients[11] = Complex{-1.0, 0.0};
		auto const edge_zero_value =
				polynomial::Chebyshev<Complex>{std::move(edge_zero_coefficients)};
		auto edge_workspace_config =
				require_value(polynomial::SupNormConfig<double>::create(
						{.maximum_workspace_bytes = (2 * rectangle_bytes) - 1}));
		auto edge_workspace = require_value(
				certify(edge_zero_value, Complex{}, 1.0, edge_workspace_config));
		CHECK(edge_workspace.termination() ==
		      polynomial::SupNormTermination::MemoryLimit);
		REQUIRE(edge_workspace.resource_evidence());
		CHECK(edge_workspace.resource_evidence()->kind() ==
		      polynomial::SupNormResourceKind::WorkspacePeakBytes);
		auto const expected_workspace = conversion_workspace(source_count);
		auto const expected_work = conversion_work(source_count, 12);
		CHECK(edge_workspace.resource_evidence()->current() == 0);
		CHECK(edge_workspace.resource_evidence()->required_next_lower_bound() ==
		      expected_workspace);
		CHECK(edge_workspace.resource_evidence()->required_next_upper_bound() ==
		      expected_workspace);
		check_preparation_prefix(*edge_workspace.resource_evidence(),
		                         expected_workspace, expected_work);
		CHECK(edge_workspace.work().adaptive_work_units() == 0);
		CHECK(edge_workspace.memory().prepared_coefficient_bytes() == 0);
	}

	SECTION("a finite cap rejects the exact preparation prefix") {
		constexpr auto source_count = std::size_t{2};
		auto exact_prefix_config =
				require_value(polynomial::SupNormConfig<double>::create(
						{.maximum_grid_size = 0,
		         .maximum_workspace_bytes = 2 * rectangle_bytes}));
		auto exact_prefix = require_value(certify(
				polynomial::Chebyshev<Complex>{{Complex{1.0, 0.0}, Complex{-1.0, 0.0}}},
				Complex{}, 1.0, exact_prefix_config));
		CHECK(exact_prefix.termination() ==
		      polynomial::SupNormTermination::MemoryLimit);
		REQUIRE(exact_prefix.resource_evidence());
		auto const& resource = *exact_prefix.resource_evidence();
		auto const expected_workspace = conversion_workspace(source_count);
		auto const expected_work = conversion_work(source_count, source_count);
		CHECK(resource.kind() ==
		      polynomial::SupNormResourceKind::WorkspacePeakBytes);
		CHECK(resource.current() == 0);
		CHECK(resource.required_next_lower_bound() == expected_workspace);
		CHECK(resource.required_next_upper_bound() == expected_workspace);
		check_preparation_prefix(resource, expected_workspace, expected_work);
	}

	SECTION("topology scales with the retained exponent span") {
		constexpr auto source_count = std::size_t{10};
		constexpr auto minimum_grid = std::size_t{16};
		Eigen::VectorX<Complex> high_span_coefficients(source_count);
		for (auto index = Eigen::Index{}; index < high_span_coefficients.size();
		     ++index) {
			high_span_coefficients[index] = Complex{index % 2 == 0 ? 1.0 : -1.0, 0.0};
		}
		auto const high_span =
				polynomial::Chebyshev<Complex>{std::move(high_span_coefficients)};
		auto run_high_span = [&](polynomial::SupNormOptions<double> options) {
			options.maximum_workspace_bytes = disabled_workspace;
			return require_value(certify(
					high_span, Complex{}, 1.0,
					require_value(polynomial::SupNormConfig<double>::create(options))));
		};

		auto grid = run_high_span({.maximum_grid_size = 32});
		CHECK(grid.termination() == polynomial::SupNormTermination::GridLimit);
		REQUIRE(grid.resource_evidence());
		auto const& grid_resource = *grid.resource_evidence();
		CHECK(grid_resource.kind() == polynomial::SupNormResourceKind::GridSize);
		REQUIRE(grid.support().source_nonzero_support());
		REQUIRE(grid.support().retained_nonzero_support());
		auto const& source_support = *grid.support().source_nonzero_support();
		auto const& retained_support = *grid.support().retained_nonzero_support();
		CHECK(source_support.first_exponent() == 0);
		CHECK(source_support.last_exponent() == 9);
		CHECK(retained_support.first_exponent() == 0);
		CHECK(retained_support.last_exponent() == 9);
		auto const retained_span =
				static_cast<std::size_t>(retained_support.last_exponent() -
		                             retained_support.first_exponent() + 1);
		auto const required_grid =
				std::bit_ceil(std::max(minimum_grid, 4 * retained_span));
		CHECK(required_grid == 64);

		auto const binary_power_work = [](std::uint64_t exponent) {
			return exponent == 0
			           ? std::size_t{}
			           : static_cast<std::size_t>(std::popcount(exponent) +
			                                      std::bit_width(exponent) - 1);
		};
		auto const taylor_coefficient_work = [binary_power_work](int exponent) {
			if (exponent == 0) {
				return std::size_t{};
			}
			if (exponent == 1) {
				return std::size_t{2};
			}
			return std::size_t{6} +
			       binary_power_work(static_cast<std::uint64_t>(exponent - 2));
		};
		auto taylor_b2_coefficient_work = std::size_t{};
		for (auto index = std::size_t{}; index < retained_span; ++index) {
			auto const exponent =
					retained_support.first_exponent() + static_cast<int>(index);
			taylor_b2_coefficient_work += taylor_coefficient_work(exponent);
		}
		CHECK(taylor_b2_coefficient_work == 72);

		auto const stage_a_work = conversion_work(source_count, source_count);
		// Stage B scans once, performs three trim operations per source
		// coefficient, seals B2, and shares the center-magnitude/rho geometry.
		auto const stage_b_interval_work =
				(3 * source_count) + taylor_b2_coefficient_work + 2;
		auto const stage_b_work = source_count + stage_b_interval_work;
		CHECK(stage_b_work == 114);
		auto const prepared_work = stage_a_work + stage_b_work;
		auto const source_recurrence =
				static_cast<std::size_t>(source_support.last_exponent());
		auto const working_recurrence = 2 * (retained_span - 1);
		// Point evaluation, Taylor upper, arc construction, and arc evaluation.
		auto const per_arc_work =
				source_recurrence + working_recurrence + std::size_t{4};
		CHECK(per_arc_work == 31);
		auto const initial_work = prepared_work + (required_grid * per_arc_work);
		auto const expected_prepared_workspace =
				prepared_workspace(source_count, retained_span);
		auto const expected_prepared_bytes =
				prepared_coefficient_bytes(source_count, retained_span);
		auto const expected_heap_bytes = required_grid * sizeof(std::size_t);
		auto const expected_arc_bytes =
				required_grid * sizeof(InitialArcAccountingLayout);
		auto const expected_initial_workspace =
				std::max(expected_prepared_workspace,
		             (retained_span * rectangle_bytes) + expected_arc_bytes +
		                 expected_heap_bytes);
		CHECK(grid.memory().prepared_coefficient_bytes() ==
		      expected_prepared_bytes);
		CHECK(grid.memory().arc_pool_bytes() == 0);
		CHECK(grid.memory().heap_id_bytes() == 0);
		CHECK(grid.memory().transition_index_bytes() == source_count);
		CHECK(grid.memory().logical_workspace_peak_bytes() ==
		      expected_prepared_workspace);
		CHECK(grid.work().adaptive_work_units() == prepared_work);
		CHECK(grid.work().initial_grid_size() == 0);
		CHECK(grid.work().final_grid_size() == 0);
		CHECK(grid.work().largest_grid_size() == 0);
		check_initial_prefix(grid_resource, expected_initial_workspace,
		                     required_grid, initial_work);
		CHECK(grid_resource.required_next_lower_bound() == required_grid);
		CHECK(grid_resource.required_next_upper_bound() == required_grid);

		auto arcs = run_high_span({.maximum_grid_size = required_grid,
		                           .maximum_arc_count = required_grid / 2});
		CHECK(arcs.termination() == polynomial::SupNormTermination::MemoryLimit);
		REQUIRE(arcs.resource_evidence());
		auto const& arcs_resource = *arcs.resource_evidence();
		CHECK(arcs_resource.kind() == polynomial::SupNormResourceKind::LiveArcs);
		check_initial_prefix(arcs_resource, expected_initial_workspace,
		                     required_grid, initial_work);
		CHECK(arcs_resource.required_next_lower_bound() == required_grid);
		CHECK(arcs_resource.required_next_upper_bound() == required_grid);

		auto work = run_high_span({.maximum_grid_size = required_grid,
		                           .maximum_arc_count = required_grid,
		                           .maximum_adaptive_work = prepared_work});
		CHECK(work.termination() == polynomial::SupNormTermination::WorkLimit);
		REQUIRE(work.resource_evidence());
		auto const& work_resource = *work.resource_evidence();
		CHECK(work_resource.kind() ==
		      polynomial::SupNormResourceKind::AdaptiveWork);
		CHECK(work_resource.current() == prepared_work);
		check_initial_prefix(work_resource, expected_initial_workspace,
		                     required_grid, initial_work);
		CHECK(work_resource.required_next_lower_bound() == initial_work);
		CHECK(work_resource.required_next_upper_bound() == initial_work);
	}
}

TEST_CASE("Forced no-grid fallback streams coefficients with bounded workspace",
          "[unit][supnorm][disc][certified][foundation][resources][large]") {
	using Complex = std::complex<double>;
	auto check = [](Eigen::Index count) {
		Eigen::VectorX<Complex> coefficients(count);
		for (auto index = Eigen::Index{}; index < count; ++index) {
			coefficients[index] = Complex{
					(index % 2 == 0 ? 1.0 : -1.0) / static_cast<double>(count), 0.0};
		}
		auto report = require_value(
				certify(polynomial::Monomial<Complex>{std::move(coefficients)},
		            Complex{}, 1.0, no_grid_config()));
		CHECK(report.termination() == polynomial::SupNormTermination::GridLimit);
		CHECK(report.memory().prepared_coefficient_bytes() == 0);
		CHECK(report.memory().logical_workspace_peak_bytes() == 0);
		CHECK(report.memory().source_coefficient_payload_bytes() ==
		      static_cast<std::size_t>(count) * sizeof(Complex));
		return report.memory().source_coefficient_payload_bytes();
	};
	auto const small = check(1001);
	auto const large = check(2001);
	CHECK(large > small);
	CHECK(large - small == 1000 * sizeof(Complex));
}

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

TEST_CASE("Disc-norm reports preserve immutable evidence across moves",
          "[unit][supnorm][disc][certified][foundation][moves]") {
	using Complex = std::complex<double>;
	auto const parameters = polynomial::BasisParams<double>::hermite(
			polynomial::HermiteConvention::Probabilists);
	polynomial::Hermite<Complex> const value{
			{Complex{0.25, -0.1}, Complex{0.5, 0.3}, Complex{-0.2, 0.4}},
			0,
			parameters};
	auto report =
			require_value(certify(value, Complex{0.2, 0.1}, 0.7, no_grid_config()));
	auto const expected_lower = report.lower_bound();
	auto const expected_upper = report.upper_bound();
	auto moved = std::move(report);

	CHECK(report.lower_bound() == expected_lower);
	CHECK(report.upper_bound() == expected_upper);
	CHECK(moved.lower_bound() == expected_lower);
	CHECK(moved.upper_bound() == expected_upper);
	CHECK(report.center() == moved.center());
	CHECK(report.radius() == moved.radius());
	CHECK(report.support().source_basis() == moved.support().source_basis());
	CHECK(report.support().source_parameters().hermite_convention() ==
	      polynomial::HermiteConvention::Probabilists);
	CHECK(moved.support().source_parameters().hermite_convention() ==
	      polynomial::HermiteConvention::Probabilists);
	CHECK(report.config().minimum_grid_size() ==
	      moved.config().minimum_grid_size());
	auto assigned = require_value(
			certify(polynomial::Hermite<Complex>{{Complex{1.0, 0.0}}, 0, parameters},
	            Complex{}, 0.0));
	assigned = std::move(moved);
	CHECK(assigned.lower_bound() == expected_lower);
	CHECK(moved.lower_bound() == expected_lower);
	assigned = std::move(assigned);
	CHECK(assigned.upper_bound() == expected_upper);
}

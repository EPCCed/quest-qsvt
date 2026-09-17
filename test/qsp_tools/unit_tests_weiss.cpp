//
// Created by erich on 30/08/2025.
//

#include "config/eigen.hpp"
#include "test_helpers.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>

#include <hpx/modules/executors.hpp>
#include <hpx/modules/futures.hpp>

#include <cmath>
#include <complex>
#include <cstddef>
#include <Eigen/Dense>
#include <expected>
#include <limits>
#include <new>
#include <numbers>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include "polynomial.hpp"
#include "weiss.hpp"

using namespace qsp_tools;
using namespace Catch;

namespace {

using SequencedExecutor = hpx::execution::sequenced_executor;
using AsyncScalar = std::complex<double>;
using AsyncPolynomial = polynomial::Laurent<AsyncScalar>;

static_assert(std::same_as<
							decltype(weiss::interpolate_laurent(SequencedExecutor{},
							                                    Eigen::VectorX<AsyncScalar>{},
							                                    1.0,
							                                    0.0)),
							hpx::future<std::expected<AsyncPolynomial, weiss::Error>>>);

static_assert(
		std::same_as<decltype(weiss::complete(SequencedExecutor{},
		                                      AsyncPolynomial{{AsyncScalar{}}, 0},
		                                      1e-10,
		                                      weiss::Options{})),
		             hpx::future<weiss::CompletionResult<AsyncScalar>>>);

}  // namespace

TEST_CASE("Laurent interpolation reconstructs the sampled polynomial",
          "[unit][weiss][laurent]") {
	using La = polynomial::Laurent<std::complex<double>>;

	Eigen::Index N = 8;
	La orig(
			{{1.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}, {1.0, 0.0}},
			-2);

	// Evaluate at the N-th roots of unity (points on the unit circle)
	auto points = orig.evaluate_at_roots_of_unity(static_cast<std::uint32_t>(N));
	Eigen::VectorXcd const point_vec = Eigen::Map<Eigen::VectorXcd>(
			points.data(), static_cast<Eigen::Index>(points.size()));

	// Compute the Laurent polynomial using laurent_from_circle
	auto interpolation = weiss::interpolate_laurent(point_vec);
	REQUIRE(interpolation.has_value());
	auto poly = std::move(interpolation).value();
	poly.trim();

	std::vector<double> const orig_coeffs =
			std::as_const(orig).coeffs_dense() |
			ranges::views::transform([](auto val) { return std::abs(val); }) |
			ranges::to_vector;
	std::vector<double> const poly_coeffs =
			std::as_const(poly).coeffs_dense() |
			ranges::views::transform([](auto val) { return std::abs(val); }) |
			ranges::to_vector;

	REQUIRE_THAT(test::support::range_abs_diffs(orig_coeffs, poly_coeffs),
	             Matchers::AllMatch(Matchers::WithinAbs(0.0, 1e-6)));
}
TEMPLATE_TEST_CASE("Laurent interpolation maps every centered Fourier mode",
                   "[unit][weiss][laurent][interpolation]",
                   float,
                   double,
                   long double) {
	using Real = TestType;
	using Scalar = std::complex<Real>;
	using Poly = polynomial::Laurent<Scalar>;
	using Vec = Eigen::VectorX<Scalar>;
	using InterpolationResult =
			decltype(weiss::interpolate_laurent(std::declval<Vec const&>()));

	STATIC_REQUIRE(
			std::same_as<InterpolationResult, std::expected<Poly, weiss::Error>>);

	auto const tolerance = Real{256} * std::numeric_limits<Real>::epsilon();

	SECTION("one sample recovers one constant coefficient") {
		Scalar const expected{Real{0.25}, Real{-0.125}};
		Vec points(1);
		points[0] = expected;

		auto interpolation = weiss::interpolate_laurent(points);

		REQUIRE(interpolation.has_value());
		CHECK(interpolation->offset() == 0);
		REQUIRE(interpolation->size() == 1);
		CHECK(std::abs(interpolation->at(0) - expected) <= tolerance);
	}

	SECTION(
			"three shifted-radius samples recover exponents minus one through one") {
		Poly const expected{
				{Scalar{Real{0.125}, Real{-0.05}}, Scalar{Real{-0.2}, Real{0.1}},
				 Scalar{Real{0.3}, Real{0.04}}},
				-1};
		Real const rho{0.75};
		Real const theta0 = Real{37} / Real{100};
		Vec points(3);
		for (Eigen::Index sample = 0; sample < points.size(); ++sample) {
			Real const theta = theta0 + (Real{2} * std::numbers::pi_v<Real> *
			                             Real(sample) / Real(points.size()));
			points[sample] = expected.evaluate(
					Scalar{rho * std::cos(theta), rho * std::sin(theta)});
		}

		auto interpolation = weiss::interpolate_laurent(points, rho, theta0);

		REQUIRE(interpolation.has_value());
		CHECK(interpolation->offset() == -1);
		REQUIRE(interpolation->size() == 3);
		for (int exponent = -1; exponent <= 1; ++exponent) {
			INFO("exponent=" << exponent);
			CHECK(std::abs(interpolation->at(exponent) - expected.at(exponent)) <=
			      tolerance);
		}
	}
}

TEST_CASE("Laurent interpolation rejects invalid sampling data",
          "[unit][weiss][laurent][interpolation][invalid]") {
	using Scalar = std::complex<double>;
	using Vec = Eigen::VectorX<Scalar>;

	Vec const empty;
	auto empty_result = weiss::interpolate_laurent(empty);
	REQUIRE_FALSE(empty_result.has_value());
	CHECK(empty_result.error() == weiss::Error::InvalidInterpolationInput);

	Vec finite(1);
	finite[0] = Scalar{0.25, -0.125};
	for (double const radius : {
					 0.0,
					 -1.0,
					 std::numeric_limits<double>::infinity(),
					 std::numeric_limits<double>::quiet_NaN(),
			 }) {
		auto result = weiss::interpolate_laurent(finite, radius);
		INFO("radius=" << radius);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error() == weiss::Error::InvalidInterpolationInput);
	}

	auto bad_angle = weiss::interpolate_laurent(
			finite, 1.0, std::numeric_limits<double>::quiet_NaN());
	REQUIRE_FALSE(bad_angle.has_value());
	CHECK(bad_angle.error() == weiss::Error::InvalidInterpolationInput);

	Vec non_finite(1);
	non_finite[0] = Scalar{std::numeric_limits<double>::infinity(), 0.0};
	auto bad_point = weiss::interpolate_laurent(non_finite);
	REQUIRE_FALSE(bad_point.has_value());
	CHECK(bad_point.error() == weiss::Error::NonFiniteInput);
}

TEST_CASE("Weiss resource boundaries preserve allocation categories",
          "[unit][weiss][resource][allocation]") {
	using Result = std::expected<int, weiss::Error>;

	auto const bad_alloc_result = weiss::details::translate_resource_exceptions(
			[]() -> Result { throw std::bad_alloc{}; });
	REQUIRE_FALSE(bad_alloc_result);
	CHECK(bad_alloc_result.error() == weiss::Error::AllocationFailure);

	auto const length_error_result =
			weiss::details::translate_resource_exceptions(
					[]() -> Result { throw std::length_error{"injected length error"}; });
	REQUIRE_FALSE(length_error_result);
	CHECK(length_error_result.error() == weiss::Error::ResourceOverflow);
}

TEST_CASE("Weiss preserves polynomial evaluation resource categories",
          "[unit][weiss][resource][polynomial]") {
	CHECK(weiss::details::map_polynomial_failure(
						polynomial::PolynomialError::AllocationFailure) ==
	      weiss::Error::AllocationFailure);
	CHECK(weiss::details::map_polynomial_failure(
						polynomial::PolynomialError::ResourceOverflow) ==
	      weiss::Error::ResourceOverflow);
	CHECK(weiss::details::map_polynomial_failure(
						polynomial::PolynomialError::ExponentRangeOverflow) ==
	      weiss::Error::ResourceOverflow);
}

TEMPLATE_TEST_CASE("Weiss exact constant completion retains certified evidence",
                   "[unit][weiss][completion][constant]",
                   float,
                   double,
                   long double) {
	using Real = TestType;
	using Scalar = std::complex<Real>;
	using Poly = polynomial::Laurent<Scalar>;
	using Report = weiss::CompletionReport<Scalar>;
	using Result = weiss::CompletionResult<Scalar>;

	STATIC_REQUIRE(std::same_as<typename Result::value_type, Report>);
	STATIC_REQUIRE(std::same_as<decltype(std::declval<Report const&>().factor()),
	                            Poly const&>);
	STATIC_REQUIRE_FALSE(std::is_default_constructible_v<Report>);
	STATIC_REQUIRE_FALSE(std::is_copy_assignable_v<Report>);
	STATIC_REQUIRE_FALSE(std::is_move_assignable_v<Report>);

	auto const tolerance = Real{4096} * std::numeric_limits<Real>::epsilon();

	SECTION("zero") {
		Poly const b({Scalar{}}, 0);
		auto result = weiss::complete(b, tolerance);

		REQUIRE(result.has_value());
		auto const& report = *result;
		CHECK(report.termination() == weiss::Termination::ExactConstant);
		CHECK(report.factor().offset() == 0);
		REQUIRE(report.factor().size() == 1);
		CHECK(report.factor().at(0) == Scalar{Real{1}, Real{}});
		CHECK(report.admission().norm_enclosure().lower_bound() == Real{});
		CHECK(report.admission().norm_enclosure().upper_bound() == Real{});
		CHECK(report.admission().gap_lower_bound() > tolerance);
		CHECK(report.residual().upper_bound() <= tolerance);
		CHECK(report.resources().iterations() == 0);
		CHECK(report.resources().final_grid_size() == 0);
		CHECK(report.resources().peak_grid_size() == 0);
		CHECK(report.resources().final_workspace_bytes() == 0);
		CHECK(report.resources().peak_workspace_bytes() == 0);
		CHECK(report.resources().work() == std::size_t{16});
	}

	SECTION("nonzero complex constant") {
		// Exact dyadic inputs keep the exact-square oracle identical for every
		// supported binary endpoint representation.
		auto const real_component = Real{0x1.8p-2};
		auto const imaginary_component = Real{0x1p-1};
		auto const expected_norm = Real{0x1.4p-1};
		auto const expected_factor =
				std::sqrt(Real{1} - expected_norm * expected_norm);
		Poly const b({Scalar{real_component, imaginary_component}}, 0);
		auto result = weiss::complete(b, tolerance);

		REQUIRE(result.has_value());
		auto const& report = *result;
		CHECK(report.termination() == weiss::Termination::ExactConstant);
		CHECK(std::abs(report.factor().at(0) - Scalar{expected_factor, Real{}}) <=
		      tolerance);
		CHECK(report.admission().norm_enclosure().lower_bound() == expected_norm);
		CHECK(report.admission().norm_enclosure().upper_bound() == expected_norm);
		CHECK(report.admission().gap_lower_bound() > tolerance);
		CHECK(report.residual().upper_bound() <= tolerance);
		CHECK(report.resources().iterations() == 0);
		CHECK(report.resources().work() == std::size_t{16});
	}
}

TEST_CASE("Weiss completion validates its full public contract",
          "[unit][weiss][completion][invalid]") {
	using Scalar = std::complex<double>;
	using Poly = polynomial::Laurent<Scalar>;

	auto const options = weiss::Options{7, true};
	CHECK(options.max_iterations == 7);
	CHECK(options.verbose);
	CHECK(options.max_grid_size == weiss::Options{}.max_grid_size);
	CHECK(options.max_workspace_bytes == weiss::Options{}.max_workspace_bytes);
	CHECK(options.max_work == weiss::Options{}.max_work);

	Poly const valid({Scalar{0.25, 0.0}}, 0);
	for (double const tolerance : {
					 0.0,
					 -1.0,
					 1.0,
					 std::numeric_limits<double>::infinity(),
					 std::numeric_limits<double>::quiet_NaN(),
			 }) {
		auto result = weiss::complete(valid, tolerance);
		INFO("tolerance=" << tolerance);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error() == weiss::Error::InvalidConfiguration);
	}

	auto check_invalid_config = [&valid](weiss::Options config) {
		auto result = weiss::complete(valid, 1e-8, config);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error() == weiss::Error::InvalidConfiguration);
	};
	{
		auto config = weiss::Options{};
		config.max_iterations = 0;
		check_invalid_config(config);
	}
	{
		auto config = weiss::Options{};
		config.max_grid_size = 0;
		check_invalid_config(config);
	}
	{
		auto config = weiss::Options{};
		config.max_workspace_bytes = 0;
		check_invalid_config(config);
	}
	{
		auto config = weiss::Options{};
		config.max_work = 0;
		check_invalid_config(config);
	}

	auto empty = weiss::complete(Poly{}, 1e-8);
	REQUIRE_FALSE(empty.has_value());
	CHECK(empty.error() == weiss::Error::InvalidPolynomial);

	Poly const non_finite({Scalar{std::numeric_limits<double>::quiet_NaN(), 0.0}},
	                      0);
	auto bad_coefficient = weiss::complete(non_finite, 1e-8);
	REQUIRE_FALSE(bad_coefficient.has_value());
	CHECK(bad_coefficient.error() == weiss::Error::NonFiniteInput);

	Poly const non_analytic{{Scalar{0.1, 0.0}, Scalar{0.2, 0.0}}, -1};
	auto negative_support = weiss::complete(non_analytic, 1e-8);
	REQUIRE_FALSE(negative_support.has_value());
	CHECK(negative_support.error() == weiss::Error::NonAnalyticPolynomial);

	auto overflowing_support = Poly::create({Scalar{0.1, 0.0}, Scalar{0.2, 0.0}},
	                                        std::numeric_limits<int>::max());
	REQUIRE_FALSE(overflowing_support.has_value());
	CHECK(overflowing_support.error() ==
	      polynomial::PolynomialError::ExponentRangeOverflow);
}

TEST_CASE("Weiss preserves certified norm resource failures",
          "[unit][weiss][completion][errors]") {
	using polynomial::SupNormFailure;
	using weiss::Error;

	CHECK(weiss::details::map_sup_norm_failure(
						SupNormFailure::ResourceOverflow) == Error::ResourceOverflow);
	CHECK(weiss::details::map_sup_norm_failure(
						SupNormFailure::AccountingOverflow) == Error::ResourceOverflow);
	CHECK(weiss::details::map_sup_norm_failure(
						SupNormFailure::AllocationFailure) == Error::AllocationFailure);
	CHECK(weiss::details::map_sup_norm_failure(
						SupNormFailure::DirectedRoundingFailure) ==
	      Error::DirectedRoundingFailure);
	CHECK(weiss::details::map_sup_norm_failure(
						SupNormFailure::OutwardArithmeticFailure) ==
	      Error::OutwardArithmeticFailure);
	CHECK(weiss::details::map_sup_norm_failure(SupNormFailure::InvalidInput) ==
	      Error::SupNormFailure);
}

TEST_CASE("Weiss completion separates noncontractive from unresolved margin",
          "[unit][weiss][completion][contractivity]") {
	using Scalar = std::complex<double>;
	using Poly = polynomial::Laurent<Scalar>;

	auto noncontractive = weiss::complete(Poly({Scalar{1.0, 0.0}}, 0), 1e-6);
	REQUIRE_FALSE(noncontractive.has_value());
	CHECK(noncontractive.error() == weiss::Error::InvalidPolynomial);

	auto insufficient = weiss::complete(Poly({Scalar{0.9995, 0.0}}, 0), 1e-3);
	REQUIRE_FALSE(insufficient.has_value());
	CHECK(insufficient.error() == weiss::Error::InsufficientContractivityMargin);
}

TEST_CASE("Weiss completion certifies residual and bounded work",
          "[unit][weiss][completion][certificate]") {
	using Scalar = std::complex<double>;
	using Poly = polynomial::Laurent<Scalar>;

	Poly const b{{Scalar{}, Scalar{0.25, 0.0}}, 0};
	auto result = weiss::complete(b, 1e-10);

	REQUIRE(result.has_value());
	auto const& report = *result;
	CHECK(report.termination() == weiss::Termination::CertifiedResidual);
	CHECK(report.admission().norm_enclosure().lower_bound() <= 0.25);
	CHECK(report.admission().norm_enclosure().upper_bound() >= 0.25);
	CHECK(report.admission().gap_lower_bound() > 1e-10);
	CHECK(report.residual().upper_bound() <= 1e-10);
	CHECK(report.resources().iterations() >= 1);
	CHECK(report.resources().final_grid_size() >= 2);
	CHECK(report.resources().peak_grid_size() >=
	      report.resources().final_grid_size());
	CHECK(report.resources().final_workspace_bytes() > 0);
	CHECK(report.resources().peak_workspace_bytes() >=
	      report.resources().final_workspace_bytes());
	CHECK(report.resources().work() > 0);

	for (int sample = 0; sample < 64; ++sample) {
		auto const theta = 2.0 * std::numbers::pi * double(sample) / 64.0;
		Scalar const z{std::cos(theta), std::sin(theta)};
		auto const residual = std::abs(std::norm(report.factor().evaluate(z)) +
		                               std::norm(b.evaluate(z)) - 1.0);
		CHECK(residual <= report.residual().upper_bound() +
		                      64.0 * std::numeric_limits<double>::epsilon());
	}
}

TEST_CASE(
		"Weiss completion applies resource caps independently to norm admission "
		"and factorization",
		"[unit][weiss][completion][resources][norm-config]") {
	using Scalar = std::complex<double>;
	using Poly = polynomial::Laurent<Scalar>;
	auto constexpr tolerance = 1e-10;
	Poly const b{{Scalar{}, Scalar{0.25, 0.0}}, 0};

	auto baseline = weiss::complete(b, tolerance);
	REQUIRE(baseline.has_value());
	REQUIRE(baseline->resources().peak_grid_size() > 0);
	REQUIRE(baseline->resources().peak_workspace_bytes() > 0);
	REQUIRE(baseline->resources().work() > 0);

	auto config = weiss::Options{};
	config.max_iterations = baseline->resources().iterations();
	config.max_grid_size = baseline->resources().peak_grid_size();
	config.max_workspace_bytes = baseline->resources().peak_workspace_bytes();
	config.max_work = baseline->resources().work();
	auto limited = weiss::complete(b, tolerance, config);

	REQUIRE(limited.has_value());
	auto const& enclosure = limited->admission().norm_enclosure();
	auto const& norm_config = enclosure.config();
	CHECK(norm_config.maximum_grid_size() == config.max_grid_size);
	CHECK(norm_config.maximum_workspace_bytes() == config.max_workspace_bytes);
	CHECK(norm_config.maximum_adaptive_work() == config.max_work);
	CHECK(norm_config.tail_policy() ==
	      polynomial::CoefficientTailPolicy::ExactZero);
	CHECK(norm_config.coefficient_threshold() == 0.0);
	CHECK(norm_config.maximum_refinements() ==
	      polynomial::SupNormConfig<double>{}.maximum_refinements());
	CHECK_FALSE(enclosure.resource_evidence().has_value());
	CHECK(enclosure.upper_bound() < 1.0 - tolerance);
	CHECK(limited->resources().iterations() <= config.max_iterations);
	CHECK(limited->resources().peak_grid_size() <= config.max_grid_size);
	CHECK(limited->resources().peak_workspace_bytes() <=
	      config.max_workspace_bytes);
	CHECK(limited->resources().work() <= config.max_work);
	REQUIRE(enclosure.work().total_work_units() > 0);
	CHECK(enclosure.work().total_work_units() + limited->resources().work() >
	      config.max_work);
}

TEST_CASE("Weiss maps undecided certified norm resource evidence",
          "[unit][weiss][completion][resources][norm-admission]") {
	using Scalar = std::complex<double>;
	using Poly = polynomial::Laurent<Scalar>;
	// On |z|=1, |0.4(1 + z - z^2)| <= 0.4 sqrt(5) < 1, while
	// the coefficient-l1 majorant is 1.2. The strict margin therefore needs
	// more than the native pre-resource enclosure.
	Poly const unresolved{{Scalar{0.4, 0.0}, Scalar{0.4, 0.0}, Scalar{-0.4, 0.0}},
	                      0};

	auto check = [&unresolved](weiss::Options config, weiss::Error expected) {
		auto result = weiss::complete(unresolved, 1e-10, config);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error() == expected);
	};

	SECTION("grid") {
		auto config = weiss::Options{};
		config.max_grid_size = 1;
		check(config, weiss::Error::GridLimit);
	}
	SECTION("workspace") {
		auto config = weiss::Options{};
		config.max_workspace_bytes = 1;
		check(config, weiss::Error::WorkspaceLimit);
	}
	SECTION("work") {
		auto config = weiss::Options{};
		config.max_work = 1;
		check(config, weiss::Error::WorkLimit);
	}
}

TEST_CASE("Weiss retains resource evidence when its conservative norm admits",
          "[unit][weiss][completion][resources][norm-admission][safe]") {
	using Scalar = std::complex<double>;
	using Poly = polynomial::Laurent<Scalar>;
	constexpr auto tolerance = 1e-6;
	Poly const safe{{Scalar{1e-3, 0.0}, Scalar{1e-3, 0.0}, Scalar{-1e-3, 0.0}},
	                0};
	auto config = weiss::Options{};
	config.max_grid_size = 8;

	auto result = weiss::complete(safe, tolerance, config);

	REQUIRE(result.has_value());
	auto const& enclosure = result->admission().norm_enclosure();
	REQUIRE(enclosure.resource_evidence());
	CHECK(enclosure.resource_evidence()->kind() ==
	      polynomial::SupNormResourceKind::GridSize);
	CHECK(enclosure.upper_bound() < 1.0 - tolerance);
	CHECK(result->resources().peak_grid_size() <= config.max_grid_size);
}

TEST_CASE("Weiss completion reports the first exhausted resource",
          "[unit][weiss][completion][resources]") {
	using Scalar = std::complex<double>;
	using Poly = polynomial::Laurent<Scalar>;
	Poly const b{{Scalar{}, Scalar{0.25, 0.0}}, 0};

	SECTION("grid") {
		auto config = weiss::Options{};
		config.max_grid_size = 1;
		auto result = weiss::complete(b, 1e-10, config);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error() == weiss::Error::GridLimit);
	}

	SECTION("workspace") {
		auto config = weiss::Options{};
		config.max_workspace_bytes = 1;
		auto result = weiss::complete(b, 1e-10, config);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error() == weiss::Error::WorkspaceLimit);
	}

	SECTION("work") {
		auto config = weiss::Options{};
		config.max_work = 1;
		auto result = weiss::complete(b, 1e-10, config);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error() == weiss::Error::WorkLimit);
	}

	SECTION("exact constant work") {
		Poly const constant({Scalar{0.25, 0.0}}, 0);
		auto config = weiss::Options{};
		config.max_work = 16;
		auto exact = weiss::complete(constant, 1e-10, config);
		REQUIRE(exact.has_value());
		CHECK(exact->resources().work() == config.max_work);
		--config.max_work;
		auto under = weiss::complete(constant, 1e-10, config);
		REQUIRE_FALSE(under.has_value());
		CHECK(under.error() == weiss::Error::WorkLimit);
	}

	SECTION("exact constant needs no explicit-buffer workspace") {
		Poly const constant({Scalar{0.25, 0.0}}, 0);
		auto config = weiss::Options{};
		config.max_workspace_bytes = 1;
		auto result = weiss::complete(constant, 1e-10, config);
		REQUIRE(result.has_value());
		CHECK(result->resources().final_workspace_bytes() == 0);
		CHECK(result->resources().peak_workspace_bytes() == 0);
		CHECK(result->resources().work() == std::size_t{16});
	}

	SECTION("spectral factorization attempt cap") {
		Poly const slower{{Scalar{0.2, 0.0}, Scalar{0.2, 0.0}, Scalar{0.2, 0.0},
		                   Scalar{0.2, 0.0}},
		                  0};
		auto config = weiss::Options{};
		config.max_iterations = 1;
		auto result = weiss::complete(
				slower, std::numeric_limits<double>::denorm_min(), config);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error() == weiss::Error::NotConverged);
	}
}

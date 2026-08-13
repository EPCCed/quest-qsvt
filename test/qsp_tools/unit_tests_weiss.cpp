//
// Created by erich on 30/08/2025.
//

#include "config/eigen.hpp"
#include "test_helpers.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>

#include <cmath>
#include <complex>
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
TEST_CASE("Laurent Polynomial Computation Test", "[unit][weiss][laurent]") {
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
	auto interpolation = weiss::laurent_interpolation(point_vec);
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
			decltype(weiss::laurent_interpolation(std::declval<Vec const&>()));

	STATIC_REQUIRE(std::same_as<InterpolationResult,
	                            std::expected<Poly, weiss::WeissError>>);

	auto const tolerance = Real{256} * std::numeric_limits<Real>::epsilon();

	SECTION("one sample recovers one constant coefficient") {
		Scalar const expected{Real{0.25}, Real{-0.125}};
		Vec points(1);
		points[0] = expected;

		auto interpolation = weiss::laurent_interpolation(points);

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

		auto interpolation = weiss::laurent_interpolation(points, rho, theta0);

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
	auto empty_result = weiss::laurent_interpolation(empty);
	REQUIRE_FALSE(empty_result.has_value());
	CHECK(empty_result.error() == weiss::WeissError::InvalidInterpolationInput);

	Vec finite(1);
	finite[0] = Scalar{0.25, -0.125};
	for (double const radius : {
					 0.0,
					 -1.0,
					 std::numeric_limits<double>::infinity(),
					 std::numeric_limits<double>::quiet_NaN(),
			 }) {
		auto result = weiss::laurent_interpolation(finite, radius);
		INFO("radius=" << radius);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error() == weiss::WeissError::InvalidInterpolationInput);
	}

	auto bad_angle = weiss::laurent_interpolation(
			finite, 1.0, std::numeric_limits<double>::quiet_NaN());
	REQUIRE_FALSE(bad_angle.has_value());
	CHECK(bad_angle.error() == weiss::WeissError::InvalidInterpolationInput);

	Vec non_finite(1);
	non_finite[0] = Scalar{std::numeric_limits<double>::infinity(), 0.0};
	auto bad_point = weiss::laurent_interpolation(non_finite);
	REQUIRE_FALSE(bad_point.has_value());
	CHECK(bad_point.error() == weiss::WeissError::NonFiniteInput);
}

TEST_CASE("Weiss resource boundaries preserve allocation categories",
          "[unit][weiss][resource][allocation]") {
	using Result = std::expected<int, weiss::WeissError>;

	auto const bad_alloc_result = weiss::details::translate_resource_exceptions(
			[]() -> Result { throw std::bad_alloc{}; });
	REQUIRE_FALSE(bad_alloc_result);
	CHECK(bad_alloc_result.error() == weiss::WeissError::AllocationFailure);

	auto const length_error_result =
			weiss::details::translate_resource_exceptions(
					[]() -> Result { throw std::length_error{"injected length error"}; });
	REQUIRE_FALSE(length_error_result);
	CHECK(length_error_result.error() == weiss::WeissError::ResourceOverflow);
}

TEST_CASE("Weiss preserves polynomial evaluation resource categories",
          "[unit][weiss][resource][polynomial]") {
	CHECK(weiss::details::map_polynomial_failure(
						polynomial::PolynomialError::AllocationFailure) ==
	      weiss::WeissError::AllocationFailure);
	CHECK(weiss::details::map_polynomial_failure(
						polynomial::PolynomialError::ResourceOverflow) ==
	      weiss::WeissError::ResourceOverflow);
	CHECK(weiss::details::map_polynomial_failure(
						polynomial::PolynomialError::ExponentRangeOverflow) ==
	      weiss::WeissError::ResourceOverflow);
}

TEMPLATE_TEST_CASE("Weiss exact constant completion retains certified evidence",
                   "[unit][weiss][completion][constant]",
                   float,
                   double,
                   long double) {
	using Real = TestType;
	using Scalar = std::complex<Real>;
	using Poly = polynomial::Laurent<Scalar>;
	using Report = weiss::WeissCompletionReport<Scalar>;
	using Result = weiss::WeissResult<Scalar>;

	STATIC_REQUIRE(std::same_as<typename Result::value_type, Report>);
	STATIC_REQUIRE(
			std::same_as<decltype(std::declval<Report const&>().a()), Poly const&>);
	STATIC_REQUIRE_FALSE(std::is_default_constructible_v<Report>);
	STATIC_REQUIRE_FALSE(std::is_copy_assignable_v<Report>);
	STATIC_REQUIRE_FALSE(std::is_move_assignable_v<Report>);

	auto const tolerance = Real{4096} * std::numeric_limits<Real>::epsilon();

	SECTION("zero") {
		Poly const b({Scalar{}}, 0);
		auto result = weiss::completion(b, tolerance);

		REQUIRE(result.has_value());
		auto const& report = *result;
		CHECK(report.termination() == weiss::WeissTermination::ExactConstant);
		CHECK(report.a().offset() == 0);
		REQUIRE(report.a().size() == 1);
		CHECK(report.a().at(0) == Scalar{Real{1}, Real{}});
		CHECK(report.sup_norm_enclosure().lower_bound() == Real{});
		CHECK(report.sup_norm_enclosure().upper_bound() == Real{});
		CHECK(report.contractivity_gap_lower_bound() > tolerance);
		CHECK(report.unit_circle_residual_upper_bound() <= tolerance);
		CHECK(report.iterations() == 0);
		CHECK(report.final_grid_size() == 0);
		CHECK(report.peak_grid_size() == 0);
		CHECK(report.final_workspace_bytes() == 0);
		CHECK(report.peak_workspace_bytes() == 0);
		CHECK(report.work() > 0);
	}

	SECTION("nonzero complex constant") {
		Poly const b({Scalar{Real{0.3}, Real{0.4}}}, 0);
		auto result = weiss::completion(b, tolerance);

		REQUIRE(result.has_value());
		auto const& report = *result;
		CHECK(report.termination() == weiss::WeissTermination::ExactConstant);
		CHECK(std::abs(report.a().at(0) - Scalar{std::sqrt(Real{0.75}), Real{}}) <=
		      tolerance);
		CHECK(report.sup_norm_enclosure().lower_bound() <= Real{0.5});
		CHECK(report.sup_norm_enclosure().upper_bound() >= Real{0.5});
		CHECK(report.contractivity_gap_lower_bound() > tolerance);
		CHECK(report.unit_circle_residual_upper_bound() <= tolerance);
		CHECK(report.iterations() == 0);
	}
}

TEST_CASE("Weiss completion validates its full public contract",
          "[unit][weiss][completion][invalid]") {
	using Scalar = std::complex<double>;
	using Poly = polynomial::Laurent<Scalar>;

	auto const legacy_config = weiss::WeissConfig{7, true};
	CHECK(legacy_config.max_iterations == 7);
	CHECK(legacy_config.verbose);
	CHECK(legacy_config.max_grid_size == weiss::WeissConfig{}.max_grid_size);
	CHECK(legacy_config.max_workspace_bytes ==
	      weiss::WeissConfig{}.max_workspace_bytes);
	CHECK(legacy_config.max_work == weiss::WeissConfig{}.max_work);

	Poly const valid({Scalar{0.25, 0.0}}, 0);
	for (double const tolerance : {
					 0.0,
					 -1.0,
					 1.0,
					 std::numeric_limits<double>::infinity(),
					 std::numeric_limits<double>::quiet_NaN(),
			 }) {
		auto result = weiss::completion(valid, tolerance);
		INFO("tolerance=" << tolerance);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error() == weiss::WeissError::InvalidConfiguration);
	}

	auto check_invalid_config = [&valid](weiss::WeissConfig config) {
		auto result = weiss::completion(valid, 1e-8, config);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error() == weiss::WeissError::InvalidConfiguration);
	};
	{
		auto config = weiss::WeissConfig{};
		config.max_iterations = 0;
		check_invalid_config(config);
	}
	{
		auto config = weiss::WeissConfig{};
		config.max_grid_size = 0;
		check_invalid_config(config);
	}
	{
		auto config = weiss::WeissConfig{};
		config.max_workspace_bytes = 0;
		check_invalid_config(config);
	}
	{
		auto config = weiss::WeissConfig{};
		config.max_work = 0;
		check_invalid_config(config);
	}

	auto empty = weiss::completion(Poly{}, 1e-8);
	REQUIRE_FALSE(empty.has_value());
	CHECK(empty.error() == weiss::WeissError::InvalidPolynomial);

	Poly const non_finite({Scalar{std::numeric_limits<double>::quiet_NaN(), 0.0}},
	                      0);
	auto bad_coefficient = weiss::completion(non_finite, 1e-8);
	REQUIRE_FALSE(bad_coefficient.has_value());
	CHECK(bad_coefficient.error() == weiss::WeissError::NonFiniteInput);

	Poly const non_analytic{{Scalar{0.1, 0.0}, Scalar{0.2, 0.0}}, -1};
	auto negative_support = weiss::completion(non_analytic, 1e-8);
	REQUIRE_FALSE(negative_support.has_value());
	CHECK(negative_support.error() == weiss::WeissError::NonAnalyticPolynomial);

	auto overflowing_support = Poly::create({Scalar{0.1, 0.0}, Scalar{0.2, 0.0}},
	                                        std::numeric_limits<int>::max());
	REQUIRE_FALSE(overflowing_support.has_value());
	CHECK(overflowing_support.error() ==
	      polynomial::PolynomialError::ExponentRangeOverflow);
}

TEST_CASE("Weiss preserves certified norm resource failures",
          "[unit][weiss][completion][errors]") {
	using polynomial::SupNormFailure;
	using weiss::WeissError;

	CHECK(weiss::details::map_sup_norm_failure(
						SupNormFailure::ResourceOverflow) == WeissError::ResourceOverflow);
	CHECK(weiss::details::map_sup_norm_failure(
						SupNormFailure::AccountingOverflow) ==
	      WeissError::ResourceOverflow);
	CHECK(
			weiss::details::map_sup_norm_failure(SupNormFailure::AllocationFailure) ==
			WeissError::AllocationFailure);
	CHECK(weiss::details::map_sup_norm_failure(
						SupNormFailure::DirectedRoundingFailure) ==
	      WeissError::DirectedRoundingFailure);
	CHECK(weiss::details::map_sup_norm_failure(
						SupNormFailure::OutwardArithmeticFailure) ==
	      WeissError::OutwardArithmeticFailure);
	CHECK(weiss::details::map_sup_norm_failure(SupNormFailure::InvalidInput) ==
	      WeissError::SupNormFailure);
}

TEST_CASE("Weiss completion separates noncontractive from unresolved margin",
          "[unit][weiss][completion][contractivity]") {
	using Scalar = std::complex<double>;
	using Poly = polynomial::Laurent<Scalar>;

	auto noncontractive = weiss::completion(Poly({Scalar{1.0, 0.0}}, 0), 1e-6);
	REQUIRE_FALSE(noncontractive.has_value());
	CHECK(noncontractive.error() == weiss::WeissError::InvalidPolynomial);

	auto insufficient = weiss::completion(Poly({Scalar{0.9995, 0.0}}, 0), 1e-3);
	REQUIRE_FALSE(insufficient.has_value());
	CHECK(insufficient.error() ==
	      weiss::WeissError::InsufficientContractivityMargin);
}

TEST_CASE("Weiss completion certifies residual and bounded work",
          "[unit][weiss][completion][certificate]") {
	using Scalar = std::complex<double>;
	using Poly = polynomial::Laurent<Scalar>;

	Poly const b{{Scalar{}, Scalar{0.25, 0.0}}, 0};
	auto result = weiss::completion(b, 1e-10);

	REQUIRE(result.has_value());
	auto const& report = *result;
	CHECK(report.termination() == weiss::WeissTermination::CertifiedResidual);
	CHECK(report.sup_norm_enclosure().lower_bound() <= 0.25);
	CHECK(report.sup_norm_enclosure().upper_bound() >= 0.25);
	CHECK(report.contractivity_gap_lower_bound() > 1e-10);
	CHECK(report.unit_circle_residual_upper_bound() <= 1e-10);
	CHECK(report.iterations() >= 1);
	CHECK(report.final_grid_size() >= 2);
	CHECK(report.peak_grid_size() >= report.final_grid_size());
	CHECK(report.final_workspace_bytes() > 0);
	CHECK(report.peak_workspace_bytes() >= report.final_workspace_bytes());
	CHECK(report.work() > 0);

	for (int sample = 0; sample < 64; ++sample) {
		auto const theta = 2.0 * std::numbers::pi * double(sample) / 64.0;
		Scalar const z{std::cos(theta), std::sin(theta)};
		auto const residual = std::abs(std::norm(report.a().evaluate(z)) +
		                               std::norm(b.evaluate(z)) - 1.0);
		CHECK(residual <= report.unit_circle_residual_upper_bound() +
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

	auto baseline = weiss::completion(b, tolerance);
	REQUIRE(baseline.has_value());
	REQUIRE(baseline->peak_grid_size() > 0);
	REQUIRE(baseline->peak_workspace_bytes() > 0);
	REQUIRE(baseline->work() > 0);

	auto config = weiss::WeissConfig{};
	config.max_iterations = baseline->iterations();
	config.max_grid_size = baseline->peak_grid_size();
	config.max_workspace_bytes = baseline->peak_workspace_bytes();
	config.max_work = baseline->work();
	auto limited = weiss::completion(b, tolerance, config);

	REQUIRE(limited.has_value());
	auto const& enclosure = limited->sup_norm_enclosure();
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
	CHECK(limited->iterations() <= config.max_iterations);
	CHECK(limited->peak_grid_size() <= config.max_grid_size);
	CHECK(limited->peak_workspace_bytes() <= config.max_workspace_bytes);
	CHECK(limited->work() <= config.max_work);
	REQUIRE(enclosure.work().total_work_units() > 0);
	CHECK(enclosure.work().total_work_units() + limited->work() >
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

	auto check = [&unresolved](weiss::WeissConfig config,
	                           weiss::WeissError expected) {
		auto result = weiss::completion(unresolved, 1e-10, config);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error() == expected);
	};

	SECTION("grid") {
		auto config = weiss::WeissConfig{};
		config.max_grid_size = 1;
		check(config, weiss::WeissError::GridLimit);
	}
	SECTION("workspace") {
		auto config = weiss::WeissConfig{};
		config.max_workspace_bytes = 1;
		check(config, weiss::WeissError::WorkspaceLimit);
	}
	SECTION("work") {
		auto config = weiss::WeissConfig{};
		config.max_work = 1;
		check(config, weiss::WeissError::WorkLimit);
	}
}

TEST_CASE("Weiss retains resource evidence when its conservative norm admits",
          "[unit][weiss][completion][resources][norm-admission][safe]") {
	using Scalar = std::complex<double>;
	using Poly = polynomial::Laurent<Scalar>;
	constexpr auto tolerance = 1e-6;
	Poly const safe{{Scalar{1e-3, 0.0}, Scalar{1e-3, 0.0}, Scalar{-1e-3, 0.0}},
	                0};
	auto config = weiss::WeissConfig{};
	config.max_grid_size = 8;

	auto result = weiss::completion(safe, tolerance, config);

	REQUIRE(result.has_value());
	auto const& enclosure = result->sup_norm_enclosure();
	REQUIRE(enclosure.resource_evidence());
	CHECK(enclosure.resource_evidence()->kind() ==
	      polynomial::SupNormResourceKind::GridSize);
	CHECK(enclosure.upper_bound() < 1.0 - tolerance);
	CHECK(result->peak_grid_size() <= config.max_grid_size);
}

TEST_CASE("Weiss completion reports the first exhausted resource",
          "[unit][weiss][completion][resources]") {
	using Scalar = std::complex<double>;
	using Poly = polynomial::Laurent<Scalar>;
	Poly const b{{Scalar{}, Scalar{0.25, 0.0}}, 0};

	SECTION("grid") {
		auto config = weiss::WeissConfig{};
		config.max_grid_size = 1;
		auto result = weiss::completion(b, 1e-10, config);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error() == weiss::WeissError::GridLimit);
	}

	SECTION("workspace") {
		auto config = weiss::WeissConfig{};
		config.max_workspace_bytes = 1;
		auto result = weiss::completion(b, 1e-10, config);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error() == weiss::WeissError::WorkspaceLimit);
	}

	SECTION("work") {
		auto config = weiss::WeissConfig{};
		config.max_work = 1;
		auto result = weiss::completion(b, 1e-10, config);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error() == weiss::WeissError::WorkLimit);
	}

	SECTION("exact constant work") {
		Poly const constant({Scalar{0.25, 0.0}}, 0);
		auto config = weiss::WeissConfig{};
		config.max_work = 1;
		auto result = weiss::completion(constant, 1e-10, config);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error() == weiss::WeissError::WorkLimit);
	}

	SECTION("exact constant needs no explicit-buffer workspace") {
		Poly const constant({Scalar{0.25, 0.0}}, 0);
		auto config = weiss::WeissConfig{};
		config.max_workspace_bytes = 1;
		auto result = weiss::completion(constant, 1e-10, config);
		REQUIRE(result.has_value());
		CHECK(result->final_workspace_bytes() == 0);
		CHECK(result->peak_workspace_bytes() == 0);
		CHECK(result->work() > 0);
	}

	SECTION("spectral factorization attempt cap") {
		Poly const slower{{Scalar{0.2, 0.0}, Scalar{0.2, 0.0}, Scalar{0.2, 0.0},
		                   Scalar{0.2, 0.0}},
		                  0};
		auto config = weiss::WeissConfig{};
		config.max_iterations = 1;
		auto result = weiss::completion(
				slower, std::numeric_limits<double>::denorm_min(), config);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error() == weiss::WeissError::NotConverged);
	}
}

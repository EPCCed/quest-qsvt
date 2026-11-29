#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <Eigen/Dense>
#include <expected>
#include <limits>
#include <numbers>
#include <type_traits>
#include <utility>

#include "polynomial.hpp"
#include "weiss.hpp"

using namespace qsp_tools;

TEMPLATE_TEST_CASE("Laurent interpolation maps every centered Fourier mode",
                   "[unit][weiss][laurent][interpolation]",
                   float) {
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
				{Scalar{Real{0.125}, static_cast<Real>(-0.05)},
				 Scalar{static_cast<Real>(-0.2), static_cast<Real>(0.1)},
				 Scalar{static_cast<Real>(0.3), static_cast<Real>(0.04)}},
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

TEMPLATE_TEST_CASE("Weiss exact constant completion retains certified evidence",
                   "[unit][weiss][completion][constant]",
                   float) {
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

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>

#include <complex>
#include <cmath>
#include <ranges>

#include <Eigen/Core>

import quest.test.qsp.chebyshev;

using namespace qsp_tools::chebyshev;
using namespace Catch;
using namespace test::qsp::chebyshev;

TEST_CASE("evaluate_polynomial - Horner's method", "[unit][polynomial]") {
	SECTION("Real polynomial evaluation") {
		auto coeffs = make_vector({1.0, 2.0, 3.0});  // 1 + 2x + 3x^2

		REQUIRE_THAT(evaluate_polynomial(coeffs, 0.0),
		             Matchers::WithinAbs(1.0, epsilon));
		REQUIRE_THAT(evaluate_polynomial(coeffs, 1.0),
		             Matchers::WithinAbs(6.0, epsilon));
		REQUIRE_THAT(evaluate_polynomial(coeffs, -1.0),
		             Matchers::WithinAbs(2.0, epsilon));
	}

	SECTION("Complex polynomial evaluation") {
		using C = std::complex<double>;
		auto coeffs = make_vector({C{1.0, 0.0}, C{0.0, 1.0}, C{-1.0, 0.0}});
		// 1 + ix - x^2

		C result = evaluate_polynomial(coeffs, C{2.0, 0.0});
		REQUIRE(std::abs(result - C{-3.0, 2.0}) < epsilon);
	}

	SECTION("Empty polynomial") {
		Eigen::VectorXd empty;
		REQUIRE_THAT(evaluate_polynomial(empty, 5.0),
		             Matchers::WithinAbs(0.0, epsilon));
	}

	SECTION("Constant polynomial") {
		auto coeffs = make_vector({42.0});

		auto test_points = GENERATE(as<double>{}, -10.0, 0.0, 1.0, 10.0);
		REQUIRE_THAT(evaluate_polynomial(coeffs, test_points),
		             Matchers::WithinAbs(42.0, epsilon));
	}
}

TEST_CASE("chebyshev_t - Chebyshev polynomial evaluation",
          "[unit][chebyshev]") {
	SECTION("Basic Chebyshev polynomials") {
		// T_0(x) = 1
		REQUIRE_THAT(chebyshev_t(0u, 0.5), Matchers::WithinAbs(1.0, epsilon));

		// T_1(x) = x
		REQUIRE_THAT(chebyshev_t(1u, 0.5), Matchers::WithinAbs(0.5, epsilon));

		// T_2(x) = 2x^2 - 1
		REQUIRE_THAT(chebyshev_t(2u, 0.5),
		             Matchers::WithinAbs(2 * 0.25 - 1, epsilon));

		// T_3(x) = 4x^3 - 3x
		double x = 0.5;
		REQUIRE_THAT(chebyshev_t(3u, x),
		             Matchers::WithinAbs(4 * x * x * x - 3 * x, epsilon));
	}

	SECTION("Chebyshev at special points") {
		// T_n(1) = 1
		for (int n : {0, 1, 2, 3, 10, 20}) {
			REQUIRE_THAT(chebyshev_t(static_cast<std::size_t>(n), 1.0),
			             Matchers::WithinAbs(1.0, epsilon));
		}

		// T_n(-1) = (-1)^n
		for (int n : {0, 1, 2, 3, 4, 5}) {
			double expected = (n % 2 == 0) ? 1.0 : -1.0;
			REQUIRE_THAT(chebyshev_t(static_cast<std::size_t>(n), -1.0),
			             Matchers::WithinAbs(expected, epsilon));
		}
	}

	SECTION("Complex argument") {
		using C = std::complex<double>;
		C z{0.5, 0.3};

		// T_2(z) = 2z^2 - 1
		C expected = 2.0 * z * z - 1.0;
		C result = chebyshev_t(2u, z);
		REQUIRE(std::abs(result - expected) < epsilon);
	}
}

TEST_CASE("evaluate_chebyshev - Clenshaw's algorithm", "[unit][chebyshev]") {
	SECTION("Compare with direct evaluation") {
		// p(x) = T_0 + 2T_1 + 3T_2
		auto coeffs = make_vector({1.0, 2.0, 3.0});

		auto test_values = GENERATE(table<double, double>({
				{-1.0, 2.0},  // 1 + 2(-1) + 3(1) = 2
				{0.0, -2.0},  // 1 + 0 + 3(-1) = -2
				{1.0, 6.0},   // 1 + 2 + 3 = 6
		}));

		double x = std::get<0>(test_values);
		double expected = std::get<1>(test_values);

		REQUIRE_THAT(evaluate_chebyshev(coeffs, x),
		             Matchers::WithinAbs(expected, epsilon));
	}

	SECTION("Complex coefficients") {
		using C = std::complex<double>;
		auto coeffs = make_vector({C{1.0, 0.0}, C{0.0, 1.0}});

		C result = evaluate_chebyshev(coeffs, 0.5);
		C expected = C{1.0, 0.0} + C{0.0, 1.0} * 0.5;  // 1 + 0.5i
		REQUIRE(std::abs(result - expected) < epsilon);
	}

	SECTION("High degree polynomial") {
		// Create coefficients for a high-degree polynomial
		constexpr int degree = 20;
		Eigen::VectorXd coeffs = Eigen::VectorXd::Random(degree);

		// Evaluate at multiple points
		auto test_points = std::views::iota(-10, 11) |
		                   std::views::transform([](int i) { return i * 0.1; });

		for (double x : test_points) {
			// Just verify it doesn't crash and gives finite results
			double result = evaluate_chebyshev(coeffs, x);
			REQUIRE(std::isfinite(result));
		}
	}
}

TEST_CASE("evaluate_chebyshev_on_interval", "[unit][chebyshev][interval]") {
	using C = std::complex<double>;

	SECTION("Linear transformation from [-1,1] to [a,b]") {
		auto coeffs = make_vector({C{1.0, 0.0}, C{2.0, 0.0}});
		double a = 0.0, b = 2.0;

		// x=1 maps to t=0 in [-1,1]
		C result = evaluate_chebyshev_on_interval(coeffs, 1.0, a, b);
		C expected = evaluate_chebyshev(coeffs, 0.0);
		REQUIRE(std::abs(result - expected) < epsilon);

		// x=0 maps to t=-1
		result = evaluate_chebyshev_on_interval(coeffs, 0.0, a, b);
		expected = evaluate_chebyshev(coeffs, -1.0);
		REQUIRE(std::abs(result - expected) < epsilon);

		// x=2 maps to t=1
		result = evaluate_chebyshev_on_interval(coeffs, 2.0, a, b);
		expected = evaluate_chebyshev(coeffs, 1.0);
		REQUIRE(std::abs(result - expected) < epsilon);
	}
}

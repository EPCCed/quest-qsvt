#include "chebyshev_test_helpers.hpp"

TEST_CASE("chebyshev_to_monomial conversion", "[unit][conversion]") {
	SECTION("Low degree polynomials") {
		// T_0 = 1
		auto cheb0 = make_vector({1.0});
		auto mono0 = chebyshev_to_monomial(cheb0);
		REQUIRE_THAT(compute_L_infinity_error(mono0, make_vector({1.0})),
		             Matchers::WithinAbs(0.0, epsilon));

		// T_1 = x
		auto cheb1 = make_vector({0.0, 1.0});
		auto mono1 = chebyshev_to_monomial(cheb1);
		REQUIRE_THAT(compute_L_infinity_error(mono1, make_vector({0.0, 1.0})),
		             Matchers::WithinAbs(0.0, epsilon));

		// T_2 = 2x^2 - 1
		auto cheb2 = make_vector({0.0, 0.0, 1.0});
		auto mono2 = chebyshev_to_monomial(cheb2);
		REQUIRE_THAT(compute_L_infinity_error(mono2, make_vector({-1.0, 0.0, 2.0})),
		             Matchers::WithinAbs(0.0, epsilon));
	}

	SECTION("Linear combination of Chebyshev polynomials") {
		// p(x) = 2T_0 + 3T_1 = 2 + 3x
		auto cheb = make_vector({2.0, 3.0});
		auto mono = chebyshev_to_monomial(cheb);
		REQUIRE_THAT(compute_L_infinity_error(mono, make_vector({2.0, 3.0})),
		             Matchers::WithinAbs(0.0, epsilon));

		// p(x) = T_0 + T_2 = 1 + (2x^2 - 1) = 2x^2
		auto cheb2 = make_vector({1.0, 0.0, 1.0});
		auto mono2 = chebyshev_to_monomial(cheb2);
		REQUIRE_THAT(compute_L_infinity_error(mono2, make_vector({0.0, 0.0, 2.0})),
		             Matchers::WithinAbs(0.0, epsilon));
	}

	SECTION("Complex coefficients") {
		using C = std::complex<double>;
		auto cheb = make_vector({C{1.0, 1.0}, C{2.0, -1.0}});
		auto mono = chebyshev_to_monomial(cheb);

		// Should preserve complex structure
		REQUIRE(mono.size() == cheb.size());
		REQUIRE(std::abs(mono[0] - C{1.0, 1.0}) < epsilon);
		REQUIRE(std::abs(mono[1] - C{2.0, -1.0}) < epsilon);
	}
}

TEST_CASE("monomial_to_chebyshev conversion", "[unit][conversion]") {
	SECTION("Low degree polynomials") {
		// 1 = T_0
		auto mono0 = make_vector({1.0});
		auto cheb0 = monomial_to_chebyshev(mono0);
		REQUIRE_THAT(compute_L_infinity_error(cheb0, make_vector({1.0})),
		             Matchers::WithinAbs(0.0, 1e-8));

		// x = T_1
		auto mono1 = make_vector({0.0, 1.0});
		auto cheb1 = monomial_to_chebyshev(mono1);
		REQUIRE_THAT(compute_L_infinity_error(cheb1, make_vector({0.0, 1.0})),
		             Matchers::WithinAbs(0.0, 1e-8));

		// x^2 = (T_0 + T_2)/2
		auto mono2 = make_vector({0.0, 0.0, 1.0});
		auto cheb2 = monomial_to_chebyshev(mono2);
		REQUIRE_THAT(compute_L_infinity_error(cheb2, make_vector({0.5, 0.0, 0.5})),
		             Matchers::WithinAbs(0.0, 1e-8));
	}

	SECTION("Round-trip conversion") {
		// Test that converting back and forth preserves the polynomial
		auto original = make_vector({1.0, -2.0, 3.0, -4.0, 5.0});

		auto cheb = monomial_to_chebyshev(original);
		auto recovered = chebyshev_to_monomial(cheb);

		REQUIRE_THAT(compute_L_infinity_error(original, recovered),
		             Matchers::WithinAbs(0.0, 1e-8));
	}
}

TEST_CASE("monomial_to_chebyshev_on_interval", "[unit][conversion][interval]") {
	using C = std::complex<double>;

	SECTION("Polynomial on [0,1]") {
		// p(x) = x on [0,1]
		auto mono = make_vector({C{0.0, 0.0}, C{1.0, 0.0}});
		double a = 0.0, b = 1.0;

		auto cheb = monomial_to_chebyshev_on_interval(mono, a, b);

		// Verify by evaluating at several points
		auto test_points = {0.0, 0.25, 0.5, 0.75, 1.0};
		for (double x : test_points) {
			C mono_val = evaluate_polynomial(mono, x);
			C cheb_val = evaluate_chebyshev_on_interval(cheb, x, a, b);
			REQUIRE(std::abs(mono_val - cheb_val) < 1e-8);
		}
	}

	SECTION("Complex polynomial on arbitrary interval") {
		auto mono = make_vector({C{1.0, 1.0}, C{0.0, 2.0}, C{-1.0, 0.0}});
		double a = -2.0, b = 3.0;

		auto cheb = monomial_to_chebyshev_on_interval(mono, a, b);

		// Test at Chebyshev nodes and random points
		std::array<double, 5> test_points = {-2.0, -0.5, 0.5, 2.0, 3.0};
		for (double x : test_points) {
			C mono_val = evaluate_polynomial(mono, x);
			C cheb_val = evaluate_chebyshev_on_interval(cheb, x, a, b);
			REQUIRE(std::abs(mono_val - cheb_val) < 1e-8);
		}
	}
}

TEST_CASE("transform_chebyshev_basis", "[unit][chebyshev][interval]") {
	using C = std::complex<double>;

	SECTION("Basis transformation preserves evaluation") {
		auto cheb_normalized = make_vector({C{1.0, 0.0}, C{2.0, 0.0}, C{3.0, 0.0}});
		double a = -2.0, b = 4.0;

		auto cheb_interval = transform_chebyshev_basis(cheb_normalized, a, b);

		// The coefficients should be the same
		REQUIRE_THAT(compute_L_infinity_error(cheb_normalized, cheb_interval),
		             Matchers::WithinAbs(0.0, epsilon));

		// But evaluation requires proper coordinate transformation
		auto test_x_interval = {-2.0, -1.0, 0.0, 1.0, 2.0, 3.0, 4.0};
		for (double x : test_x_interval) {
			// Transform x from [a,b] to [-1,1]
			double t = (2 * x - (a + b)) / (b - a);

			C val_normalized = evaluate_chebyshev(cheb_normalized, t);
			C val_interval = evaluate_chebyshev_on_interval(cheb_interval, x, a, b);

			REQUIRE(std::abs(val_normalized - val_interval) < epsilon);
		}
	}
}

TEST_CASE("Edge cases and numerical stability", "[unit][edge-cases]") {
	SECTION("Very high degree polynomials") {
		constexpr int high_degree = 100;
		Eigen::VectorXd coeffs = Eigen::VectorXd::Ones(high_degree);

		// Should not overflow or produce NaN
		double result = evaluate_chebyshev(coeffs, 0.99);
		REQUIRE(std::isfinite(result));
	}

	SECTION("Near-zero interval width") {
		using C = std::complex<double>;
		auto mono = make_vector({C{1.0, 0.0}, C{2.0, 0.0}});
		double a = 1.0, b = 1.0 + 1e-10;

		auto cheb = monomial_to_chebyshev_on_interval(mono, a, b);

		// Should handle gracefully without division by zero
		REQUIRE(std::ranges::all_of(
				std::views::iota(Eigen::Index{0}, cheb.size()), [&](Eigen::Index i) {
					return std::isfinite(cheb[i].real()) && std::isfinite(cheb[i].imag());
				}));
	}

	SECTION("Empty vectors") {
		Eigen::VectorXd empty;

		auto mono_result = chebyshev_to_monomial(empty);
		REQUIRE(mono_result.size() == 0);

		auto cheb_result = monomial_to_chebyshev(empty);
		REQUIRE(cheb_result.size() == 0);
	}
}

// Also add this helper function to test the interval conversions

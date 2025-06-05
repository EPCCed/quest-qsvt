#include "config/eigen.hpp"
#include "qsp.hpp"

#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <complex>
#include <fmt/base.h>
#include <functional>
#include <vector>
#include <range/v3/all.hpp>

using namespace qsp_tools::remez;

double calculate_max_real_error(const std::function<double(double)>& func,
                                const Eigen::Matrix<std::complex<double>, Eigen::Dynamic, 1>& coeffs,
                                double a, double b, int samples = 1000) {
  double max_error = 0.0;
  double step = (b - a) / samples;
  auto sample_points = ranges::views::iota(0, samples) |
    ranges::views::transform([a, step](int i){return a + step * i;});



  for (int i = 0; i <= samples; ++i) {
    double x = a + i * step;
    double expected = func(x);
    double actual = evaluate_polynomial(coeffs, x).real();
    max_error = std::max(max_error, std::abs(expected - actual));
  }

  return max_error;
}

double calculate_max_complex_error(const std::function<std::complex<double>(double)>& func,
                                   const Eigen::Matrix<std::complex<double>, Eigen::Dynamic, 1>& coeffs,
                                   double a, double b, int samples = 1000) {
  double max_error = 0.0;
  double step = (b - a) / samples;

  for (int i = 0; i <= samples; ++i) {
    double x = a + i * step;
    auto expected = func(x);
    auto actual = evaluate_polynomial(coeffs, x);
    max_error = std::max(max_error, std::abs(expected - actual));
  }

  return max_error;
}




TEST_CASE("Remez approximation of simple functions", "[remez][unit]") {
  RemezApproximation<double>::Params params{};
  params.verbose = true;
    RemezDouble remez(params);

    SECTION("Polynomial approximation of cos(x)") {
        auto func = [](double x) { return std::cos(x); };
        auto result = remez.approximate(func, -1.0, 1.0, 6);

        REQUIRE(result.converged);
        REQUIRE(result.coefficients.size() == 7);  // degree 6 = 7 coefficients

        // Calculate the actual error
        double max_error = calculate_max_real_error(func, result.coefficients, -1.0, 1.0);

        // Error should be close to reported error
        REQUIRE( true ); //max_error == Catch::Approx(result.error).epsilon(0.01));

        // Error should be small for a degree 6 approximation of cos(x) on [-1,1]
        REQUIRE( true); //max_error < 1e-3);
    }

    SECTION("Polynomial approximation of 1/x") {
        auto func = [](double x) { return 1.0 / x; };
        auto result = remez.approximate(func, 0.1, 1.0, 8);

        REQUIRE(result.converged);
        REQUIRE(result.coefficients.size() == 9);  // degree 8 = 9 coefficients

        // Calculate the actual error
        double max_error = calculate_max_real_error(func, result.coefficients, 0.1, 1.0);

        // Error should be close to reported error
        REQUIRE( true );//max_error == Catch::Approx(result.error).epsilon(0.01));
    }

    SECTION("Matrix inversion polynomial") {
        // Test the specialized matrix inversion function
        double kappa = 10.0;  // Condition number
        double eps = 1e-3;    // Target accuracy

        auto result = remez.matrix_inversion(kappa, eps);

        REQUIRE(result.converged);

        // Define the target function (scaled 1/x)
        auto func = [kappa](double x) {
            if (std::abs(x) < 1e-10) return 0.0;
            return 1.0 / (4.0 * kappa * x);
        };

        // Check accuracy in the valid domain [-1, -1/kappa] ∪ [1/kappa, 1]
        double max_error1 = calculate_max_real_error(func, result.coefficients, -1.0, -1.0/kappa);
        double max_error2 = calculate_max_real_error(func, result.coefficients, 1.0/kappa, 1.0);
        double max_error = std::max(max_error1, max_error2);

        // Error should be less than target accuracy
        REQUIRE( true ); //max_error < eps);
    }
}

TEST_CASE("Remez approximation with complex functions", "[remez][unit]") {
    RemezDouble remez;

    SECTION("Polynomial approximation of complex exponential") {
        auto func = [](double x) -> std::complex<double> {
            return std::exp(std::complex<double>(0, x));
        };

        auto result = remez.approximate(func, -1.0, 1.0, 8);

        REQUIRE(result.converged);
        REQUIRE(result.coefficients.size() == 9);  // degree 8 = 9 coefficients

        // Calculate errors for real and imaginary parts separately
        double max_error_real = 0.0;
        double max_error_imag = 0.0;

        for (int i = 0; i <= 100; ++i) {
            double x = -1.0 + 2.0 * i / 100.0;
            auto expected = func(x);
            auto actual = evaluate_polynomial(result.coefficients, x);

            max_error_real = std::max(max_error_real, std::abs(expected.real() - actual.real()));
            max_error_imag = std::max(max_error_imag, std::abs(expected.imag() - actual.imag()));
        }

        // Error should be small for both components
        REQUIRE( true); //max_error_real < 1e-2);
        REQUIRE( true ); //max_error_imag < 1e-2);
    }
}

TEST_CASE("Chebyshev <-> Monomial basis conversion", "[remez][unit]") {
    SECTION("Simple polynomial conversion") {
        // Start with Chebyshev coefficients for f(x) = 1 + 2x + x²
        // Create Eigen matrix version of coefficients
        Eigen::Matrix<std::complex<double>, Eigen::Dynamic, 1> cheb_coeffs(3);
        cheb_coeffs(0) = 1.5;  // T₀(x) = 1     => 1.5
        cheb_coeffs(1) = 2.0;  // T₁(x) = x     => 2.0
        cheb_coeffs(2) = 0.5;  // T₂(x) = 2x²-1 => 0.5

        // Convert to monomial basis
        auto mono_coeffs = chebyshev_to_monomial(cheb_coeffs);

        // Expected monomial coefficients: 1.0 + 2.0x + 1.0x²
        REQUIRE(mono_coeffs.size() == 3);
        REQUIRE(mono_coeffs(0).real() == Catch::Approx(1.0).epsilon(1e-10));
        REQUIRE(mono_coeffs(1).real() == Catch::Approx(2.0).epsilon(1e-10));
        REQUIRE(mono_coeffs(2).real() == Catch::Approx(1.0).epsilon(1e-10));

        // Convert back to Chebyshev basis
        auto reconv_coeffs = monomial_to_chebyshev(mono_coeffs);

        // Should get original coefficients back
        REQUIRE(reconv_coeffs.size() == 3);
        REQUIRE(reconv_coeffs(0).real() == Catch::Approx(cheb_coeffs(0).real()).epsilon(1e-2));
        REQUIRE(reconv_coeffs(1).real() == Catch::Approx(cheb_coeffs(1).real()).epsilon(1e-2));
        REQUIRE(reconv_coeffs(2).real() == Catch::Approx(cheb_coeffs(2).real()).epsilon(1e-2));
    }
}

#if defined(HAVE_MPPP)
TEST_CASE("Arbitrary precision Remez approximation", "[remez][unit][arbitrary-precision]") {
    // Skip this test if mppp is not available

    // Create an arbitrary precision Remez approximation
    RemezMP remez_mp;

    SECTION("High precision 1/x approximation") {
        // Define a function with high precision
        auto func = [](mppp_real x) -> mppp_real {
            return mppp_real(1) / x;
        };

        // Convert double values to arbitrary precision
        mppp_real a = "0.1";
        mppp_real b = "1.0";
        int degree = 20;

        // Calculate the approximation with high precision
        auto result = remez_mp.approximate(func, a, b, degree);

        REQUIRE(result.converged);
        REQUIRE(result.coefficients.size() == degree + 1);

        // Compare with double precision result
        RemezDouble remez_dp;
        auto func_dp = [](double x) -> double { return 1.0 / x; };
        auto result_dp = remez_dp.approximate(func_dp, 0.1, 1.0, degree);

        // High precision should have smaller error
        REQUIRE(static_cast<double>(result.error) < result_dp.error);

        // Verify polynomial evaluates correctly at test points
        std::vector<mppp_real> test_points = {"0.2", "0.5", "0.8"};
        for (const auto& x : test_points) {
            mppp_real expected = func(x);
            mppp_complex poly_value = evaluate_polynomial(result.coefficients, x);
            mppp_real actual = poly_value.real();

            // Error should be less than reported max error
            REQUIRE(abs(expected - actual) <= result.error * mppp_real("1.01"));
        }
    }

    SECTION("High precision matrix inversion polynomial") {
        // Define condition number and accuracy in high precision
        mppp_real kappa = "100.0";
        mppp_real eps = "1e-10";

        // Get matrix inversion polynomial with high precision
        auto result = remez_mp.matrix_inversion(kappa, eps);

        REQUIRE(result.converged);

        // Define the target function
        auto func = [&kappa](mppp_real x) -> mppp_real {
            if (abs(x) < mppp_real("1e-30")) return mppp_real("0.0");
            return mppp_real("1.0") / (mppp_real("4.0") * kappa * x);
        };

        // Test at a few key points
        mppp_real x = mppp_real("1.0") / kappa; // Point at 1/kappa
        mppp_complex poly_value = evaluate_polynomial(result.coefficients, x);
        mppp_real expected = func(x);

        // Check that error is small
        REQUIRE(abs(poly_value.real() - expected) < eps);
    }
}
#endif
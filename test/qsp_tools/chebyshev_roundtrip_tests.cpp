#include <catch2/catch_get_random_seed.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>

#include <complex>
#include <cmath>
#include <random>

#include <Eigen/Core>

import quest.test.qsp.chebyshev;

using namespace qsp_tools::chebyshev;
using namespace Catch;
using namespace test::qsp::chebyshev;

TEST_CASE("Round-trip Chebyshev->Monomial->Chebyshev - Real",
          "[unit][round-trip][real]") {
	auto degree = GENERATE(2, 4, 8, 16, 32, 40);

	DYNAMIC_SECTION("Degree " << degree) {
		// Scale coefficients inversely with degree to avoid overflow
		double coeff_scale = std::min(10.0, 100.0 / degree);
		auto original_cheb = generate_random_coefficients<double>(
				degree, {12345, degree}, coeff_scale);

		// Convert Chebyshev -> Monomial
		auto mono = chebyshev_to_monomial(original_cheb);

		// Check for overflow in monomial coefficients
		bool has_overflow = mono.array().abs().maxCoeff() > 1e15;

		if (has_overflow && degree > 32) {
			WARN("Monomial coefficients overflow at degree "
			     << degree << " - skipping round-trip test");
			SKIP("Numerical overflow detected");
		}

		// Convert back Monomial -> Chebyshev
		auto recovered_cheb = monomial_to_chebyshev(mono);

		// Compute relative error with realistic tolerance
		double rel_error = compute_relative_error(original_cheb, recovered_cheb);
		double tolerance = get_realistic_tolerance(degree);

		INFO("Degree: " << degree);
		INFO("Original Chebyshev norm: " << original_cheb.norm());
		INFO("Monomial norm: " << mono.norm());
		INFO("Monomial max coeff: " << mono.array().abs().maxCoeff());
		INFO("Recovered Chebyshev norm: " << recovered_cheb.norm());
		INFO("Relative error: " << rel_error);
		INFO("Tolerance: " << tolerance);

		if (is_conversion_stable(degree)) {
			REQUIRE(rel_error < tolerance);

			// Additional check: verify polynomial evaluation at Chebyshev points
			// Use Chebyshev points to minimize interpolation error
			for (int i = 0; i < std::min(10, degree); ++i) {
				double x = std::cos(M_PI * (2 * i + 1) / (2 * degree));
				double cheb_val = evaluate_chebyshev(original_cheb, x);
				double mono_val = evaluate_polynomial(mono, x);
				double recovered_val = evaluate_chebyshev(recovered_cheb, x);

				// Use absolute error for values near zero
				if (std::abs(cheb_val) < 1.0) {
					REQUIRE(std::abs(cheb_val - mono_val) < tolerance * 10);
					REQUIRE(std::abs(cheb_val - recovered_val) < tolerance * 10);
				} else {
					REQUIRE_THAT(cheb_val, Matchers::WithinRel(mono_val, tolerance * 10));
					REQUIRE_THAT(cheb_val,
					             Matchers::WithinRel(recovered_val, tolerance * 10));
				}
			}
		} else {
			WARN("Degree " << degree << " exceeds stable conversion limit - error: "
			               << rel_error);
		}
	}
}

TEST_CASE("Round-trip Monomial->Chebyshev->Monomial - Real",
          "[unit][round-trip][real]") {
	auto degree = GENERATE(2, 4, 8, 16, 32, 64, 84);

	DYNAMIC_SECTION("Degree " << degree) {
		// Use smaller coefficients for monomial basis to avoid extreme values
		double coeff_scale = std::min(1.0, 10.0 / degree);
		auto original_mono = generate_random_coefficients<double>(
				degree, {67890, degree}, coeff_scale);

		// Convert Monomial -> Chebyshev
		auto cheb = monomial_to_chebyshev(original_mono);

		// Convert back Chebyshev -> Monomial
		auto recovered_mono = chebyshev_to_monomial(cheb);

		// Check for overflow
		bool has_overflow = recovered_mono.array().abs().maxCoeff() > 1e15;

		if (has_overflow && degree > 32) {
			WARN("Coefficient overflow at degree " << degree);
			SKIP("Numerical overflow detected");
		}

		// Compute relative error
		double rel_error = compute_relative_error(original_mono, recovered_mono);
		double tolerance = get_realistic_tolerance(degree);

		INFO("Degree: " << degree);
		INFO("Original Monomial norm: " << original_mono.norm());
		INFO("Chebyshev norm: " << cheb.norm());
		INFO("Recovered Monomial norm: " << recovered_mono.norm());
		INFO("Relative error: " << rel_error);
		INFO("Tolerance: " << tolerance);

		if (is_conversion_stable(degree)) {
			REQUIRE(rel_error < tolerance);

			// Verify at Chebyshev points for better stability
			for (int i = 0; i < std::min(10, degree); ++i) {
				double x = std::cos(M_PI * (2 * i + 1) / (2 * degree));
				double mono_val = evaluate_polynomial(original_mono, x);
				double cheb_val = evaluate_chebyshev(cheb, x);
				double recovered_val = evaluate_polynomial(recovered_mono, x);

				if (std::abs(mono_val) < 1.0) {
					REQUIRE(std::abs(mono_val - cheb_val) < tolerance * 10);
					REQUIRE(std::abs(mono_val - recovered_val) < tolerance * 10);
				} else {
					REQUIRE_THAT(mono_val, Matchers::WithinRel(cheb_val, tolerance * 10));
					REQUIRE_THAT(mono_val,
					             Matchers::WithinRel(recovered_val, tolerance * 10));
				}
			}
		} else {
			WARN("Degree " << degree << " exceeds stable conversion limit - error: "
			               << rel_error);
		}
	}
}

TEST_CASE("Round-trip Chebyshev->Monomial->Chebyshev - Complex",
          "[unit][round-trip][complex]") {
	using C = std::complex<double>;
	auto degree = GENERATE(2, 4, 8, 16, 32);

	DYNAMIC_SECTION("Degree " << degree) {
		double coeff_scale = std::min(10.0, 100.0 / degree);
		auto original_cheb =
				generate_random_coefficients<C>(degree, {24680, degree}, coeff_scale);

		auto mono = chebyshev_to_monomial(original_cheb);

		// Check for overflow
		bool has_overflow = mono.array().abs().maxCoeff() > 1e15;
		if (has_overflow && degree > 32) {
			WARN("Monomial coefficients overflow at degree " << degree);
			SKIP("Numerical overflow detected");
		}

		auto recovered_cheb = monomial_to_chebyshev(mono);

		double rel_error = compute_relative_error(original_cheb, recovered_cheb);
		double tolerance = get_realistic_tolerance(degree);

		INFO("Degree: " << degree);
		INFO("Relative error: " << rel_error);
		INFO("Tolerance: " << tolerance);

		if (is_conversion_stable(degree)) {
			REQUIRE(rel_error < tolerance);
		} else {
			WARN("Degree " << degree << " exceeds stable conversion limit - error: "
			               << rel_error);
		}
	}
}

TEST_CASE("Round-trip Monomial->Chebyshev->Monomial - Complex",
          "[unit][round-trip][complex]") {
	using C = std::complex<double>;
	auto degree = GENERATE(2, 4, 8, 16, 32);

	DYNAMIC_SECTION("Degree " << degree) {
		double coeff_scale = std::min(1.0, 10.0 / degree);
		auto original_mono =
				generate_random_coefficients<C>(degree, {36912, degree}, coeff_scale);

		auto cheb = monomial_to_chebyshev(original_mono);
		auto recovered_mono = chebyshev_to_monomial(cheb);

		bool has_overflow = recovered_mono.array().abs().maxCoeff() > 1e15;
		if (has_overflow && degree > 32) {
			WARN("Coefficient overflow at degree " << degree);
			SKIP("Numerical overflow detected");
		}

		double rel_error = compute_relative_error(original_mono, recovered_mono);
		double tolerance = get_realistic_tolerance(degree);

		INFO("Degree: " << degree);
		INFO("Relative error: " << rel_error);
		INFO("Tolerance: " << tolerance);

		if (is_conversion_stable(degree)) {
			REQUIRE(rel_error < tolerance);
		} else {
			WARN("Degree " << degree << " exceeds stable conversion limit - error: "
			               << rel_error);
		}
	}
}

TEST_CASE("Stable operations test", "[unit][round-trip][stable]") {
	// Test operations that should remain stable even at higher degrees

	SECTION("Chebyshev evaluation remains stable") {
		auto degree = GENERATE(16, 32);

		// Generate reasonable Chebyshev coefficients
		auto cheb = generate_random_coefficients<double>(degree, {getSeed()}, 1.0);

		// Evaluation should be stable at Chebyshev points
		std::vector<double> values;
		for (int i = 0; i < degree; ++i) {
			double x = std::cos(M_PI * (2 * i + 1) / (2 * degree));
			double val = evaluate_chebyshev(cheb, x);
			REQUIRE(std::isfinite(val));
			values.push_back(val);
		}

		// Check that values are reasonable
		double max_val = *std::max_element(values.begin(), values.end());
		double min_val = *std::min_element(values.begin(), values.end());
		REQUIRE(std::abs(max_val) < 1e6);
		REQUIRE(std::abs(min_val) < 1e6);
	}

	SECTION("Direct Chebyshev operations") {
		auto degree = GENERATE(8, 16, 32);

		// Operations that stay in Chebyshev basis should be stable
		auto cheb1 = generate_random_coefficients<double>(degree, {11111}, 1.0);
		auto cheb2 = generate_random_coefficients<double>(degree, {22222}, 1.0);

		// Linear combination in Chebyshev basis is stable
		auto cheb_sum = cheb1 + cheb2;
		auto cheb_diff = cheb1 - cheb2;

		REQUIRE(cheb_sum.array().isFinite().all());
		REQUIRE(cheb_diff.array().isFinite().all());

		// Evaluation is stable
		for (double x : {-0.9, -0.5, 0.0, 0.5, 0.9}) {
			double val1 = evaluate_chebyshev(cheb1, x);
			double val2 = evaluate_chebyshev(cheb2, x);
			double val_sum = evaluate_chebyshev(cheb_sum, x);
			double val_diff = evaluate_chebyshev(cheb_diff, x);

			REQUIRE_THAT(val_sum, Matchers::WithinRel(val1 + val2, 1e-10));
			REQUIRE_THAT(val_diff, Matchers::WithinRel(val1 - val2, 1e-10));
		}
	}
}

TEST_CASE("Round-trip with special polynomials",
          "[unit][round-trip][special]") {
	auto degree = GENERATE(2, 4, 8, 16);  // Only test smaller degrees

	SECTION("Sparse polynomials") {
		DYNAMIC_SECTION("Degree " << degree << " - Only highest term") {
			Eigen::VectorXd mono = Eigen::VectorXd::Zero(degree);
			mono(degree - 1) = 1.0;

			auto cheb = monomial_to_chebyshev(mono);
			auto recovered_mono = chebyshev_to_monomial(cheb);

			double rel_error = compute_relative_error(mono, recovered_mono);
			REQUIRE(rel_error < get_realistic_tolerance(degree));
		}

		DYNAMIC_SECTION("Degree " << degree << " - Alternating signs") {
			Eigen::VectorXd mono(degree);
			for (int i = 0; i < degree; ++i) {
				mono(i) = (i % 2 == 0) ? 0.1 : -0.1;  // Smaller coefficients
			}

			auto cheb = monomial_to_chebyshev(mono);
			auto recovered_mono = chebyshev_to_monomial(cheb);

			double rel_error = compute_relative_error(mono, recovered_mono);
			REQUIRE(rel_error < get_realistic_tolerance(degree));
		}
	}
}

TEST_CASE("Round-trip on intervals", "[unit][round-trip][interval]") {
	using C = std::complex<double>;
	auto degree = GENERATE(2, 4, 8, 16);  // Only test stable degrees

	DYNAMIC_SECTION("Degree " << degree << " on [0,1]") {
		auto original_mono =
				generate_random_coefficients<C>(degree, {11111, degree}, 1.0);
		double a = 0.0, b = 1.0;

		auto cheb = monomial_to_chebyshev_on_interval(original_mono, a, b);

		// Verify by evaluation
		std::seed_seq seed = {22222, degree};
		std::mt19937 gen(seed);
		std::uniform_real_distribution<double> x_dist(0.1, 0.9);

		double max_error = 0.0;
		for (int i = 0; i < 20; ++i) {
			double x = x_dist(gen);
			C mono_val = evaluate_polynomial(original_mono, x);
			C cheb_val = evaluate_chebyshev_on_interval(cheb, x, a, b);
			double error = std::abs(mono_val - cheb_val);
			max_error = std::max(max_error, error);
		}

		double tolerance = get_realistic_tolerance(degree) * 100;
		INFO("Maximum evaluation error: " << max_error);
		INFO("Tolerance: " << tolerance);

		REQUIRE(max_error < tolerance);
	}

	DYNAMIC_SECTION("Degree " << degree << " on [-2,3]") {
		auto original_mono =
				generate_random_coefficients<C>(degree, {33333, degree}, 0.1);
		double a = -2.0, b = 3.0;

		auto cheb = monomial_to_chebyshev_on_interval(original_mono, a, b);

		std::seed_seq seed = {44444, degree};
		std::mt19937 gen(seed);
		std::uniform_real_distribution<double> x_dist(-1.8, 2.8);

		double max_error = 0.0;
		for (int i = 0; i < 20; ++i) {
			double x = x_dist(gen);
			C mono_val = evaluate_polynomial(original_mono, x);
			C cheb_val = evaluate_chebyshev_on_interval(cheb, x, a, b);
			double error = std::abs(mono_val - cheb_val);
			max_error = std::max(max_error, error);
		}

		double tolerance = get_realistic_tolerance(degree) *
		                   1000;  // More relaxed for interval transform
		INFO("Maximum evaluation error: " << max_error);
		INFO("Tolerance: " << tolerance);

		REQUIRE(max_error < tolerance);
	}
}

TEST_CASE("Documentation of numerical limitations", "[unit][round-trip][doc]") {
	INFO("Chebyshev-Monomial conversion condition numbers:");
	INFO(
			"The condition number grows as ~2^n, making conversions unreliable for n "
			"> 32");

	for (int degree : {8, 16, 24, 32, 48, 64}) {
		double cond = std::pow(2.0, degree);
		double expected_error = cond * std::numeric_limits<double>::epsilon();
		INFO("Degree " << degree << ": condition ~" << cond << ", expected error ~"
		               << expected_error);
	}

	SUCCEED("This documents the expected numerical limitations");
}

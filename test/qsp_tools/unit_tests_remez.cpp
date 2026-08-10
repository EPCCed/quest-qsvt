#include <spdlog/spdlog.h>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>

#include <fmt/format.h>
#include <range/v3/algorithm/sort.hpp>
#include <range/v3/view/enumerate.hpp>
#include <range/v3/view/linear_distribute.hpp>
#include <range/v3/view/transform.hpp>

#include "formatter.hpp"
#include "remez.hpp"

using namespace qsp_tools::remez;

static constexpr bool verbose_testing = true;

TEST_CASE("Remez Approximation - Simple Polynomial",
          "[unit][remez][polynomial]") {
	SECTION("Exact approximation of quadratic polynomial") {
		// f(x) = x^2 + 2x - 1
		if (verbose_testing) {
			spdlog::info("Exact polynomial test");
		}
		auto polynomial_func = []<typename Scalar>(Scalar x) -> Scalar {
			return x * x + 2.0 * x - 1.0;
		};

		// Approximate with degree 2 (should be exact)
		auto res = remez_approximation(polynomial_func, 2, -1.0, 1.0);
		if (verbose_testing) {
			bool const ok = static_cast<bool>(res);
			spdlog::info("Approximation: {}", ok);
		}

		REQUIRE(res);
		auto result = *res;

		REQUIRE_FALSE(result.critical_point_search_complete);
		REQUIRE_FALSE(result.converged);
		REQUIRE_THAT(result.error, Catch::Matchers::WithinAbs(0.0, 1e-12));
		REQUIRE(result.iterations < 10);  // Should converge very quickly

		// Verify at several points
		auto test_points = ranges::views::linear_distribute(-1.0, 1.0, 10);
		auto exact_vals =
				test_points | ranges::views::transform([&polynomial_func](double x) {
					return polynomial_func(x);
				});
		auto approx_vals =
				test_points | ranges::views::transform([&result](double x) {
					return evaluate_remez_result(result, x);
				});

		auto diffs = ranges::views::zip_with(
				[](double a, double b) { return std::abs(a - b); }, approx_vals,
				exact_vals);
		REQUIRE_THAT(diffs, Catch::Matchers::AllMatch(
														Catch::Matchers::WithinAbs(0.0, 1e-12)));
	}

	SECTION("Stationary zero regions fail closed with an engaged diagnostic") {
		auto const constant_func = []<typename Scalar>(Scalar) {
			return Scalar{1.0};
		};

		auto res = remez_approximation(constant_func, 0, -1.0, 1.0);

		REQUIRE(res);
		REQUIRE_FALSE(res->critical_point_search_complete);
		REQUIRE_FALSE(res->converged);
	}

	SECTION("Over-approximation of quadratic polynomial") {
		// f(x) = x^2 + 2x - 1 with degree 3 (one degree higher than needed)
		auto polynomial_func = []<typename Scalar>(Scalar x) {
			return Scalar{x * x + 2.0 * x - 1.0};
		};

		RemezParams<double> params;

		auto res = remez_approximation(polynomial_func, 3, -1.0, 1.0, params);
		REQUIRE(res);
		auto result = *res;

		REQUIRE_THAT(result.error, Catch::Matchers::WithinAbs(0.0, 1e-12));

		// The highest degree coefficient should be essentially zero
		REQUIRE(result.coefficients.size() == 4);
		// Note: We can't directly check coefficient values without converting from
		// Chebyshev to monomial But we can verify the function evaluation is still
		// correct

		auto test_points = ranges::views::linear_distribute(-1.0, 1.0, 10);
		auto exact_vals =
				test_points | ranges::views::transform([&polynomial_func](double x) {
					return polynomial_func(x);
				});
		auto approx_vals =
				test_points | ranges::views::transform([&result](double x) {
					return evaluate_remez_result(result, x);
				});

		auto diffs = ranges::views::zip_with(
				[](double a, double b) { return std::abs(a - b); }, approx_vals,
				exact_vals);
		REQUIRE_THAT(diffs, Catch::Matchers::AllMatch(
														Catch::Matchers::WithinAbs(0.0, 1e-12)));
	}

	SECTION("Iteration exhaustion returns an explicit non-converged result") {
		auto exp_func = []<typename Scalar>(Scalar x) -> Scalar { return exp(x); };

		RemezParams<double> params;
		params.max_iterations = 2;

		auto res = remez_approximation(exp_func, 5, -1.0, 1.0, params);

		REQUIRE(res);
		REQUIRE_FALSE(res->converged);
		REQUIRE(res->iterations == params.max_iterations);
	}

	SECTION(
			"Interval arithmetic failures abort instead of falling back to "
			"endpoints") {
		auto interval_failure_func =
				[]<typename Scalar>(Scalar const& x) -> Scalar {
			if constexpr (qsp_tools::autodiff_expr<Scalar>) {
				using interval = qsp_tools::critical_point::interval_t<double>;
				return x * Scalar{interval::empty()};
			} else {
				return x * x;
			}
		};

		RemezParams<double> params;
		params.max_iterations = 3;
		params.critical_point_failure_policy = CriticalPointFailurePolicy::Abort;

		auto res = remez_approximation(interval_failure_func, 1, -1.0, 1.0, params);

		REQUIRE_FALSE(res);
	}
}

TEST_CASE("Remez Approximation - Transcendental Function on [-1,1]",
          "[unit][remez][transcendental]") {
	SECTION("Exponential function approximation") {
		// f(x) = exp(x) on [-1, 1]

		auto exp_func = []<typename Scalar>(Scalar x) -> Scalar { return exp(x); };

		RemezParams<double> params;

		// Degree 5 approximation
		auto res = remez_approximation(exp_func, 5, -1.0, 1.0, params);
		REQUIRE(res);
		auto result = *res;

		// Verify approximation at several points
		SECTION("Point evaluations") {
			struct TestPoint {
				double x;
				double expected;
			};

			TestPoint test_points[] = {
					{-0.5, std::exp(-0.5)}, {0.0, 1.0}, {0.5, std::exp(0.5)}};

			for (auto const& pt : test_points) {
				auto approx_val = evaluate_remez_result(result, pt.x);
				REQUIRE_THAT(approx_val, Catch::Matchers::WithinRel(pt.expected, 1e-3));
			}
		}
	}

	SECTION("Sine function approximation") {
		// f(x) = sin(x) on [-1, 1]
		auto sin_func = []<typename Scalar>(Scalar x) -> Scalar { return sin(x); };

		RemezParams<double> params;

		// Degree 7 approximation (sin is odd, so even coefficients should be ~0)
		auto res = remez_approximation(sin_func, 7, -1.0, 1.0, params);
		REQUIRE(res);
		auto result = *res;

		REQUIRE_THAT(result.error,
		             Catch::Matchers::WithinAbs(
										 0.0, 1e-6));  // Should be very accurate for degree 7

		// Check that it's an odd function
		double test_x[] = {0.3, 0.6, 0.9};
		for (double x : test_x) {
			auto pos_val = evaluate_remez_result(result, x);
			auto neg_val = evaluate_remez_result(result, -x);
			REQUIRE_THAT(pos_val, Catch::Matchers::WithinAbs(-neg_val, 1e-6));
		}
	}
}

TEST_CASE("Remez Approximation - Arbitrary Interval [a,b]",
          "[unit][remez][interval]") {
	SECTION("Cosine function on [0, π]") {
		// f(x) = cos(x) on [0, π]
		auto cos_func = []<typename Scalar>(Scalar x) -> Scalar { return cos(x); };

		RemezParams<double> params;
		params.verbose = true;

		// Degree 6 approximation
		auto res = remez_approximation(cos_func, 16, 0.0, std::numbers::pi, params);
		REQUIRE(res);
		auto result = *res;

		REQUIRE(result.domain.lower() == 0.0);
		REQUIRE(result.domain.upper() == std::numbers::pi);

		if (verbose_testing) {
			spdlog::info("Cosine error: {}", result.error);
		}

		// Check accuracy at points within [0, 2]
		SECTION("Interior point evaluations") {
			struct TestPoint {
				double x;
				double expected;
			};

			static std::array const test_points = {TestPoint{0.5, std::cos(0.5)},
			                                       TestPoint{1.0, std::cos(1.0)},
			                                       TestPoint{1.5, std::cos(1.5)}};

			for (auto const& pt : test_points) {
				auto approx_val = evaluate_remez_result(result, pt.x);
				REQUIRE_THAT(approx_val, Catch::Matchers::WithinRel(pt.expected, 1e-4));
			}
		}

		// Verify endpoints
		SECTION("Endpoint evaluations") {
			auto val_0 = evaluate_remez_result(result, 0.0);
			auto val_2 = evaluate_remez_result(result, std::numbers::pi);

			REQUIRE_THAT(val_0, Catch::Matchers::WithinAbs(1.0, result.error * 2));
			REQUIRE_THAT(val_2, Catch::Matchers::WithinAbs(std::cos(std::numbers::pi),
			                                               result.error * 2));
		}
	}

	SECTION("Logarithm on [1, 3]") {
		// f(x) = log(x) on [1, 3]
		auto log_func = []<typename Scalar>(Scalar x) -> Scalar { return log(x); };

		RemezParams<double> params;

		auto res = remez_approximation(log_func, 8, 1.0, 3.0, params);
		REQUIRE(res);
		auto result = *res;

		// Check at x = 2 (middle of interval)
		auto approx_val = evaluate_remez_result(result, 2.0);
		REQUIRE_THAT(approx_val, Catch::Matchers::WithinAbs(std::log(2.0), 1e-6));
	}

	SECTION(
			"Logarithm fallback scan completes when critical search hits work "
			"budget") {
		auto log_func = []<typename Scalar>(Scalar x) -> Scalar { return log(x); };

		RemezParams<double> params;
		params.max_iterations = 20;
		auto config =
				qsp_tools::critical_point::RootIsolationConfig<double>::create(
						{.max_work_items = 0, .max_queue_size = 8});
		REQUIRE(config);
		params.finder_config = *config;

		auto res = remez_approximation(log_func, 8, 1.0, 3.0, params);
		REQUIRE(res);
		auto result = *res;

		REQUIRE_FALSE(result.critical_point_search_complete);
		REQUIRE_FALSE(result.critical_point_error);
		REQUIRE_FALSE(result.converged);

		for (double const x : {1.25, 2.0, 2.75}) {
			auto approx_val = evaluate_remez_result(result, x);
			REQUIRE_THAT(approx_val, Catch::Matchers::WithinAbs(std::log(x), 1e-4));
		}

		params.critical_point_failure_policy = CriticalPointFailurePolicy::Abort;
		REQUIRE_FALSE(remez_approximation(log_func, 8, 1.0, 3.0, params));
	}
}

TEST_CASE("Remez Approximation - Edge Cases", "[.][unit][remez][edge]") {
	SECTION("Constant function") {
		auto const_func = []<typename Scalar>(Scalar) -> Scalar { return 42.0; };

		auto res = remez_approximation(const_func, 0, -1.0, 1.0);
		REQUIRE(res);
		auto result = *res;

		REQUIRE_THAT(result.error, Catch::Matchers::WithinAbs(0.0, 1e-12));
		REQUIRE(result.coefficients.size() == 1);

		auto val = evaluate_remez_result(result, 0.0);
		REQUIRE_THAT(val, Catch::Matchers::WithinAbs(42.0, 1e-12));
	}

	SECTION("High degree approximation") {
		// Test that the algorithm can handle higher degrees
		auto func = []<typename Scalar>(Scalar x) -> Scalar {
			return 1.0 / (1.0 + 25.0 * x * x);  // Runge function
		};

		RemezParams<double> params;
		params.tolerance = 1e-10;
		params.max_iterations = 1000;
		params.verbose = true;

		auto res = remez_approximation(func, 64, -1.0, 1.0, params);
		REQUIRE(res);
		auto result = *res;
		// The Runge function is notoriously difficult to approximate with
		// polynomials but Chebyshev basis should handle it reasonably well
		REQUIRE(result.error < 0.1);
	}
}

#include <Eigen/Core>
#include <fmt/format.h>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <chrono>
#include <concepts>
#include <iostream>
#include <numbers>
#include <string>
#include <vector>

import quest.test.qsp.critical;

using namespace qsp_tools;
using namespace qsp_tools::critical_point;
using namespace Catch::Matchers;
using namespace test::qsp::critical;

TEST_CASE("IntervalNewtonSolver - Quadatic", "[unit][interval_newton]") {
	using T = double;

	SECTION("Critical Points") {
		auto f = []<typename scalar>(scalar x) -> scalar {
			return x * x + 2.0 * x - 1.0;
		};

		auto finder = make_critical_point_finder<T>(f);
		auto points_res = finder.find_critical_points({-3, 1});
		REQUIRE(points_res);
		auto points = *points_res;
		REQUIRE_THAT(points[0].location.lower(), WithinRel(-1.0));
		REQUIRE_THAT(points[0].location.upper(), WithinRel(-1.0));
	}
}

TEST_CASE("IntervalNewtonSolver - Basic Construction",
          "[unit][interval_newton][construction]") {
	using T = double;

	SECTION("Default configuration") {
		auto f = [](auto x) { return x * x - 2.0; };  // x² - 2 = 0
		auto df = [](auto x) { return 2.0 * x; };     // 2x

		auto solver = make_interval_newton_solver<T>(f, df);
		// Should construct without throwing
		REQUIRE(true);  // Constructor succeeded
	}

	SECTION("Custom configuration") {
		auto f = [](auto x) { return x * x - 2.0; };
		auto df = [](auto x) { return 2.0 * x; };

		NewtonConfig<T> config{.tolerance = T{1e-14},
		                       .min_contraction = T{0.8},
		                       .max_iterations = 500,
		                       .max_bisections = 30,
		                       .verify_uniqueness = false,
		                       .verbose_output = true};

		auto solver = make_interval_newton_solver<T>(f, df, config);
		REQUIRE(true);  // Constructor succeeded with custom config
	}

	SECTION("Global work budget aborts non-converging searches") {
		auto f = []<typename Scalar>(Scalar x) -> Scalar { return x; };
		auto df = [](interval_t<T> const&) -> interval_t<T> {
			return interval_t<T>{T{-1.0}, T{1.0}};
		};

		NewtonConfig<T> config;
		config.max_work_items = 1;
		config.max_queue_size = 8;

		auto solver = make_interval_newton_solver<T>(f, df, config);
		auto roots = solver.find_all_roots(interval_t<T>{T{-1.0}, T{1.0}});

		REQUIRE_FALSE(roots);
		REQUIRE(roots.error() == CriticalPointError::MaxIterationsExceeded);
	}
}

TEST_CASE("IntervalNewtonSolver - Newton Operator",
          "[unit][interval_newton][newton_operator]") {
	using T = double;

	auto f = [](auto x) { return x * x - 2.0; };  // x² - 2 = 0
	auto df = [](auto x) { return 2.0 * x; };     // 2x

	auto solver = make_interval_newton_solver<T>(f, df);

	SECTION("Valid Newton step") {
		interval_t<T> X{T{1.0}, T{2.0}};
		T midpoint = T{1.5};

		auto result = solver.newton_operator(X, midpoint);

		REQUIRE(result.has_value());
		REQUIRE(result->result != NewtonResult::EmptyIntersection);
		REQUIRE(result->contraction_ratio > T{0});
		REQUIRE(result->contraction_ratio <= T{1});
	}

	SECTION("Derivative contains zero but function excludes zero") {
		interval_t<T> X{T{-1.0}, T{1.0}};  // Contains zero
		T midpoint = T{0.0};

		auto result = solver.newton_operator(X, midpoint);

		REQUIRE(result.has_value());
		REQUIRE(result->result == NewtonResult::EmptyIntersection);
	}

	SECTION("Derivative contains zero and function may contain a root") {
		auto cubic = [](auto x) { return x * x * x; };
		auto cubic_derivative = [](auto x) { return 3.0 * x * x; };
		auto cubic_solver = make_interval_newton_solver<T>(cubic, cubic_derivative);

		interval_t<T> X{T{-1.0}, T{1.0}};
		T midpoint = T{0.0};

		auto result = cubic_solver.newton_operator(X, midpoint);

		REQUIRE(!result.has_value());
		REQUIRE(result.error() == CriticalPointError::DerivativeUndefined);
	}

	SECTION("Convergence detection") {
		NewtonConfig<T> config{.tolerance = T{1e-10}};
		auto tight_solver = make_interval_newton_solver<T>(f, df, config);

		interval_t<T> X{T{1.414}, T{1.415}};  // Very close to √2
		T midpoint = T{1.4145};

		auto result = tight_solver.newton_operator(X, midpoint);

		REQUIRE(result.has_value());
		// Should either converge or make progress
		REQUIRE((result->result == NewtonResult::Converged ||
		         result->result == NewtonResult::Progress));
	}
}

TEST_CASE("IntervalNewtonSolver - Simple Polynomial Roots",
          "[unit][interval_newton][polynomial]") {
	using T = double;

	SECTION("Critical-point intervals use the project interval type") {
		STATIC_REQUIRE(std::same_as<interval_t<T>, quest_qsvt::intervals::interval<T>>);
		STATIC_REQUIRE(std::same_as<scalar_value_t<interval_t<T>>, T>);
		STATIC_REQUIRE(std::same_as<scalar_value_t<interval_dual<T>>, T>);
		STATIC_REQUIRE(
				qsp_tools::critical_point::detail::interval_derivative_argument<T>);
		STATIC_REQUIRE(qsp_tools::critical_point::detail::
				               interval_derivative_argument<interval_t<T>>);

		STATIC_REQUIRE(autodiff_expr<interval_dual<T>>);
		STATIC_REQUIRE(std::same_as<scalar_value_t<interval_dual<T>>, T>);
	}

	SECTION("Automatic Differentiation") {
		using scalar_t = interval_t<T>;
		auto f = []<typename T>(T const& x) -> T { return T{sin(2.0 * x)}; };
		scalar_t x = {-2 * std::numbers::pi, 2 * std::numbers::pi};
		auto [df, d2f] = make_interval_derivatives(f);

		scalar_t analytical_val = {-4.0, 4.0};
		scalar_t test_val = d2f(x);
		REQUIRE_THAT(test_val, EqualsInterval(analytical_val));

		auto const scalar_derivative = df(T{0.25});
		STATIC_REQUIRE(std::same_as<decltype(scalar_derivative), interval_t<T> const>);
			REQUIRE_FALSE(scalar_derivative.is_empty());
		}

		SECTION("Automatic differentiation supports production endpoint types") {
			auto quadratic = []<typename Scalar>(Scalar const& x) -> Scalar {
				return x * x + Scalar{2} * x;
			};
			auto [df, d2f] = make_interval_derivatives(quadratic);

			auto const float_derivative = df(0.5F);
			STATIC_REQUIRE(std::same_as<decltype(float_derivative), interval_t<float> const>);
			REQUIRE_FALSE(float_derivative.is_empty());
			REQUIRE(float_derivative.contains(3.0F));

			auto const long_double_second_derivative = d2f(0.5L);
			STATIC_REQUIRE(
					std::same_as<decltype(long_double_second_derivative),
					             interval_t<long double> const>);
			REQUIRE_FALSE(long_double_second_derivative.is_empty());
			REQUIRE(long_double_second_derivative.contains(2.0L));

			STATIC_REQUIRE(std::same_as<scalar_value_t<adapted_endpoint_scalar>, T>);
			STATIC_REQUIRE(qsp_tools::critical_point::detail::
					               interval_derivative_argument<adapted_endpoint_scalar>);
			auto const adapted_derivative = df(adapted_endpoint_scalar{0.5});
			STATIC_REQUIRE(std::same_as<decltype(adapted_derivative), interval_t<T> const>);
			REQUIRE_FALSE(adapted_derivative.is_empty());
			REQUIRE(adapted_derivative.contains(3.0));
		}

		SECTION("Automatic differentiation preserves zero interval residuals") {
			auto direct_error = []<typename Scalar>(Scalar x) -> Scalar {
				auto const residual = x * x + 2.0 * x - 1.0;
				return residual - residual;
			};
			auto [df, d2f] = make_interval_derivatives(direct_error);

			auto const scalar_derivative = df(T{0.0});
			auto const interval_derivative = df(interval_t<T>{T{-1.0}, T{1.0}});
			auto const interval_second_derivative = d2f(interval_t<T>{T{-1.0}, T{1.0}});

			REQUIRE_FALSE(scalar_derivative.is_empty());
			REQUIRE_FALSE(interval_derivative.is_empty());
			REQUIRE_FALSE(interval_second_derivative.is_empty());
			REQUIRE(qi::zero_in(scalar_derivative));
			REQUIRE(qi::zero_in(interval_derivative));
			REQUIRE(qi::zero_in(interval_second_derivative));

			Eigen::VectorX<T> exact_chebyshev(3);
			exact_chebyshev << T{-0.5}, T{2.0}, T{0.5};
			auto chebyshev_error =
					[exact_chebyshev]<typename Scalar>(Scalar x) -> Scalar {
				return x * x + 2.0 * x - 1.0 -
				       chebyshev::evaluate_chebyshev(exact_chebyshev, x);
			};
			auto [cheb_df, cheb_d2f] = make_interval_derivatives(chebyshev_error);

			auto const cheb_interval_derivative =
					cheb_df(interval_t<T>{T{-1.0}, T{1.0}});
			auto const cheb_second_derivative =
					cheb_d2f(interval_t<T>{T{-1.0}, T{1.0}});

			REQUIRE_FALSE(cheb_interval_derivative.is_empty());
			REQUIRE_FALSE(cheb_second_derivative.is_empty());
			REQUIRE(qi::zero_in(cheb_interval_derivative));
			REQUIRE(qi::zero_in(cheb_second_derivative));
		}

		SECTION("Quadratic: x² - 2 = 0") {
			auto f = [](auto x) { return x * x - 2.0; };
			auto df = [](auto x) { return 2.0 * x; };

		auto solver = make_interval_newton_solver<T>(f, df);

		// Find positive root √2 ≈ 1.414213562373095
		interval_t<T> search_domain{T{1.0}, T{2.0}};
		auto roots = require_roots(solver, search_domain);

		REQUIRE(roots.size() == 1);
		REQUIRE(contains_root(roots[0].interval, T{1.414213562373095}));
		REQUIRE(roots[0].width < T{1e-10});
	}

	SECTION("Cubic with multiple roots: (x-1)(x-2)(x-3) = x³-6x²+11x-6") {
		auto f = [](auto x) { return x * ((x - 6.0) * x + 11.0) - 6.0; };
		auto df = [](auto x) { return 3.0 * x * x - 12.0 * x + 11.0; };

		auto solver = make_interval_newton_solver<T>(f, df);

		interval_t<T> search_domain{T{0.0}, T{4.0}};
		auto roots = require_roots(solver, search_domain);

		REQUIRE(roots.size() == 3);

		// Check that we found roots near 1, 2, 3
		std::vector<T> expected_roots = {T{1.0}, T{2.0}, T{3.0}};
		for (auto const& expected : expected_roots) {
			bool found = false;
			for (auto const& root : roots) {
				if (contains_root(root.interval, expected, T{1e-8})) {
					found = true;
					break;
				}
			}
			REQUIRE(found);
		}
	}

	SECTION("Quartic with double root: (x-1)²(x+1)(x-2) = x⁴-3x³+x²+3x-2") {
		auto f = [](auto x) {
			return x * x * x * x - 3.0 * x * x * x + x * x + 3.0 * x - 2.0;
		};
		auto df = [](auto x) {
			return 4.0 * x * x * x - 9.0 * x * x + 2.0 * x + 3.0;
		};

		auto solver = make_interval_newton_solver<T>(f, df);

		interval_t<T> search_domain{T{-2.0}, T{3.0}};
		auto roots = require_roots(solver, search_domain);

		if constexpr (verbose_testing) {
			for (auto& root : roots) {
				std::cout << fmt::format("{}\n", root.interval);
			}
		}

		// Should find roots at -1, 1 (double), and 2
		// Interval Newton might find the double root as one interval
		REQUIRE(roots.size() >= 2);
		REQUIRE(roots.size() <= 3);
	}
}

TEST_CASE("IntervalNewtonSolver - Error Handling",
          "[unit][interval_newton][error_handling]") {
	using T = double;

	SECTION("Function with derivative that can be zero") {
		auto f = [](auto x) { return x * x * x; };     // x³
		auto df = [](auto x) { return 3.0 * x * x; };  // 3x² (zero at x=0)

		auto solver = make_interval_newton_solver<T>(f, df);

		// Search domain that includes zero
		interval_t<T> search_domain{T{-1.0}, T{1.0}};
		auto roots = require_roots(solver, search_domain);

		// Should still find the root at x=0, possibly through bisection
		REQUIRE(roots.size() >= 1);
		bool found_zero = false;
		for (auto const& root : roots) {
			if (contains_root(root.interval, T{0.0}, T{1e-8})) {
				found_zero = true;
				break;
			}
		}
		REQUIRE(found_zero);
	}

	SECTION("Invalid domain handling") {
		auto f = [](auto x) { return x * x - 1.0; };
		auto df = [](auto x) { return 2.0 * x; };

		auto solver = make_interval_newton_solver<T>(f, df);

		interval_t<T> empty_domain{T{2.0}, T{1.0}};
		REQUIRE(empty_domain.is_empty());

		auto roots = require_roots(solver, empty_domain);
		REQUIRE(roots.empty());
	}

	SECTION("Identically zero function returns the non-isolated root interval once") {
		auto f = []<typename scalar>(scalar const&) { return scalar{0.0}; };
		auto df = []<typename scalar>(scalar const&) { return scalar{0.0}; };

		NewtonConfig<T> config{.max_bisections = 8};
		auto solver = make_interval_newton_solver<T>(f, df, config);

		interval_t<T> search_domain{T{-1.0}, T{1.0}};
		auto roots = require_roots(solver, search_domain);

		REQUIRE(roots.size() == 1);
		REQUIRE(qi::lower(roots[0].interval) == qi::lower(search_domain));
		REQUIRE(qi::upper(roots[0].interval) == qi::upper(search_domain));
	}

	SECTION("Critical-point classification rejects empty second-derivative images") {
		auto first_derivative = []<typename scalar>(scalar x) { return x; };
		auto empty_second_derivative = [](interval_t<T> const&) {
			return interval_t<T>::empty();
		};

		NewtonConfig<T> config{.tolerance = T{1e-6}, .verify_uniqueness = false};
		auto finder = make_critical_point_finder<T>(
				first_derivative, empty_second_derivative, config);

		auto result = finder.find_critical_points(interval_t<T>{T{-1e-8}, T{1e-8}});

		REQUIRE_FALSE(result);
		REQUIRE(result.error() == CriticalPointError::IntervalArithmeticFailure);
	}

	SECTION("Root isolation preserves interval arithmetic failures") {
		auto f = [](auto x) { return x; };
		auto empty_derivative = [](auto const&) { return interval_t<T>::empty(); };
		auto solver = make_interval_newton_solver<T>(f, empty_derivative);

		auto roots = solver.find_all_roots(interval_t<T>{T{-1.0}, T{1.0}});

		REQUIRE_FALSE(roots);
		REQUIRE(roots.error() == CriticalPointError::IntervalArithmeticFailure);
	}

	SECTION("Root verification preserves empty interval images") {
		auto f = []<typename Scalar>(Scalar const& x) {
			if constexpr (quest_qsvt::intervals::is_interval_v<Scalar>) {
				return interval_t<T>::empty();
			} else {
				return x;
			}
		};
		auto derivative = [](auto const&) { return interval_t<T>{T{1.0}, T{1.0}}; };

		NewtonConfig<T> config{.tolerance = T{1.0}};
		auto solver = make_interval_newton_solver<T>(f, derivative, config);

		auto roots = solver.find_all_roots(interval_t<T>{T{-0.1}, T{0.1}});

		REQUIRE_FALSE(roots);
		REQUIRE(roots.error() == CriticalPointError::IntervalArithmeticFailure);
	}

	SECTION("Converged root checks preserve empty refined images") {
		auto f = []<typename Scalar>(Scalar const& x) {
			if constexpr (quest_qsvt::intervals::is_interval_v<Scalar>) {
				return qi::width(x) == T{} ? interval_t<T>::empty() : x;
			} else {
				return x;
			}
		};
		auto derivative = [](auto const&) { return interval_t<T>{T{1.0}, T{1.0}}; };
		auto solver = make_interval_newton_solver<T>(f, derivative);

		auto roots = solver.find_all_roots(interval_t<T>{T{-1.0}, T{1.0}});

		REQUIRE_FALSE(roots);
		REQUIRE(roots.error() == CriticalPointError::IntervalArithmeticFailure);
	}

	SECTION("Maximum iterations exceeded") {
		auto f = [](auto x) { return x * x - 2.0; };
		auto df = [](auto x) { return 2.0 * x; };

		NewtonConfig<T> config{
				.tolerance = T{1e-20},  // Very tight tolerance
				.max_iterations = 5     // Very few iterations
		};

		auto solver = make_interval_newton_solver<T>(f, df, config);

		interval_t<T> search_domain{T{1.0}, T{2.0}};
		auto roots = require_roots(solver, search_domain);

		// Should terminate due to iteration limit, may or may not find roots
		// This is acceptable behavior
		REQUIRE(true);  // Test passed if no crash/hang
	}
}

TEST_CASE("IntervalNewtonSolver - Convergence Properties",
          "[unit][interval_newton][convergence]") {
	using T = double;

	SECTION("Quadratic convergence rate") {
		auto f = [](auto x) { return x * x - 2.0; };
		auto df = [](auto x) { return 2.0 * x; };

		auto solver = make_interval_newton_solver<T>(f, df);

		interval_t<T> search_domain{T{1.0}, T{2.0}};

		// Collect solutions with iteration counts
		std::vector<Solution<T>> all_solutions;
		auto solutions = solver.solve(search_domain);
		REQUIRE(solutions);
		for (auto solution : *solutions) {
			all_solutions.push_back(solution);
		}

		REQUIRE(!all_solutions.empty());

		// Most solutions should converge in reasonable number of iterations
		for (auto const& sol : all_solutions) {
			REQUIRE(sol.iterations < 50);  // Should converge quickly
		}
	}

	SECTION("Tolerance sensitivity") {
		auto f = [](auto x) { return x * x - 2.0; };
		auto df = [](auto x) { return 2.0 * x; };

		auto tolerances = GENERATE(T{1e-6}, T{1e-10}, T{1e-14});

		NewtonConfig<T> config{.tolerance = tolerances};
		auto solver = make_interval_newton_solver<T>(f, df, config);

		interval_t<T> search_domain{T{1.0}, T{2.0}};
		auto roots = require_roots(solver, search_domain);

		REQUIRE(roots.size() == 1);
		REQUIRE(roots[0].width <= tolerances * 10);  // Within expected tolerance
	}
}

TEST_CASE("IntervalNewtonSolver - Edge Cases",
          "[unit][interval_newton][edge_cases]") {
	using T = double;

	SECTION("Function with very close roots") {
		// f(x) = (x - 1.0001)(x - 0.9999) = x² - 2x + 0.99999999
		auto f = [](auto x) { return x * x - 2.0 * x + T{0.99999999}; };
		auto df = [](auto x) { return 2.0 * x - 2.0; };

		NewtonConfig<T> config{.tolerance = T{1e-12}};
		auto solver = make_interval_newton_solver<T>(f, df, config);

		interval_t<T> search_domain{T{0.5}, T{1.5}};
		auto roots = require_roots(solver, search_domain);

		if constexpr (verbose_testing) {
			for (auto& root : roots) {
				std::cout << fmt::format("{}\n", root.interval);
			}
		}

		// Should find both roots or one interval containing both
		REQUIRE(!roots.empty());
		REQUIRE(roots.size() <= 2);
	}
}

TEST_CASE("IntervalNewtonSolver - Configuration Options",
          "[unit][interval_newton][config]") {
	using T = double;

	auto f = [](auto x) { return x * x - 2.0; };
	auto df = [](auto x) { return 2.0 * x; };

	SECTION("Uniqueness verification disabled") {
		NewtonConfig<T> config{.verify_uniqueness = false};
		auto solver = make_interval_newton_solver<T>(f, df, config);

		interval_t<T> search_domain{T{1.0}, T{2.0}};
		auto roots = require_roots(solver, search_domain);

		REQUIRE(!roots.empty());
	}

	SECTION("Verbose output enabled") {
		NewtonConfig<T> config{.verbose_output = true};
		auto solver = make_interval_newton_solver<T>(f, df, config);

		interval_t<T> search_domain{T{1.0}, T{2.0}};
		auto roots = require_roots(solver, search_domain);

		REQUIRE(!roots.empty());
		// Verbose output should not affect correctness
	}

	SECTION("Custom contraction factor") {
		NewtonConfig<T> config{.min_contraction = T{0.5}};  // More aggressive
		auto solver = make_interval_newton_solver<T>(f, df, config);

		interval_t<T> search_domain{T{1.0}, T{2.0}};
		auto roots = require_roots(solver, search_domain);

		REQUIRE(!roots.empty());
	}
}

TEST_CASE("IntervalNewtonSolver - Performance Characteristics",
          "[interval_newton][performance][!benchmark]") {
	using T = double;

	SECTION("Large search domain performance") {
		auto f = [](auto x) { return x * x - 100.0; };  // x² - 100 = 0
		auto df = [](auto x) { return 2.0 * x; };

		auto solver = make_interval_newton_solver<T>(f, df);

		interval_t<T> large_domain{T{-20.0}, T{20.0}};

		auto start = std::chrono::high_resolution_clock::now();
		auto roots = require_roots(solver, large_domain);
		auto end = std::chrono::high_resolution_clock::now();

		auto duration =
				std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

		REQUIRE(roots.size() == 2);        // ±10
		REQUIRE(duration.count() < 1000);  // Should complete within 1 second
	}
}

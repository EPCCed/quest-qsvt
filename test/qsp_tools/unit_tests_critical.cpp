#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <iostream>

#include <boost/numeric/interval.hpp>
#include <boost/numeric/interval/io.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>

#include <fmt/format.h>
#include <catch2/matchers/catch_matchers_templated.hpp>
#include <cmath>
#include <numbers>
#include <range/v3/all.hpp>
#include <type_traits>

import qsp.tools;
import utils;

using namespace qsp_tools;
using namespace qsp_tools::critical_point;
using namespace Catch::Matchers;

static constexpr bool verbose_testing = false;

namespace {
// Helper functions for testing
template <floating_point T>
constexpr T tolerance = T{1e-12};

template <floating_point T>
class EqualsIntervalMatcher final : public Catch::Matchers::MatcherGenericBase {
 private:
	interval_t<T> range_;
	T tolerance_;

 public:
	explicit EqualsIntervalMatcher(interval_t<T> const& range,
	                               T tol = tolerance<T>)
			: range_{range}, tolerance_{tol} {}

	template <floating_point U>
		requires requires(T a, U b) {
			{ b } -> std::convertible_to<T>;
		}
	auto match(interval_t<U> const& other) const -> bool {
		auto lower_matcher = Catch::Matchers::WithinRel(range_.lower(), tolerance_);
		auto upper_matcher = Catch::Matchers::WithinRel(range_.upper(), tolerance_);

		return lower_matcher.match(other.lower()) &&
		       upper_matcher.match(other.upper());
	}
	std::string describe() const override {
		return std::format("interval matches within tolerance {}", tolerance_);
	}
};

template <floating_point T>
auto EqualsInterval(interval_t<T> const& range, T tol = tolerance<T>)
		-> EqualsIntervalMatcher<T> {
	return EqualsIntervalMatcher<T>{range, tol};
}

template <floating_point T>
bool contains_root(interval_t<T> const& interval,
                   T expected_root,
                   T tol = tolerance<T>) {
	return bn::lower(interval) <= expected_root + tol &&
	       expected_root - tol <= bn::upper(interval);
}

// Helper functions for critical point testing
template <floating_point T>
bool contains_critical_point(
		std::vector<CriticalPoint<T>> const& critical_points,
		T expected_location,
		CriticalPointType expected_type,
		T tol = tolerance<T>) {
	return ranges::any_of(critical_points, [=](auto const& cp) {
		return std::abs(cp.location - expected_location) < tol &&
		       cp.type == expected_type;
	});
}

template <floating_point T>
auto sort_critical_points(std::vector<CriticalPoint<T>> critical_points) {
	ranges::sort(critical_points, [](auto const& a, auto const& b) {
		return a.location < b.location;
	});
	return critical_points;
}

template <floating_point T>
class CriticalPointMatcher final : public Catch::Matchers::MatcherGenericBase {
 private:
	interval_t<T> expected_location_;
	CriticalPointType expected_type_;
	T tolerance_;

 public:
	CriticalPointMatcher(T location, CriticalPointType type, T tol = tolerance<T>)
			: expected_location_{location}, expected_type_{type}, tolerance_{tol} {}

	template <floating_point U>
	auto match(CriticalPoint<U> const& cp) const -> bool {
		return std::abs(cp.location.lower() - expected_location_.lower()) <
		           tolerance_ &&
		       std::abs(cp.location.upper() - expected_location_.upper()) <
		           tolerance_ &&
		       cp.type == expected_type_;
	}

	std::string describe() const override {
		return fmt::format("critical point with type {} within tolerance {}",
		                   expected_type_, tolerance_);
	}
};

template <floating_point T>
auto IsCriticalPoint(T location, CriticalPointType type, T tol = tolerance<T>) {
	return CriticalPointMatcher<T>{location, type, tol};
}
}  // namespace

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

	SECTION("Derivative contains zero") {
		interval_t<T> X{T{-1.0}, T{1.0}};  // Contains zero
		T midpoint = T{0.0};

		auto result = solver.newton_operator(X, midpoint);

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

	SECTION("Automatic Differentiation") {
		using scalar_t = interval_t<T>;
		auto f = []<typename T>(T const& x) -> T { return T{sin(2.0 * x)}; };
		scalar_t x = {-2 * std::numbers::pi, 2 * std::numbers::pi};
		auto [df, d2f] = make_interval_derivatives(f);

		scalar_t analytical_val = {-4.0, 4.0};
		scalar_t test_val = d2f(x);
		REQUIRE_THAT(test_val, EqualsInterval(analytical_val));
	}

	SECTION("Quadratic: x² - 2 = 0") {
		auto f = [](auto x) { return x * x - 2.0; };
		auto df = [](auto x) { return 2.0 * x; };

		auto solver = make_interval_newton_solver<T>(f, df);

		// Find positive root √2 ≈ 1.414213562373095
		interval_t<T> search_domain{T{1.0}, T{2.0}};
		auto roots = solver.find_all_roots(search_domain);

		REQUIRE(roots.size() == 1);
		REQUIRE(contains_root(roots[0].interval, T{1.414213562373095}));
		REQUIRE(roots[0].width < T{1e-10});
	}

	SECTION("Cubic with multiple roots: (x-1)(x-2)(x-3) = x³-6x²+11x-6") {
		auto f = [](auto x) { return x * ((x - 6.0) * x + 11.0) - 6.0; };
		auto df = [](auto x) { return 3.0 * x * x - 12.0 * x + 11.0; };

		auto solver = make_interval_newton_solver<T>(f, df);

		interval_t<T> search_domain{T{0.0}, T{4.0}};
		auto roots = solver.find_all_roots(search_domain);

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
		auto roots = solver.find_all_roots(search_domain);

		if constexpr (verbose_testing) {
			for (auto& root : roots) {
				std::cout << root.interval << "\n";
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
		auto roots = solver.find_all_roots(search_domain);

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

		REQUIRE_THROWS([&]() {
			// Empty search domain
			interval_t<T> empty_domain{T{2.0}, T{1.0}};  // Invalid: lower > upper

			// This should either throw or handle gracefully
			// Boost intervals might throw on construction

			auto roots = solver.find_all_roots(empty_domain);
		}());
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
		auto roots = solver.find_all_roots(search_domain);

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
		for (auto solution : solver.solve(search_domain)) {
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
		auto roots = solver.find_all_roots(search_domain);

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
		auto roots = solver.find_all_roots(search_domain);

		if constexpr (verbose_testing) {
			for (auto& root : roots) {
				std::cout << root.interval << "\n";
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
		auto roots = solver.find_all_roots(search_domain);

		REQUIRE(!roots.empty());
	}

	SECTION("Verbose output enabled") {
		NewtonConfig<T> config{.verbose_output = true};
		auto solver = make_interval_newton_solver<T>(f, df, config);

		interval_t<T> search_domain{T{1.0}, T{2.0}};
		auto roots = solver.find_all_roots(search_domain);

		REQUIRE(!roots.empty());
		// Verbose output should not affect correctness
	}

	SECTION("Custom contraction factor") {
		NewtonConfig<T> config{.min_contraction = T{0.5}};  // More aggressive
		auto solver = make_interval_newton_solver<T>(f, df, config);

		interval_t<T> search_domain{T{1.0}, T{2.0}};
		auto roots = solver.find_all_roots(search_domain);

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
		auto roots = solver.find_all_roots(large_domain);
		auto end = std::chrono::high_resolution_clock::now();

		auto duration =
				std::chrono::duration_cast<std::chrono::milliseconds>(end - start);

		REQUIRE(roots.size() == 2);        // ±10
		REQUIRE(duration.count() < 1000);  // Should complete within 1 second
	}
}

TEST_CASE("CriticalPointFinder - Simple Polynomial Functions",
          "[unit][critical_point][polynomial]") {
	using T = double;

	SECTION("Quadratic function - single minimum") {
		// f(x) = x² - 4x + 3 = (x-2)² - 1
		// f'(x) = 2x - 4, critical point at x = 2
		// f''(x) = 2 > 0, so minimum
		auto f = [](auto x) {
			using scalar_t = decltype(x);
			return scalar_t{x * x - 4.0 * x + 3.0};
		};

		auto finder = make_critical_point_finder<T>(f);
		interval_t<T> domain{T{0.0}, T{4.0}};

		auto result = finder.find_critical_points(domain);

		REQUIRE(result.has_value());
		auto critical_points = result.value();

		REQUIRE(critical_points.size() == 1);
		REQUIRE_THAT(critical_points[0],
		             IsCriticalPoint(T{2.0}, CriticalPointType::LocalMinimum));
	}

	SECTION("Inverted quadratic - single maximum") {
		// f(x) = -x² + 2x + 1
		// f'(x) = -2x + 2, critical point at x = 1
		// f''(x) = -2 < 0, so maximum
		auto f = [](auto x) {
			using scalar_t = decltype(x);
			return scalar_t{-x * x + 2.0 * x + 1.0};
		};

		auto finder = make_critical_point_finder<T>(f);
		interval_t<T> domain{T{-1.0}, T{3.0}};

		auto result = finder.find_critical_points(domain);

		REQUIRE(result.has_value());
		auto critical_points = result.value();

		REQUIRE(critical_points.size() == 1);
		REQUIRE_THAT(critical_points[0],
		             IsCriticalPoint(T{1.0}, CriticalPointType::LocalMaximum));
	}
}

TEST_CASE("CriticalPointFinder - Multiple Critical Points",
          "[unit][critical_point][multiple]") {
	using T = double;

	SECTION("Cubic with minimum and maximum") {
		// f(x) = x³ - 3x² + 2 = x²(x-3) + 2
		// f'(x) = 3x² - 6x = 3x(x-2)
		// Critical points at x = 0 (max) and x = 2 (min)
		auto f = [](auto x) {
			using scalar_t = decltype(x);
			return scalar_t{x * x * x - 3.0 * x * x + 2.0};
		};

		auto finder = make_critical_point_finder<T>(f);
		interval_t<T> domain{T{-1.0}, T{3.0}};

		auto result = finder.find_critical_points(domain);

		REQUIRE(result.has_value());
		auto critical_points = sort_critical_points(result.value());

		REQUIRE(critical_points.size() == 2);
		REQUIRE_THAT(critical_points[0],
		             IsCriticalPoint(T{0.0}, CriticalPointType::LocalMaximum));
		REQUIRE_THAT(critical_points[1],
		             IsCriticalPoint(T{2.0}, CriticalPointType::LocalMinimum));
	}

	SECTION("Quartic function with multiple extrema") {
		// f(x) = x⁴ - 4x³ + 4x² + 1
		// f'(x) = 4x³ - 12x² + 8x = 4x(x² - 3x + 2) = 4x(x-1)(x-2)
		// Critical points at x = 0, x = 1, x = 2
		auto f = [](auto x) {
			using scalar_t = decltype(x);
			return scalar_t{x * x * x * x - 4.0 * x * x * x + 4.0 * x * x + 1.0};
		};

		auto finder = make_critical_point_finder<T>(f);
		interval_t<T> domain{T{-0.5}, T{2.5}};

		auto result = finder.find_critical_points(domain);

		REQUIRE(result.has_value());
		auto critical_points = sort_critical_points(result.value());

		REQUIRE(critical_points.size() == 3);

		REQUIRE(critical_points[0].type == CriticalPointType::LocalMinimum);
		REQUIRE(critical_points[1].type == CriticalPointType::LocalMaximum);
		REQUIRE(critical_points[2].type == CriticalPointType::LocalMinimum);
	}
}

TEST_CASE("CriticalPointFinder - Trigonometric Functions",
          "[unit][critical_point][trigonometric]") {
	using T = double;
	using std::numbers::pi;

	SECTION("Sine function on one period") {
		// f(x) = sin(x)
		// f'(x) = cos(x), zeros at π/2, 3π/2
		// f''(x) = -sin(x)
		auto f = [](auto x) {
			using scalar_t = decltype(x);
			return scalar_t{sin(x)};
		};

		auto finder = make_critical_point_finder<T>(f);
		interval_t<T> domain{T{0.0}, T{2.0 * pi}};

		auto result = finder.find_critical_points(domain);

		REQUIRE(result.has_value());
		auto critical_points = sort_critical_points(result.value());

		REQUIRE(critical_points.size() >= 1);
		REQUIRE(critical_points.size() < 3);
		REQUIRE_THAT(
				critical_points[0],
				IsCriticalPoint(T{pi / 2}, CriticalPointType::LocalMaximum, T{1e-6}));
		REQUIRE_THAT(critical_points[1],
		             IsCriticalPoint(T{3 * pi / 2}, CriticalPointType::LocalMinimum,
		                             T{1e-6}));
	}

	SECTION("Cosine function") {
		// f(x) = cos(x)
		// f'(x) = -sin(x), zeros at 0, π, 2π
		// f''(x) = -cos(x)
		auto f = [](auto x) {
			using scalar_t = decltype(x);
			return scalar_t{cos(x)};
		};

		auto finder = make_critical_point_finder<T>(f);
		interval_t<T> domain{T{0.1}, T{2.0 * pi - 0.1}};  // Avoid boundary points

		auto result = finder.find_critical_points(domain);

		REQUIRE(result.has_value());
		auto critical_points = sort_critical_points(result.value());

		REQUIRE(critical_points.size() == 1);
		REQUIRE_THAT(
				critical_points[0],
				IsCriticalPoint(T{pi}, CriticalPointType::LocalMinimum, T{1e-6}));
	}
}

TEST_CASE("CriticalPointFinder - Explicit vs Autodiff Derivatives",
          "[unit][critical_point][autodiff]") {
	using T = double;

	SECTION("Comparing explicit and autodiff results") {
		// f(x) = x³ - 6x² + 9x + 1
		auto f = [](auto x) {
			using scalar_t = decltype(x);
			return scalar_t{x * x * x - 6.0 * x * x + 9.0 * x + 1.0};
		};
		auto f_prime = [](auto x) {
			using scalar_t = decltype(x);
			return scalar_t{3.0 * x * x - 12.0 * x + 9.0};
		};
		auto f_double_prime = [](auto x) {
			using scalar_t = decltype(x);
			return scalar_t{6.0 * x - 12.0};
		};

		// Create finders with explicit and autodiff derivatives
		auto finder_explicit =
				make_critical_point_finder<T>(f_prime, f_double_prime);
		auto finder_autodiff = make_critical_point_finder<T>(f);

		interval_t<T> domain{T{0.0}, T{4.0}};

		auto result_explicit = finder_explicit.find_critical_points(domain);
		auto result_autodiff = finder_autodiff.find_critical_points(domain);

		auto cp_explicit = sort_critical_points(result_explicit.value());
		auto cp_autodiff = sort_critical_points(result_autodiff.value());

		REQUIRE(cp_explicit.size() == cp_autodiff.size());

		// Compare each critical point
		auto compare_critical_points = [](auto const& cp1, auto const& cp2) {
			return std::abs(cp1.location.lower() - cp2.location.lower()) <
			           tolerance<T> * 10 &&
			       std::abs(cp1.location.upper() - cp2.location.upper()) <
			           tolerance<T> * 10 &&
			       cp1.type == cp2.type;
		};

		auto comparison_results =
				ranges::views::zip(cp_explicit, cp_autodiff) |
				ranges::views::transform([=](auto const& pair) {
					return compare_critical_points(pair.first, pair.second);
				}) |
				ranges::to<std::vector>();

		REQUIRE(ranges::all_of(comparison_results, std::identity{}));
	}
}
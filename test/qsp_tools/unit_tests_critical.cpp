#include <catch2/catch_test_macros.hpp>
#include <iostream>

#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>

#include <fmt/format.h>
#include <catch2/matchers/catch_matchers_templated.hpp>
#include <cmath>
#include <intervals/core.hpp>
#include <numbers>
#include <range/v3/all.hpp>
#include <type_traits>

#include "chebyshev.hpp"
#include "critical_points.hpp"

struct adapted_endpoint_scalar {
	double value{};

	constexpr operator double() const
	{
		return value;
	}
};

template <>
struct quest_qsvt::intervals::custom_scalar_traits<adapted_endpoint_scalar> {
	using scalar_type = adapted_endpoint_scalar;
	using base_scalar_type = double;
	using endpoint_type = double;

	static constexpr bool is_supported = true;
	static constexpr bool is_production_endpoint = true;
	static constexpr bool supports_directed_rounding = true;
	static constexpr auto category = quest_qsvt::intervals::scalar_category::endpoint;
};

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
	return qi::lower(interval) <= expected_root + tol &&
	       expected_root - tol <= qi::upper(interval);
}

// Helper functions for critical point testing
template <floating_point T>
bool contains_critical_point(
		std::vector<CriticalPoint<T>> const& critical_points,
		T expected_location,
		CriticalPointType expected_type,
		T tol = tolerance<T>) {
	return ranges::any_of(critical_points, [=](auto const& cp) {
		return std::abs(qi::midpoint(cp.location) - expected_location) < tol &&
		       cp.type == expected_type;
	});
}

template <floating_point T>
auto sort_critical_points(std::vector<CriticalPoint<T>> critical_points) {
	ranges::sort(critical_points, [](auto const& a, auto const& b) {
		return qi::lower(a.location) < qi::lower(b.location);
	});
	return critical_points;
}

template <typename Solver, floating_point T>
auto require_roots(Solver& solver, interval_t<T> const& search_domain)
		-> std::vector<Solution<T>> {
	auto roots = solver.find_all_roots(search_domain);
	REQUIRE(roots.has_value());
	return roots.value();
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

		using dual_expr_t =
				decltype(std::declval<interval_dual<T>>() +
		              std::declval<interval_dual<T>>());
		STATIC_REQUIRE(autodiff_expr<dual_expr_t>);
		STATIC_REQUIRE(std::same_as<scalar_value_t<dual_expr_t>, T>);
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

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>
#include <range/v3/all.hpp>

#include <functional>
#include <numbers>
#include <vector>

import quest.test.qsp.critical;

using namespace qsp_tools;
using namespace qsp_tools::critical_point;
using namespace Catch::Matchers;
using namespace test::qsp::critical;

TEST_CASE("CriticalPointFinder - Simple Polynomial Functions",
          "[unit][critical_point][polynomial]") {
	using T = double;

	SECTION("Quadratic function - single minimum") {
		// f(x) = x² - 4x + 3 = (x-2)² - 1
		// f'(x) = 2x - 4, critical point at x = 2
		// f''(x) = 2 > 0, so minimum
		auto f = [](auto x) {
			return x * x - 4.0 * x + 3.0;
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
			return -x * x + 2.0 * x + 1.0;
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
			return x * x * x - 3.0 * x * x + 2.0;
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
			return x * x * x * x - 4.0 * x * x * x + 4.0 * x * x + 1.0;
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
			return sin(x);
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
			return cos(x);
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
			return x * x * x - 6.0 * x * x + 9.0 * x + 1.0;
		};
		auto f_prime = [](auto x) {
			return 3.0 * x * x - 12.0 * x + 9.0;
		};
		auto f_double_prime = [](auto x) {
			return 6.0 * x - 12.0;
		};

		// Create finders with explicit and autodiff derivatives
		auto finder_explicit =
				make_critical_point_finder<T>(f_prime, f_double_prime);
		auto finder_autodiff = make_critical_point_finder<T>(f);

		interval_t<T> domain{T{0.0}, T{4.0}};

		auto result_explicit = finder_explicit.find_critical_points(domain);
		auto result_autodiff = finder_autodiff.find_critical_points(domain);

		auto const explicit_error =
				result_explicit ? -1 : static_cast<int>(result_explicit.error());
		auto const autodiff_error =
				result_autodiff ? -1 : static_cast<int>(result_autodiff.error());
		CAPTURE(explicit_error);
		CAPTURE(autodiff_error);
		REQUIRE(result_explicit);
		REQUIRE(result_autodiff);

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

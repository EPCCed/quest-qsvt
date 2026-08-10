// -----------------------------------------------------------------------------
// Author: Erich Essmann (revised)
// Date  : 2025-07-03

#include <spdlog/spdlog.h>
#include <boost/math/special_functions/gamma.hpp>
#include <boost/multiprecision/cpp_bin_float.hpp>
#include <catch2/catch_all.hpp>

#include <cmath>
#include <numbers>
#include <random>

#include "golden_search.hpp"

using namespace qsp_tools::golden_search;

using big_float = boost::multiprecision::cpp_bin_float_50;
using mega_float = boost::multiprecision::cpp_bin_float_100;

// -----------------------------------------------------------------------------
// Test helpers
// -----------------------------------------------------------------------------

static constexpr bool g_verbose_testing = false;

// Per‑type absolute tolerance
// --------------------------------------------------

template <typename T>
[[nodiscard]] constexpr auto abs_tol() noexcept -> T {
	if constexpr (std::same_as<T, float>)
		return T{1e-4f};
	else if constexpr (std::same_as<T, double>)
		return T{1e-8};
	else
		return T{1e-10L};
}

// -----------------------------------------------------------------------------
// Analytic functions with known minima ----------------------------------------
// -----------------------------------------------------------------------------

namespace test_fn {

template <typename T>
struct Quadratic {
	T a{}, b{};
	constexpr T operator()(T x) const noexcept { return (x - a) * (x - a) + b; }
	[[nodiscard]] constexpr T min_x() const noexcept { return a; }
};

template <typename T>
struct Quartic {
	constexpr T operator()(T x) const noexcept {
		T const y = x - T{1};
		return y * y * y * y;
	}
	[[nodiscard]] constexpr T min_x() const noexcept { return T{1}; }
};

template <typename T>
struct RosenbrockLike {
	constexpr T operator()(T x) const noexcept {
		T const t1 = T{1} - x;
		T const t2 = x * x - x;
		return t1 * t1 + T{100} * t2 * t2;
	}
	[[nodiscard]] constexpr T min_x() const noexcept { return T{1}; }
};

template <typename T>
struct SinPlusLinear {
	constexpr T operator()(T x) const noexcept {
		return std::sin(x) + T{0.1} * x;
	}
	[[nodiscard]] T min_x() const noexcept { return -std::acos(-T{1} / T{10}); }
};

template <typename T>
struct ExpDecay {
	constexpr T operator()(T x) const noexcept { return std::exp(-x) + x; }
	[[nodiscard]] constexpr T min_x() const noexcept { return T{0}; }
};

}  // namespace test_fn

// -----------------------------------------------------------------------------
// Basic convergence across types ----------------------------------------------
// -----------------------------------------------------------------------------

TEMPLATE_TEST_CASE("GoldenSearch converges on quadratic minimum",
                   "[unit][golden_search][quadratic]",
                   float,
                   double,
                   long double) {
	using T = TestType;

	test_fn::Quadratic<T> const f{T{2.5}, T{1}};
	auto opt = make_golden_search_optimizer(f);

	auto res = opt.optimise(T{0}, T{5});

	REQUIRE(res);
	REQUIRE_THAT(*res, Catch::Matchers::WithinAbs(
												 static_cast<double>(f.min_x()),
												 static_cast<double>(1000 * abs_tol<T>())));

	if constexpr (g_verbose_testing) {
		spdlog::info("[Quadratic] Expected {}, got {} (err={})", f.min_x(), *res,
		             std::abs(*res - f.min_x()));
	}
}

TEMPLATE_TEST_CASE("GoldenSearch converges on quadratic minimum - boost",
                   "[unit][golden_search][quadratic][multiprecision]",
                   big_float,
                   mega_float) {
	using T = TestType;

	test_fn::Quadratic const f{T("2.5"), T("1")};
	GoldenConfig config{.tolerance = T("1e-24")};
	auto opt = make_golden_search_optimizer(f, config);

	auto res = opt.optimise(T{0}, T{5});

	REQUIRE(res);
	REQUIRE(abs(*res - f.min_x()) < config.tolerance);

	if constexpr (g_verbose_testing) {
		spdlog::info("[Quadratic] Expected {}, got {} (err={})", (f.min_x()).str(),
		             (*res).str(), (abs(*res - f.min_x())).str());
	}
}

// -----------------------------------------------------------------------------
// Diverse function shapes
// ------------------------------------------------------
// -----------------------------------------------------------------------------

TEST_CASE("Convergence on diverse analytic functions",
          "[unit][golden_search][diverse]") {
	SECTION("Quartic") {
		test_fn::Quartic<double> f;
		GoldenConfig<double> config{};
		auto res = golden_section_minimise(f, -1.0, 3.0, config);
		REQUIRE(res);
		REQUIRE_THAT(*res,
		             Catch::Matchers::WithinAbs(f.min_x(), abs_tol<double>()));
	}

	SECTION("Rosenbrock‑like") {
		test_fn::RosenbrockLike<double> f;
		GoldenConfig<double> cfg{.tolerance = 1e-10,
		                         .max_iterations = 500,
		                         .verbose_output = g_verbose_testing};
		auto res = golden_section_minimise(f, 0.0, 2.0, cfg);
		REQUIRE(res);
		REQUIRE_THAT(*res, Catch::Matchers::WithinAbs(f.min_x(), 1e-6));
	}

	SECTION("Sin + 0.1x") {
		test_fn::SinPlusLinear<double> f;
		auto res = golden_section_minimise(f, -3.0, 0.0, {.tolerance = 1e-10});
		REQUIRE(res);
		REQUIRE_THAT(*res, Catch::Matchers::WithinAbs(f.min_x(), 1e-6));
	}

	SECTION("Exp decay") {
		test_fn::ExpDecay<double> f;
		auto res = golden_section_minimise(f, -2.0, 2.0);
		REQUIRE(res);
		REQUIRE_THAT(*res, Catch::Matchers::WithinAbs(f.min_x(), 1e-6));
	}
}

// -----------------------------------------------------------------------------
// Configuration limits & error handling ---------------------------------------
// -----------------------------------------------------------------------------

TEST_CASE("Configuration limits & error handling",
          "[unit][golden_search][config]") {
	SECTION("Custom tolerance honoured") {
		test_fn::Quadratic<double> f{2.0, 1.0};
		GoldenConfig<double> cfg{.tolerance = 1e-12, .max_iterations = 1000};
		auto res = golden_section_minimise(f, 0.0, 5.0, cfg);
		REQUIRE(res);
		REQUIRE_THAT(*res, Catch::Matchers::WithinRel(f.min_x(), 1e-6));
	}

	SECTION("Max‑iteration early exit") {
		test_fn::Quadratic<double> f{2.0, 1.0};
		GoldenConfig<double> cfg{.tolerance = 1e-15, .max_iterations = 5};
		auto res = golden_section_minimise(f, 0.0, 5.0, cfg);
		REQUIRE_FALSE(res);
		REQUIRE(res.error() == GoldenSearchError::MaxIterationsExceeded);
	}

	SECTION("Identical bounds rejected") {
		test_fn::Quadratic<double> f{2.0, 1.0};
		auto res = golden_section_minimise(f, 1.0, 1.0);
		REQUIRE_FALSE(res);
		REQUIRE(res.error() == GoldenSearchError::InvalidInterval);
	}

	SECTION("Callback throw → FunctionEvaluationError") {
		auto bad = [](double x) -> double {
			if (x < 0.0)
				throw std::runtime_error("domain");
			return x * x;
		};
		auto res = golden_section_minimise(bad, -1.0, 1.0);
		REQUIRE_FALSE(res);
		REQUIRE(res.error() == GoldenSearchError::FunctionEvaluationError);
	}
}

// -----------------------------------------------------------------------------
// Edge‑case robustness
// ---------------------------------------------------------
// -----------------------------------------------------------------------------

TEST_CASE("Edge‑case behaviour", "[unit][golden_search][edge]") {
	SECTION("Reversed bounds auto‑swap") {
		test_fn::Quadratic<double> f{2.0, 1.0};
		auto res = golden_section_minimise(f, 5.0, 0.0);
		REQUIRE(res);
		REQUIRE_THAT(*res, Catch::Matchers::WithinRel(f.min_x(), 1e-6));
	}

	SECTION("Plateau function") {
		auto plateau = [](double x) {
			return (1.0 <= x && x <= 2.0) ? 0.0 : x * x;
		};
		auto res = golden_section_minimise(plateau, 0.0, 3.0);
		REQUIRE(res);
		REQUIRE(*res >= 1.0);
		REQUIRE(*res <= 2.0);
	}

	SECTION("Noisy quadratic (σ=1e‑6)") {
		std::mt19937 gen{42};
		std::normal_distribution<> noise{0.0, 1e-6};
		auto noisy = [&](double x) { return (x - 1.0) * (x - 1.0) + noise(gen); };

		GoldenConfig<double> cfg{.tolerance = 1e-6};
		auto res = golden_section_minimise(noisy, 0.0, 2.0, cfg);
		REQUIRE(res);
		REQUIRE_THAT(*res, Catch::Matchers::WithinRel(1.0, 1e-2));
	}
}

TEST_CASE("Golden search reports malformed and numerical failures",
          "[unit][golden_search][failures]") {
	auto const quadratic = [](double x) { return x * x; };

	SECTION("Non-positive and non-finite tolerances") {
		for (double const tolerance :
		     {0.0, -1.0, std::numeric_limits<double>::infinity(),
		      std::numeric_limits<double>::quiet_NaN()}) {
			CAPTURE(tolerance);
			auto const result = golden_section_minimise(quadratic, -1.0, 1.0,
			                                            {.tolerance = tolerance});
			REQUIRE_FALSE(result.has_value());
			REQUIRE(result.error() == GoldenSearchError::InvalidConfiguration);
		}
	}

	SECTION("Non-finite bounds") {
		for (auto const [lower, upper] :
		     {std::pair{-1.0, std::numeric_limits<double>::infinity()},
		      std::pair{-std::numeric_limits<double>::infinity(), 1.0},
		      std::pair{std::numeric_limits<double>::quiet_NaN(), 1.0},
		      std::pair{-1.0, std::numeric_limits<double>::quiet_NaN()}}) {
			CAPTURE(lower, upper);
			auto const result = golden_section_minimise(quadratic, lower, upper);
			REQUIRE_FALSE(result.has_value());
			REQUIRE(result.error() == GoldenSearchError::InvalidInterval);
		}
	}

	SECTION("Initial non-finite objective value") {
		auto const non_finite = [](double) {
			return std::numeric_limits<double>::infinity();
		};
		auto const result = golden_section_minimise(non_finite, -1.0, 1.0);
		REQUIRE_FALSE(result.has_value());
		REQUIRE(result.error() == GoldenSearchError::NonFiniteObjective);
	}

	SECTION("Later non-finite objective value") {
		int evaluations = 0;
		auto const becomes_non_finite = [&evaluations](double x) {
			++evaluations;
			return evaluations == 3 ? std::numeric_limits<double>::quiet_NaN()
			                        : x * x;
		};
		auto const result = golden_section_minimise(becomes_non_finite, -1.0, 1.0);
		REQUIRE_FALSE(result.has_value());
		REQUIRE(result.error() == GoldenSearchError::NonFiniteObjective);
	}

	SECTION("Iteration exhaustion") {
		auto const result = golden_section_minimise(
				quadratic, -1.0, 1.0, {.tolerance = 1e-15, .max_iterations = 0});
		REQUIRE_FALSE(result.has_value());
		REQUIRE(result.error() == GoldenSearchError::MaxIterationsExceeded);
	}

	SECTION("Stalled representable points") {
		double const lower = 1e308;
		double const upper =
				std::nextafter(lower, std::numeric_limits<double>::infinity());
		auto const result = golden_section_minimise(
				quadratic, lower, upper,
				{.tolerance = std::numeric_limits<double>::denorm_min()});
		REQUIRE_FALSE(result.has_value());
		REQUIRE(result.error() == GoldenSearchError::NumericalInstability);
	}
}

// -----------------------------------------------------------------------------
// Compile‑time sanity checks
// ---------------------------------------------------
// -----------------------------------------------------------------------------

TEST_CASE("Compile‑time constants", "[unit][golden_search][constexpr]") {
	constexpr double diff =
			(std::numbers::phi * std::numbers::phi) - (std::numbers::phi + 1.0);
	static_assert(diff > -1e-15 && diff < 1e-15, "phi² must equal phi + 1");
	spdlog::debug("boost::multiprecision::cpp_bin_float_50 is arithemtic: {}",
	              boost::math::is_arithmetic<
										boost::multiprecision::cpp_bin_float_50>::value);
	spdlog::debug("boost::multiprecision::cpp_bin_float_50 is number type: {}",
	              boost::multiprecision::is_number<
										boost::multiprecision::cpp_bin_float_50>::value);
	spdlog::debug("boost::multiprecision::cpp_bin_float_50 is no et type: {}",
	              boost::multiprecision::is_no_et_number<
										boost::multiprecision::cpp_bin_float_50>::value);

	constexpr GoldenConfig<double> cfg{.tolerance = 1e-10, .max_iterations = 100};
	static_assert(cfg.max_iterations == 100);
	REQUIRE(true);
}

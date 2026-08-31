#include "solver_test_support.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <complex>
#include <numbers>

using namespace qsp_tools;
using namespace qsp_tools::solvers;
using namespace test::qsp_solvers;

TEST_CASE("Typed control route exports the requested analytic action",
          "[unit][qsp][pipeline][controls][action]") {
	auto const polynomial =
			Laurent{{Scalar{0.2, -0.1}, Scalar{0.15, 0.05}, Scalar{-0.25, 0.1}}, 0};
	auto result = run_control(polynomial);
	REQUIRE(result.has_value());
	auto const* outcome = control_outcome(*result);
	REQUIRE(outcome != nullptr);
	REQUIRE(outcome->controls.gates.size() == 3U);
	CHECK_FALSE(result->outward_total_upper_bound().has_value());

	for (int sample = 0; sample < 24; ++sample) {
		auto const theta =
				2.0 * std::numbers::pi * static_cast<Real>(sample) / 24.0;
		auto const z = std::exp(Scalar{0.0, theta});
		auto const response = eval_gqsp_sequence(outcome->controls.gates, z)(0, 0);
		CHECK_THAT(std::abs(response - polynomial.evaluate(z)),
		           Catch::Matchers::WithinAbs(0.0, 5e-8));
	}
}

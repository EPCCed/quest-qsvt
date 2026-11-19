#include "solver_test_support.hpp"

#include <hpx/modules/executors.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <complex>
#include <expected>
#include <numbers>
#include <utility>

using namespace qsp_tools;
using namespace qsp_tools::solvers;
using namespace test::qsp_solvers;

namespace {

template <typename Polynomial>
[[nodiscard]] auto run_typed_control(Polynomial polynomial,
                                     Options options = {}) -> ControlResult {
	auto request = make_polynomial_control_request(std::move(polynomial),
	                                               std::move(options));
	if (!request) {
		return std::unexpected(std::move(request.error()));
	}
	return run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));
}

}  // namespace

TEST_CASE(
		"Generalized QSP controls retain complex Laurent targets through "
		"construction",
		"[unit][qsp_solver][gqsp][controls][lifetime]") {
	auto const polynomial = Laurent{{Scalar{0.12, 0.03}, Scalar{-0.04, 0.02}}, 2};
	auto result = run_typed_control(polynomial);
	REQUIRE(result.has_value());
	auto const* outcome = control_outcome(*result);
	REQUIRE(outcome != nullptr);

	for (int sample = 0; sample < 12; ++sample) {
		auto const theta =
				2.0 * std::numbers::pi * static_cast<Real>(sample) / 12.0;
		auto const z = std::exp(Scalar{0.0, theta});
		auto const target = polynomial.evaluate(z);

		INFO("sample=" << sample);
		INFO("z=" << z);
		INFO("target=" << target);
		CHECK_THAT(
				std::abs(eval_gqsp_sequence(outcome->controls.gates, z)(0, 0) - target),
				Catch::Matchers::WithinAbs(0.0, 5e-8));
	}
}

TEST_CASE(
		"Generalized QSP controls preserve positive-offset real Laurent targets",
		"[unit][qsp_solver][gqsp][controls][lifetime]") {
	auto const polynomial = polynomial::Laurent<Real>{{0.12, -0.04}, 2};
	auto result = run_typed_control(polynomial);
	REQUIRE(result.has_value());
	auto const* outcome = control_outcome(*result);
	REQUIRE(outcome != nullptr);

	for (int sample = 0; sample < 12; ++sample) {
		auto const theta =
				2.0 * std::numbers::pi * static_cast<Real>(sample) / 12.0;
		auto const z = std::exp(Scalar{0.0, theta});
		auto const target = polynomial.evaluate(z);

		INFO("sample=" << sample);
		INFO("z=" << z);
		INFO("target=" << target);
		CHECK_THAT(
				std::abs(eval_gqsp_sequence(outcome->controls.gates, z)(0, 0) - target),
				Catch::Matchers::WithinAbs(0.0, 5e-8));
	}
}

TEST_CASE("Generalized QSP controls retain offset-zero real Laurent targets",
          "[unit][qsp_solver][gqsp][controls][lifetime]") {
	auto const polynomial = polynomial::Laurent<Real>{{0.12, -0.04}, 0};
	auto result = run_typed_control(polynomial);
	REQUIRE(result.has_value());
	auto const* outcome = control_outcome(*result);
	REQUIRE(outcome != nullptr);

	for (int sample = 0; sample < 12; ++sample) {
		auto const theta =
				2.0 * std::numbers::pi * static_cast<Real>(sample) / 12.0;
		auto const z = std::exp(Scalar{0.0, theta});
		auto const target = polynomial.evaluate(z);

		INFO("sample=" << sample);
		INFO("z=" << z);
		INFO("target=" << target);
		CHECK_THAT(
				std::abs(eval_gqsp_sequence(outcome->controls.gates, z)(0, 0) - target),
				Catch::Matchers::WithinAbs(0.0, 5e-8));
	}
}

TEST_CASE("Generalized QSP controls support the zero analytic target",
          "[unit][qsp_solver][gqsp][controls][zero]") {
	auto result = run_control(Laurent{{Scalar{}}, 0});
	REQUIRE(result.has_value());
	auto const* outcome = control_outcome(*result);
	REQUIRE(outcome != nullptr);
	REQUIRE(outcome->controls.gates.size() == 1U);
	CHECK((outcome->controls.gates.front().adjoint() *
	       outcome->controls.gates.front())
	          .isApprox(Eigen::Matrix2cd::Identity(), 1e-12));

	for (int sample = 0; sample < 4; ++sample) {
		auto const theta = 2.0 * std::numbers::pi * static_cast<Real>(sample) / 4.0;
		auto const z = std::exp(Scalar{0.0, theta});
		CHECK_THAT(std::abs(eval_gqsp_sequence(outcome->controls.gates, z)(0, 0)),
		           Catch::Matchers::WithinAbs(0.0, 1e-12));
	}
}

TEST_CASE("Explicitly stored zero targets remain supported",
          "[unit][qsp_solver][zero]") {
	auto phase = run_phase(Monomial{{Scalar{}}, 0});
	REQUIRE(phase.has_value());
	auto const* phase_result = phase_outcome(*phase);
	REQUIRE(phase_result != nullptr);
	REQUIRE(phase_result->phases.values().size() == 1U);
	CHECK_THAT(std::imag(eval_qsp_sequence(phase_result->phases.values(),
	                                       wx_signal(0.25))(0, 0)),
	           Catch::Matchers::WithinAbs(0.0, 1e-15));

	auto control = run_control(Laurent{{Scalar{}}, 0});
	REQUIRE(control.has_value());
	auto const* control_result = control_outcome(*control);
	REQUIRE(control_result != nullptr);
	REQUIRE(control_result->controls.gates.size() == 1U);
	CHECK_THAT(std::abs(eval_gqsp_sequence(control_result->controls.gates,
	                                       Scalar{1.0, 0.0})(0, 0)),
	           Catch::Matchers::WithinAbs(0.0, 1e-15));
}

TEST_CASE("Solver tolerance never erases a nonzero analytic target",
          "[unit][qsp_solver][gqsp][controls][zero]") {
	auto const target = Laurent{{Scalar{}, Scalar{0.4, 0.0}}, 0};
	auto options = Options{};
	options.completion_tolerance = 0.45;

	auto result = run_control(target, options);
	REQUIRE(result.has_value());
	auto const* outcome = control_outcome(*result);
	REQUIRE(outcome != nullptr);

	for (auto const z : {
					 Scalar{1.0, 0.0},
					 Scalar{0.0, 1.0},
					 Scalar{-1.0, 0.0},
			 }) {
		auto const response = eval_gqsp_sequence(outcome->controls.gates, z)(0, 0);
		CHECK(std::abs(response - target.evaluate(z)) <=
		      options.completion_tolerance);
		CHECK(std::abs(response) > 0.2);
	}
}

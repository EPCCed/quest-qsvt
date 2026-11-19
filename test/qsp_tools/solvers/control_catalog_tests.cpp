#include "solver_test_support.hpp"

#include <hpx/modules/executors.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <expected>
#include <utility>

#include "pennylane_inverse_catalog.hpp"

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

TEST_CASE("Generalized QSP synthesizes a nonzero constant response",
          "[unit][qsp_solver][gqsp][controls][constant][weiss-integration]") {
	auto const constant = Laurent{{Scalar{0.5, 0.0}}, 0};
	auto result = run_control(constant);

	REQUIRE(result.has_value());
	auto const* outcome = control_outcome(*result);
	REQUIRE(outcome != nullptr);
	REQUIRE(outcome->controls.gates.size() == 1U);
	CHECK_THAT(
			std::abs(eval_gqsp_sequence(outcome->controls.gates, Scalar{1.0})(0, 0) -
			         Scalar{0.5, 0.0}),
			Catch::Matchers::WithinAbs(0.0, 5e-8));
}

TEST_CASE(
		"Standard-polynomial GQSP export produces explicit generalized control "
		"gates",
		"[unit][qsp_solver][gqsp][controls]") {
	for (int degree = 1; degree <= 5; ++degree) {
		Eigen::VectorX<Scalar> coefficients =
				Eigen::VectorX<Scalar>::Zero(degree + 1);
		coefficients(degree) = Scalar{0.5, 0.0};
		auto const polynomial = Monomial{std::move(coefficients), 0};

		auto phases = run_phase(polynomial);
		auto controls = run_typed_control(polynomial);
		REQUIRE(phases.has_value());
		REQUIRE(controls.has_value());
		auto const* phase = phase_outcome(*phases);
		auto const* control = control_outcome(*controls);
		REQUIRE(phase != nullptr);
		REQUIRE(control != nullptr);
		REQUIRE(control->controls.gates.size() == phase->phases.values().size());

		for (auto const& gate : control->controls.gates) {
			for (int row = 0; row < gate.rows(); ++row) {
				for (int column = 0; column < gate.cols(); ++column) {
					CHECK(std::isfinite(std::real(gate(row, column))));
					CHECK(std::isfinite(std::imag(gate(row, column))));
				}
			}
			CHECK((gate.adjoint() * gate)
			          .isApprox(Eigen::Matrix2cd::Identity(), 1e-12));
		}
	}
}

TEST_CASE("NLFT solver synthesizes representative Pennylane inverse families",
          "[.][unit][qsp_solver][inverse-catalog][nlft]") {
	auto const representatives = std::array{
			std::pair{5, 0.01},
			std::pair{50, 0.01},
			std::pair{500, 0.1},
	};

	for (auto const& [kappa, epsilon] : representatives) {
		auto const* family =
				utils::reader::inverse::PennylaneInverseCatalog::find(kappa, epsilon);
		REQUIRE(family != nullptr);

		auto const polynomial = chebyshev_poly(family->chebyshev_coefficients);
		auto classic = run_phase(polynomial);
		auto generalized = run_typed_control(polynomial);
		REQUIRE(classic.has_value());
		REQUIRE(generalized.has_value());
		auto const* phase = phase_outcome(*classic);
		auto const* control = control_outcome(*generalized);
		REQUIRE(phase != nullptr);
		REQUIRE(control != nullptr);
		REQUIRE_FALSE(phase->phases.values().empty());
		REQUIRE_FALSE(control->controls.gates.empty());
		REQUIRE(control->controls.gates.size() == phase->phases.values().size());

		INFO("family=" << family->id);
		INFO("degree=" << family->degree);
		INFO("kappa=" << family->kappa);
		INFO("epsilon=" << family->epsilon);
	}
}

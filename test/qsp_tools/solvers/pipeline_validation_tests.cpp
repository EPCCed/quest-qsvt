#include "solver_test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <utility>
#include <variant>

using namespace qsp_tools;
using namespace qsp_tools::solvers;
using namespace test::qsp_solvers;

TEST_CASE("Typed routes reject structurally invalid classic and control inputs",
          "[unit][qsp][pipeline][validation]") {
	auto phase = run_phase(Monomial{{Scalar{0.25, 0.0}, Scalar{0.1, 0.0}}, 0});
	REQUIRE_FALSE(phase.has_value());
	CHECK(phase.error().code() == PipelineFailureCode::invalid_polynomial);

	auto controls =
			run_control(Laurent{{Scalar{0.3, 0.0}, Scalar{0.4, 0.0}}, -1});
	REQUIRE_FALSE(controls.has_value());
	CHECK(controls.error().code() == PipelineFailureCode::invalid_polynomial);
}

TEST_CASE(
		"Normalization records negative Laurent support without changing its "
		"source",
		"[unit][qsp][pipeline][normalization][support][evidence]") {
	auto coefficients = Eigen::VectorX<Scalar>(2);
	coefficients << Scalar{0.3, 0.0}, Scalar{0.4, 0.0};
	auto const source_coefficients = coefficients;
	auto prepared = qsp_tools::solvers::detail::PreparedPipelineTarget<Real>{
			.source = std::make_shared<PipelineSourceEvidence<Real> const>(
					PolynomialSourceSnapshot<Real>{.basis = polynomial::Basis::Laurent,
					                               .coefficients = source_coefficients,
					                               .offset = -1,
					                               .parameters = {}}),
			.target = Laurent{std::move(coefficients), -1},
			.projection_upper_bound = 0.0,
			.outward_total_available = false,
			.original_support_shift = 0,
			.options = {}};

	auto normalized =
			qsp_tools::solvers::detail::normalize_target(std::move(prepared));

	REQUIRE(normalized.has_value());
	CHECK(normalized->original_support_shift == -1);
	CHECK(normalized->target.offset() == 0);
	CHECK(normalized->target.size() == 2);
	CHECK(normalized->target.at(0) == source_coefficients(0));
	CHECK(normalized->target.at(1) == source_coefficients(1));
	auto const* source =
			std::get_if<PolynomialSourceSnapshot<Real>>(&*normalized->source);
	REQUIRE(source != nullptr);
	CHECK(source->basis == polynomial::Basis::Laurent);
	CHECK(source->offset == -1);
	CHECK((source->coefficients.array() == source_coefficients.array()).all());

	// Generalized controls require analytic support. The shared normalization
	// node provides that target without changing the authoritative source record.
	auto controls = run_control(std::move(normalized->target));
	REQUIRE(controls.has_value());
	auto const* outcome = control_outcome(*controls);
	REQUIRE(outcome != nullptr);
	CHECK(outcome->controls.gates.size() == 2U);
}

TEST_CASE("Positional Weiss options preserve verbose policy in a QSP request",
          "[unit][qsp][pipeline][parameters][verbose]") {
	auto const completion = weiss::Options{17U, true};
	auto const defaults = weiss::Options{};
	CHECK(completion.max_iterations == 17U);
	CHECK(completion.verbose);
	CHECK(completion.max_grid_size == defaults.max_grid_size);
	CHECK(completion.max_workspace_bytes == defaults.max_workspace_bytes);
	CHECK(completion.max_work == defaults.max_work);

	auto options = Options{};
	options.completion_tolerance = 1e-9;
	options.completion = completion;
	options.verbose = true;
	auto request =
			make_polynomial_phase_request(Monomial{{Scalar{0.5, 0.0}}}, options);

	REQUIRE(request.has_value());
	CHECK(request->options().completion_tolerance == 1e-9);
	CHECK(request->options().completion.max_iterations == 17U);
	CHECK(request->options().completion.verbose);
	CHECK(request->options().completion.max_grid_size == defaults.max_grid_size);
	CHECK(request->options().completion.max_workspace_bytes ==
	      defaults.max_workspace_bytes);
	CHECK(request->options().completion.max_work == defaults.max_work);
	CHECK(request->options().verbose);
}

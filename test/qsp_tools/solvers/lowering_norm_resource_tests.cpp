#include "solver_test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <complex>
#include <cstddef>
#include <variant>

using namespace qsp_tools;
using namespace qsp_tools::solvers;
using namespace test::qsp_solvers;

TEST_CASE("GQSP control storage reports its workspace limit after reflection",
          "[unit][qsp_solver][resource][controls]") {
	auto const zero = Laurent{{Scalar{}}, 0};
	auto options = Options{};
	options.retention = {.source = true,
	                     .normalized_target = true,
	                     .completion = true,
	                     .reflection_coefficients = true};
	options.lowering.max_workspace_bytes =
			sizeof(GQSPControlSequence<Real>::gate_type) - 1U;

	auto result = run_control(zero, options);

	REQUIRE_FALSE(result.has_value());
	CHECK(result.error().location().stage == PipelineStage::lowering);
	CHECK(result.error().code() == PipelineFailureCode::resource_limit);
	auto const* cause =
			std::get_if<PipelineInfrastructureFailure>(&result.error().cause());
	REQUIRE(cause != nullptr);
	CHECK(cause->kind == PipelineInfrastructureFailureKind::workspace_limit);
	CHECK(cause->requested > options.lowering.max_workspace_bytes);
	CHECK(cause->available == options.lowering.max_workspace_bytes);

	// Completed numerical reflection coefficients precede control allocation.
	// Additional response certification runs only after numerical lowering.
	auto const& evidence = result.error().available_evidence();
	REQUIRE(evidence);
	REQUIRE(evidence->completion != nullptr);
	REQUIRE(evidence->nlft.has_value());
	REQUIRE(evidence->reflection_coefficients);
	REQUIRE_FALSE(evidence->reflection_coefficients->empty());
	CHECK_FALSE(evidence->reflection_certificate);
}

TEST_CASE("QSP maps undecided certified norm resource evidence",
          "[unit][qsp_solver][resource][norm-admission]") {
	auto const unresolved =
			Laurent{{Scalar{0.4, 0.0}, Scalar{0.4, 0.0}, Scalar{-0.4, 0.0}}, 0};

	auto const check = [&unresolved](Options options, weiss::Error expected) {
		auto result = run_control(unresolved, options);
		REQUIRE_FALSE(result.has_value());
		// Mandatory admission rejects an unresolved enclosure before completion.
		CHECK(result.error().location().stage == PipelineStage::norm);
		CHECK(result.error().code() == PipelineFailureCode::resource_limit);
		auto const* cause = std::get_if<weiss::Error>(&result.error().cause());
		REQUIRE(cause != nullptr);
		CHECK(*cause == expected);
	};

	SECTION("grid") {
		auto options = Options{};
		options.norm.max_grid_size = 1;
		check(options, weiss::Error::GridLimit);
	}
	SECTION("workspace") {
		auto options = Options{};
		options.norm.max_workspace_bytes = 1;
		check(options, weiss::Error::WorkspaceLimit);
	}
	SECTION("work") {
		auto options = Options{};
		options.norm.max_work = 1;
		check(options, weiss::Error::WorkLimit);
	}
}

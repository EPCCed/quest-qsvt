#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <variant>

namespace {
using namespace qsp_pipeline_test;
using namespace qsp_tools::solvers;

TEST_CASE("Optional phase certificate work cap preserves numerical output",
          "[unit][qsp][pipeline][optional-analysis][phase][sequenced]") {
	auto options = Options{};
	options.retention.max_bytes = 0;
	options.analysis.phase_certificate = true;
	options.analysis.direct_certificate.max_work = 1;
	auto expected_failure = direct_certificate::Failure::WorkLimit;
	SECTION("A finite insufficient work budget") {}
	SECTION("Zero optional work still permits numerical synthesis") {
		options.analysis.direct_certificate.max_work = 0;
	}
	SECTION("Zero optional workspace still permits numerical synthesis") {
		options.analysis.direct_certificate = {};
		options.analysis.direct_certificate.max_workspace_bytes = 0;
		expected_failure = direct_certificate::Failure::WorkspaceLimit;
	}
	auto request = make_polynomial_phase_request(
			Polynomial{{Scalar{}, Scalar{0.25, 0.0}}, 0}, options);
	REQUIRE(request);
	auto result =
			run_qsp(qsp_tools::execution::SequencedExecutor{}, std::move(*request));
	REQUIRE(result);
	REQUIRE(result->numerical);
	CHECK(result->numerical->phases.values().size() == 2);
	CHECK(result->numerical->facts.admitted_gap_lower_bound == 0.75);
	CHECK(result->numerical->facts.completion_residual_upper_bound <=
	      options.completion_tolerance);
	REQUIRE(result->analysis.phase_certificate);
	REQUIRE_FALSE(result->analysis.phase_certificate->has_value());
	auto const& analysis_failure = result->analysis.phase_certificate->error();
	CHECK(analysis_failure.location ==
	      PipelineFailureLocation{PipelineStage::lowering, 1});
	REQUIRE(std::holds_alternative<direct_certificate::Failure>(
			analysis_failure.cause));
	CHECK(std::get<direct_certificate::Failure>(analysis_failure.cause) ==
	      expected_failure);
	auto const numerical = result->numerical;
	auto accepted = require_certified(
			std::move(*result), PhaseRequirements<Real>{.max_response_error = 1e-8});
	REQUIRE_FALSE(accepted);
	CHECK(accepted.error().reason ==
	      CertifiedAcceptanceFailure::analysis_unavailable);
	CHECK(accepted.error().result.numerical == numerical);
	CHECK(accepted.error().result.numerical->phases.values().size() == 2);
}

TEST_CASE("Phase acceptance requires the certificate's exact numerical output",
          "[unit][qsp][pipeline][optional-analysis][acceptance-association]") {
	auto synthesize = [](Real coefficient) {
		auto options = Options{};
		options.analysis.phase_certificate = true;
		auto request = make_polynomial_phase_request(
				Polynomial{{Scalar{coefficient, 0.0}}, 0}, options);
		REQUIRE(request);
		auto result =
				run_qsp(qsp_tools::execution::SequencedExecutor{}, std::move(*request));
		REQUIRE(result);
		REQUIRE(result->analysis.phase_certificate);
		REQUIRE(result->analysis.phase_certificate->has_value());
		return std::move(*result);
	};
	auto first = synthesize(0.25);
	auto second = synthesize(0.125);
	SECTION("A different numerical owner") {
		auto const first_output = first.numerical;
		REQUIRE(first_output != second.numerical);
		first.analysis.phase_certificate.emplace(
				*second.analysis.phase_certificate);
		auto unrelated = require_certified(std::move(first));
		REQUIRE_FALSE(unrelated);
		CHECK(unrelated.error().result.numerical == first_output);
		CHECK(unrelated.error()
		          .result.analysis.phase_certificate->value()
		          .numerical() == second.numerical);
	}
	SECTION("A missing numerical owner") {
		second.numerical.reset();
		auto absent = require_certified(std::move(second));
		REQUIRE_FALSE(absent);
		CHECK_FALSE(absent.error().result.numerical);
	}
}
}  // namespace

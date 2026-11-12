#include <qsp_solver.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <hpx/modules/executors.hpp>

#include <variant>

using namespace qsp_tools;
using namespace qsp_tools::solvers;

namespace {
struct CountedPolicyFunction final {
	std::size_t* evaluations;
	bool quadratic{};
	template <typename Scalar>
	auto operator()(Scalar const& x) const -> Scalar {
		++*evaluations;
		return quadratic ? Scalar{x * x / Scalar{4}} : Scalar{x / Scalar{4}};
	}
};
}  // namespace

TEST_CASE(
		"Function retention shares one cumulative source target and completion cap",
		"[unit][qsp_solver][remez][function_retention_policy]") {
	auto evaluations = std::size_t{};
	auto options = PipelineOptions<double>{};
	options.nlft.max_resident_bytes = 1;
	options.collect_fast_diagnostic = false;
	options.retention = {.source = true,
	                     .normalized_target = true,
	                     .completion = true,
	                     .max_bytes = 0};
	auto run = [&] {
		evaluations = 0;
		auto request = make_function_phase_request<double>(
				CountedPolicyFunction{&evaluations}, 1,
				critical_point::interval_t<double>{-1.0, 1.0}, options);
		REQUIRE(request);
		return run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));
	};
	for (auto const stage :
	     {PipelineStage::approximation, PipelineStage::preparation,
	      PipelineStage::completion}) {
		auto result = run();
		REQUIRE_FALSE(result);
		CHECK(result.error().location().stage == stage);
		CHECK(result.error().code() == PipelineFailureCode::resource_limit);
		auto const* cause =
				std::get_if<PipelineInfrastructureFailure>(&result.error().cause());
		REQUIRE(cause);
		CHECK(cause->kind == PipelineInfrastructureFailureKind::retention_limit);
		CHECK(cause->available == options.retention.max_bytes);
		REQUIRE(cause->requested > cause->available);
		auto const& evidence = result.error().available_evidence();
		if (stage == PipelineStage::approximation) {
			CHECK(evaluations == 0);
			CHECK_FALSE(evidence);
		} else {
			CHECK(evaluations > 0);
			REQUIRE(evidence);
			REQUIRE(evidence->source);
			auto const* source =
					std::get_if<FunctionSourceEvidence<double>>(&*evidence->source);
			REQUIRE(source);
			CHECK(source->approximation.termination() ==
			      remez::RemezTermination::Certified);
			CHECK_THAT(source->approximation.polynomial().evaluate(0.5),
			           Catch::Matchers::WithinAbs(0.125, 1e-12));
			CHECK(static_cast<bool>(evidence->normalized_target) ==
			      (stage == PipelineStage::completion));
			CHECK_FALSE(evidence->completion);
			CHECK_FALSE(evidence->nlft);
		}
		auto const exact = cause->requested;
		options.retention.max_bytes = exact - 1U;
		auto below = run();
		REQUIRE_FALSE(below);
		CHECK(below.error().location().stage == stage);
		auto const* below_cause =
				std::get_if<PipelineInfrastructureFailure>(&below.error().cause());
		REQUIRE(below_cause);
		CHECK(below_cause->kind ==
		      PipelineInfrastructureFailureKind::retention_limit);
		CHECK(below_cause->requested == exact);
		CHECK(below_cause->available == exact - 1U);
		options.retention.max_bytes = exact;
	}
	auto inverse_rejection = run();
	REQUIRE_FALSE(inverse_rejection);
	CHECK(inverse_rejection.error().location().stage ==
	      PipelineStage::inverse_nlft);
	auto const& evidence = inverse_rejection.error().available_evidence();
	REQUIRE(evidence);
	CHECK(evidence->source != nullptr);
	CHECK(evidence->normalized_target != nullptr);
	CHECK(evidence->completion != nullptr);
	CHECK_FALSE(evidence->nlft);
}

TEST_CASE("Function retention omits unselected upstream artifacts",
          "[unit][qsp_solver][remez][function_retention_policy]") {
	auto evaluations = std::size_t{};
	auto options = PipelineOptions<double>{};
	options.nlft.max_resident_bytes = 1;
	options.collect_fast_diagnostic = false;
	SECTION("normalized target only") {
		options.retention.normalized_target = true;
	}
	SECTION("completion only") {
		options.retention.completion = true;
	}
	auto request = make_function_phase_request<double>(
			CountedPolicyFunction{&evaluations}, 1,
			critical_point::interval_t<double>{-1.0, 1.0}, options);
	REQUIRE(request);
	auto result =
			run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE_FALSE(result);
	CHECK(result.error().location().stage == PipelineStage::inverse_nlft);
	auto const& evidence = result.error().available_evidence();
	REQUIRE(evidence);
	CHECK_FALSE(evidence->source);
	CHECK(static_cast<bool>(evidence->normalized_target) ==
	      options.retention.normalized_target);
	CHECK(static_cast<bool>(evidence->completion) ==
	      options.retention.completion);
	CHECK_FALSE(evidence->nlft);
}

TEST_CASE("Unretained function nonconvergence keeps its compact termination",
          "[unit][qsp_solver][remez][function_retention_policy]") {
	auto isolation = critical_point::RootIsolationConfig<double>::create(
			{.max_work_items = 0});
	REQUIRE(isolation);
	auto evaluations = std::size_t{};
	auto options = PipelineOptions<double>{};
	options.remez.max_iterations = 1;
	options.remez.root_isolation = *isolation;
	// Selecting a later artifact does not implicitly retain the source report.
	options.retention = {.completion = true, .max_bytes = 0};
	auto request = make_function_phase_request<double>(
			CountedPolicyFunction{&evaluations, true}, 0,
			critical_point::interval_t<double>{-1.0, 1.0}, options);
	REQUIRE(request);
	auto result =
			run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE_FALSE(result);
	CHECK(evaluations > 0);
	CHECK(result.error().location().stage == PipelineStage::approximation);
	CHECK(result.error().code() == PipelineFailureCode::approximation_failure);
	auto const* cause = std::get_if<PipelineApproximationFailure<double>>(
			&result.error().cause());
	REQUIRE(cause);
	CHECK_FALSE(cause->cause);
	CHECK_FALSE(cause->report);
	// Keep this probe runnable against the earlier factory guard as well as
	// checking the compact failure member once that boundary admits the request.
	[]<typename Cause>(Cause const& completed) {
		if constexpr (requires { completed.termination; }) {
			CHECK(completed.termination ==
			      remez::RemezTermination::StationaryIsolationIncomplete);
		} else {
			FAIL("Completed nonconvergence must expose its compact termination");
		}
	}(*cause);
	CHECK_FALSE(result.error().available_evidence());
}

TEST_CASE("Legacy default artifact selection preserves the declared finite cap",
          "[unit][qsp_solver][remez][function_retention_policy]") {
	auto evaluations = std::size_t{};
	auto options = PipelineOptions<double>{};
	options.preparation.max_coefficients = 1;
	options.retention.max_bytes = 0;
	auto run = [&] {
		evaluations = 0;
		auto request = make_function_phase_request<double>(
				CountedPolicyFunction{&evaluations}, 1,
				critical_point::interval_t<double>{-1.0, 1.0}, options);
		REQUIRE(request);
		CHECK_FALSE(request->options().retention.source);
		CHECK_FALSE(request->options().retention.normalized_target);
		CHECK_FALSE(request->options().retention.completion);
		CHECK(request->options().retention.max_bytes ==
		      options.retention.max_bytes);
		return run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));
	};
	auto denied = run();
	REQUIRE_FALSE(denied);
	CHECK(evaluations == 0);
	CHECK(denied.error().location().stage == PipelineStage::approximation);
	auto const* cause =
			std::get_if<PipelineInfrastructureFailure>(&denied.error().cause());
	REQUIRE(cause);
	CHECK(cause->kind == PipelineInfrastructureFailureKind::retention_limit);
	CHECK(cause->available == 0);
	REQUIRE(cause->requested > 0);
	CHECK_FALSE(denied.error().available_evidence());
	auto const source_charge = cause->requested;

	options.retention.max_bytes = source_charge - 1U;
	auto below = run();
	REQUIRE_FALSE(below);
	CHECK(evaluations == 0);
	CHECK(below.error().location().stage == PipelineStage::approximation);
	auto const* below_cause =
			std::get_if<PipelineInfrastructureFailure>(&below.error().cause());
	REQUIRE(below_cause);
	CHECK(below_cause->kind ==
	      PipelineInfrastructureFailureKind::retention_limit);
	CHECK(below_cause->requested == source_charge);
	CHECK(below_cause->available == source_charge - 1U);

	options.retention.max_bytes = source_charge;
	auto admitted = run();
	REQUIRE_FALSE(admitted);
	CHECK(evaluations > 0);
	CHECK(admitted.error().location().stage == PipelineStage::materialization);
	auto const& evidence = admitted.error().available_evidence();
	REQUIRE(evidence);
	REQUIRE(evidence->source);
	auto const* source =
			std::get_if<FunctionSourceEvidence<double>>(&*evidence->source);
	REQUIRE(source);
	CHECK(source->approximation.termination() ==
	      remez::RemezTermination::Certified);
}

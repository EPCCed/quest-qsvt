#include <qsp_solver.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <hpx/modules/executors.hpp>

#include <limits>
#include <memory>
#include <variant>

using namespace qsp_tools;
using namespace qsp_tools::solvers;

namespace {
struct CountedRetentionFunction final {
	std::size_t* evaluations;
	bool quadratic{};
	template <typename Scalar>
	auto operator()(Scalar const& x) const -> Scalar {
		++*evaluations;
		return quadratic ? Scalar{x * x / Scalar{4}} : Scalar{x / Scalar{4}};
	}
};
}  // namespace

TEST_CASE("Function source retention is admitted before Remez production",
          "[unit][qsp_solver][remez][function_retention]") {
	auto evaluations = std::size_t{};
	auto options = PipelineOptions<double>{};
	options.retention = {.source = true, .max_bytes = 0};
	// The degree-one report completes before this materialization boundary.
	options.preparation.max_coefficients = 1;
	auto run = [&] {
		evaluations = 0;
		auto request = make_function_phase_request<double>(
				CountedRetentionFunction{&evaluations}, 1,
				critical_point::interval_t<double>{-1.0, 1.0}, options);
		REQUIRE(request);
		return run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));
	};
	auto denied = run();
	REQUIRE_FALSE(denied);
	CHECK(evaluations == 0);
	CHECK(denied.error().location().stage == PipelineStage::approximation);
	CHECK(denied.error().code() == PipelineFailureCode::resource_limit);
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
	auto retained_source = [&] {
		auto admitted = run();
		REQUIRE_FALSE(admitted);
		CHECK(evaluations > 0);
		CHECK(admitted.error().location().stage == PipelineStage::materialization);
		auto const* materialization_cause =
				std::get_if<PipelineInfrastructureFailure>(&admitted.error().cause());
		REQUIRE(materialization_cause);
		CHECK(materialization_cause->kind ==
		      PipelineInfrastructureFailureKind::coefficient_limit);
		CHECK(materialization_cause->requested == 2);
		CHECK(materialization_cause->available == 1);
		auto const& evidence = admitted.error().available_evidence();
		REQUIRE(evidence);
		REQUIRE(evidence->source);
		CHECK_FALSE(evidence->normalized_target);
		CHECK_FALSE(evidence->completion);
		return evidence->source;
	}();
	// The full report remains owned after the failed graph result is destroyed.
	auto const* source =
			std::get_if<FunctionSourceEvidence<double>>(&*retained_source);
	REQUIRE(source);
	CHECK(source->approximation.termination() ==
	      remez::RemezTermination::Certified);
	CHECK_THAT(source->approximation.polynomial().evaluate(0.5),
	           Catch::Matchers::WithinAbs(0.125, 1e-12));
	CHECK(source->approximation.upper_bound() <= 1e-12);
}

TEST_CASE("A nonconverged function report shares its retained source ownership",
          "[unit][qsp_solver][remez][function_retention]") {
	auto isolation = critical_point::RootIsolationConfig<double>::create(
			{.max_work_items = 0});
	REQUIRE(isolation);
	auto evaluations = std::size_t{};
	auto options = PipelineOptions<double>{};
	options.remez.max_iterations = 1;
	options.remez.root_isolation = *isolation;
	options.retention.source = true;
	auto request = make_function_phase_request<double>(
			CountedRetentionFunction{&evaluations, true}, 0,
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
	REQUIRE(cause->report);
	auto const& evidence = result.error().available_evidence();
	REQUIRE(evidence);
	REQUIRE(evidence->source);
	CHECK_FALSE(evidence->normalized_target);
	CHECK_FALSE(evidence->completion);
	auto const* source =
			std::get_if<FunctionSourceEvidence<double>>(&*evidence->source);
	REQUIRE(source);
	CHECK(std::addressof(*cause->report) ==
	      std::addressof(source->approximation));
	auto const& report = source->approximation;
	CHECK(report.termination() ==
	      remez::RemezTermination::StationaryIsolationIncomplete);
	CHECK_FALSE(report.proof_kind());
	REQUIRE(report.root_isolation());
	CHECK(report.root_isolation()->termination() ==
	      critical_point::IsolationTermination::Partial);
	CHECK(report.upper_bound() > 0.2);
	CHECK_THAT(report.polynomial().evaluate(0.0),
	           Catch::Matchers::WithinAbs(0.25, 1e-12));
}

TEST_CASE(
		"Function report retention is independent of the unused iteration cap",
		"[unit][qsp_solver][remez][function_retention][report_sizing]") {
	auto evaluations = std::size_t{};
	auto options = PipelineOptions<double>{};
	options.preparation.max_coefficients = 1;
	options.retention = {.source = true, .max_bytes = 0};
	auto run = [&] {
		evaluations = 0;
		auto request = make_function_phase_request<double>(
				CountedRetentionFunction{&evaluations}, 1,
				critical_point::interval_t<double>{-1.0, 1.0}, options);
		REQUIRE(request);
		return run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));
	};
	auto denied = run();
	REQUIRE_FALSE(denied);
	CHECK(evaluations == 0);
	auto const* cause =
			std::get_if<PipelineInfrastructureFailure>(&denied.error().cause());
	REQUIRE(cause);
	REQUIRE(cause->kind == PipelineInfrastructureFailureKind::retention_limit);
	auto const finite_report_charge = cause->requested;
	REQUIRE(finite_report_charge > 0);

	auto expect_source = true;
	SECTION("default retention omits the completed report") {
		options.retention = {};
		expect_source = false;
	}
	SECTION("explicit source retention with its exact finite report charge") {
		options.retention.max_bytes = finite_report_charge;
	}
	auto check_completed = [expect_source](PipelineResult<double> const& result) {
		REQUIRE_FALSE(result);
		CHECK(result.error().location().stage == PipelineStage::materialization);
		auto const* materialization_cause =
				std::get_if<PipelineInfrastructureFailure>(&result.error().cause());
		REQUIRE(materialization_cause);
		CHECK(materialization_cause->kind ==
		      PipelineInfrastructureFailureKind::coefficient_limit);
		CHECK(materialization_cause->requested == 2);
		CHECK(materialization_cause->available == 1);
		auto const& evidence = result.error().available_evidence();
		if (!expect_source) {
			CHECK_FALSE(evidence);
			return;
		}
		REQUIRE(evidence);
		REQUIRE(evidence->source);
		auto const* source =
				std::get_if<FunctionSourceEvidence<double>>(&*evidence->source);
		REQUIRE(source);
		CHECK(source->approximation.termination() ==
		      remez::RemezTermination::Certified);
		CHECK(source->approximation.iterations() == 1);
		CHECK_THAT(source->approximation.polynomial().evaluate(0.5),
		           Catch::Matchers::WithinAbs(0.125, 1e-12));
	};
	auto ordinary = run();
	check_completed(ordinary);
	auto const ordinary_evaluations = evaluations;
	REQUIRE(ordinary_evaluations > 0);

	// The callback certifies in iteration one, so neither its retained report
	// nor the selected retention cap grows with the unused iteration allowance.
	options.remez.max_iterations = std::numeric_limits<std::size_t>::max();
	auto large_allowance = run();
	CHECK(evaluations == ordinary_evaluations);
	check_completed(large_allowance);
}

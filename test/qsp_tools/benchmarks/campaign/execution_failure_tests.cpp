#include <catch2/catch_test_macros.hpp>
#include "../../nlft_bench_campaign.hpp"

namespace {
namespace bench = test::nlft_bench;
namespace solvers = qsp_tools::solvers;

template <solvers::PipelineRoute Route>
auto check_execution_failure_classification() -> void {
	auto polynomial = bench::monomial_poly{{bench::scalar_type{0.25, 0.0}}, 0};
	auto request = [&] {
		if constexpr (Route == solvers::PipelineRoute::phases)
			return solvers::make_polynomial_phase_request(polynomial);
		else
			return solvers::make_polynomial_control_request(polynomial);
	}();
	REQUIRE(request);
	auto result = solvers::run_qsp(qsp_tools::execution::SequencedExecutor{},
	                               std::move(*request));
	REQUIRE(result);
	auto original = result->numerical;
	auto const validate = [&](auto const& report) {
		if constexpr (Route == solvers::PipelineRoute::phases)
			return bench::validate_phase_report(report,
			                                    bench::poly_variant{polynomial});
		else
			return bench::validate_control_report(report,
			                                      bench::poly_variant{polynomial});
	};
	REQUIRE(validate(bench::CandidateSynthesisReport<Route>{*result, 1e-8}));
	// Public route values keep valid numerical output alongside a post-numerical
	// indexed failure. Classification must not silently count such a run as OK.
	result->execution_failure = solvers::PipelineExecutionFailure{
			{solvers::PipelineStage::report, 7},
			solvers::PipelineFailureCode::resource_limit,
			solvers::PipelineInfrastructureFailure{
					.kind =
							solvers::PipelineInfrastructureFailureKind::allocation_failure,
					.requested = 64,
					.available = 32}};
	auto checked =
			validate(bench::CandidateSynthesisReport<Route>{*result, 1e-8});
	REQUIRE_FALSE(checked);
	CHECK(checked.error().stage == "pipeline.report:7");
	CHECK(checked.error().code == "ResourceLimit:allocation_failure:64:32");
	CHECK_FALSE(checked.error().is_admission);
	CHECK(result->numerical == original);
	auto row = bench::ResultRow{};
	row.duration_ns = 100;
	row.median_ns = 100;
	row.mad_ns = 1;
	row.duration_samples_ns = {99, 100, 101};
	bench::finish_error(row, checked.error());
	CHECK(row.status == "error");
	CHECK(row.error_stage == checked.error().stage);
	CHECK(row.error_code == checked.error().code);
	CHECK_FALSE(row.duration_ns);
	CHECK_FALSE(row.median_ns);
	CHECK_FALSE(row.mad_ns);
	CHECK(row.duration_samples_ns.empty());
}

TEST_CASE("Campaign excludes execution-failed numerical phase results",
          "[unit][qsp][benchmark][execution-failure-classification]") {
	check_execution_failure_classification<solvers::PipelineRoute::phases>();
}
TEST_CASE("Campaign excludes execution-failed numerical control results",
          "[unit][qsp][benchmark][execution-failure-classification]") {
	check_execution_failure_classification<solvers::PipelineRoute::controls>();
}
}  // namespace

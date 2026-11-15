#include "reuse_retention_test_support.hpp"

#include <new>

using namespace qsp_pipeline_test::reuse_retention;

TEST_CASE(
		"Admitted-owner allocation rejection preserves previously committed bounds",
		"[unit][qsp][pipeline][reuse-retention][allocation]") {
	auto original = make_polynomial_control_request(target_polynomial());
	REQUIRE(original);
	auto admitted =
			admit_qsp(execution::SequencedExecutor{}, std::move(*original));
	REQUIRE(admitted);
	auto options = Options{};
	options.retention.source = true;
	options.retention.norm_bound = true;
	options.completion.max_grid_size = 1;
	auto request = make_admitted_control_request(*admitted, options);
	REQUIRE(request);
	auto result = run_qsp(execution::SequencedExecutor{}, std::move(*request));
	REQUIRE_FALSE(result);
	auto const& retained = result.error().available_evidence();
	REQUIRE(retained);
	REQUIRE(retained->norm_bound);
	REQUIRE_FALSE(retained->admitted_target);
	// Exercise the existing static ownership seam, separately from graph
	// scheduling: either allocation for the next owner must preserve the exact
	// envelope and its already-committed report, with no publication allocation.
	auto evidence = std::make_shared<PipelinePartialEvidence<Real>>(*retained);
	auto publication = std::make_shared<pipeline::PipelineEvidenceState<Real>>();
	publication->latest = evidence;
	auto state =
			pipeline::PipelineRetentionState<Real>{.policy = options.retention,
			                                       .evidence = evidence,
			                                       .publication = publication};
	for (auto const fail_at : {1U, 2U}) {
		auto calls = 0U;
		auto allocate =
				[&]<typename Value, typename... Arguments>(Arguments&&... arguments) {
					if (++calls == fail_at)
						throw std::bad_alloc{};
					return std::make_shared<Value>(std::forward<Arguments>(arguments)...);
				};
		auto rejected =
				pipeline::reserve_pipeline_artifact<AdmittedSynthesisTarget<Real>>(
						state, true, 0, allocate);
		REQUIRE_FALSE(rejected);
		CHECK(calls == fail_at);
		CHECK(rejected.error().code == PipelineFailureCode::resource_limit);
		CHECK(
				std::get<PipelineInfrastructureFailure>(rejected.error().cause).kind ==
				PipelineInfrastructureFailureKind::retention_allocation_failure);
		CHECK(rejected.error().evidence == evidence);
		CHECK(publication->latest == evidence);
		auto published = pipeline::public_failure<Real>(
				graph::IndexedFailure<pipeline::PipelineStageFailure<Real>>{
						{.stage = graph::StageId::norm, .index = 0},
						std::move(rejected.error())});
		CHECK(calls == fail_at);
		CHECK(published.available_evidence() == evidence);
		CHECK(published.available_evidence()->norm_bound == retained->norm_bound);
		CHECK(published.available_evidence()->normalized_target ==
		      retained->normalized_target);
		CHECK_FALSE(published.available_evidence()->admitted_target);
	}
}

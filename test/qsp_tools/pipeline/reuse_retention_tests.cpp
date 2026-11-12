#include "late_inverse_test_support.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <atomic>
#include <memory>
#include <new>

namespace {
using namespace qsp_tools;
using namespace qsp_tools::solvers;
using qsp_pipeline_test::Options;
using qsp_pipeline_test::Real;
using qsp_pipeline_test::Scalar;
namespace graph = qsp_tools::detail::graph_execution;
namespace pipeline = qsp_tools::solvers::detail;

struct NormStarts final {
	std::shared_ptr<std::atomic_size_t> count;
	auto operator()(graph::GraphEvent event) const noexcept -> void {
		if (event.kind == graph::GraphEventKind::task_start &&
		    event.subject.stage == graph::StageId::norm)
			count->fetch_add(1, std::memory_order_relaxed);
	}
};

auto target_polynomial() -> polynomial::Laurent<Scalar> {
	return polynomial::Laurent<Scalar>{{Scalar{0.125, 0.0}, Scalar{0.125, 0.0}},
	                                   0};
}
}  // namespace

TEST_CASE(
		"Reused completed bound survives rejection of the next retained owner",
		"[unit][qsp][pipeline][reuse-retention]") {
	auto const scheduled = GENERATE(false, true);
	CAPTURE(scheduled);
	qsp_pipeline_test::with_executor(scheduled, [&](auto executor) {
		auto original = make_polynomial_control_request(target_polynomial());
		REQUIRE(original);
		auto admitted = admit_qsp(executor, std::move(*original));
		REQUIRE(admitted);
		auto options = Options{};
		options.retention.source = true;
		options.retention.normalized_target = true;
		options.retention.norm_bound = true;
		options.retention.admitted_target = true;
		options.retention.max_bytes = 0;
		options.completion.max_grid_size = 1;
		auto starts = std::make_shared<std::atomic_size_t>();
		auto run = [&] {
			starts->store(0);
			auto request = make_admitted_control_request(*admitted, options);
			REQUIRE(request);
			return pipeline::submit_qsp_observed(
								 executor, std::move(*request),
								 graph::RootDescriptor{.domain = 7, .attempt = 0, .route = 1},
								 1, 1, NormStarts{starts})
			    .get();
		};
		// Discover the actual cumulative source, target and completed-bound
		// charges; no historical envelope size is baked into the fixture.
		for (int owner = 0; owner < 3; ++owner) {
			auto result = run();
			REQUIRE_FALSE(result);
			auto const* cause =
					std::get_if<PipelineInfrastructureFailure>(&result.error().cause());
			REQUIRE(cause);
			REQUIRE(cause->kind ==
			        PipelineInfrastructureFailureKind::retention_limit);
			REQUIRE(cause->requested > options.retention.max_bytes);
			CHECK(starts->load() == 0);
			options.retention.max_bytes = cause->requested;
		}
		auto capped = run();
		REQUIRE_FALSE(capped);
		CHECK(capped.error().location().stage == PipelineStage::norm);
		CHECK(capped.error().code() == PipelineFailureCode::resource_limit);
		auto const* cause =
				std::get_if<PipelineInfrastructureFailure>(&capped.error().cause());
		REQUIRE(cause);
		CHECK(cause->kind == PipelineInfrastructureFailureKind::retention_limit);
		CHECK(cause->available == options.retention.max_bytes);
		REQUIRE(cause->requested > cause->available);
		CHECK(starts->load() == 0);
		auto const& evidence = capped.error().available_evidence();
		REQUIRE(evidence);
		CHECK(evidence->source.get() == &admitted->source());
		CHECK(evidence->normalized_target.get() == &admitted->polynomial());
		CHECK(evidence->admitted_gap_lower_bound == admitted->gap_lower_bound());
		CHECK_FALSE(evidence->admitted_target);
		CHECK_FALSE(evidence->completion);
		CHECK(evidence->norm_bound != nullptr);
		if (evidence->norm_bound) {
			CHECK(evidence->norm_bound->upper_bound() ==
			      admitted->norm_enclosure().upper_bound());
			CHECK(evidence->norm_bound->work().total_work_units() ==
			      admitted->norm_enclosure().work().total_work_units());
			CHECK(evidence->norm_bound->center() == Scalar{});
			CHECK(evidence->norm_bound->radius() == 1.0);
		}
		auto const all_owners = cause->requested;
		--options.retention.max_bytes;
		auto below_bound = run();
		REQUIRE_FALSE(below_bound);
		REQUIRE(below_bound.error().available_evidence());
		CHECK_FALSE(below_bound.error().available_evidence()->norm_bound);
		CHECK(starts->load() == 0);
		options.retention.max_bytes = all_owners;
		auto complete_owners = run();
		REQUIRE_FALSE(complete_owners);
		CHECK(complete_owners.error().location().stage ==
		      PipelineStage::completion);
		CHECK(starts->load() == 0);
		REQUIRE(complete_owners.error().available_evidence());
		CHECK(complete_owners.error().available_evidence()->norm_bound != nullptr);
		CHECK(complete_owners.error().available_evidence()->admitted_target !=
		      nullptr);
	});
}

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

#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <limits>
#include <memory>
#include <utility>
#include <variant>

namespace {

using namespace qsp_pipeline_test;
using namespace qsp_tools::solvers;
namespace graph = qsp_tools::detail::graph_execution;

// Obtain completed upstream artifacts through the supported public request.
// The private tail seam supplies only faults that cannot be forced naturally.
auto completed_input(int degree = 1)
		-> std::shared_ptr<detail::ReflectionInput<Real>> {
	auto options = Options{};
	options.collect_fast_diagnostic = false;
	options.retention = {
			.source = true, .normalized_target = true, .completion = true};
	options.nlft.max_resident_bytes = 1;
	auto coefficients = Eigen::VectorX<Scalar>::Zero(degree + 1).eval();
	coefficients(degree) = Scalar{0.25, 0.0};
	auto request = make_polynomial_phase_request(
			Polynomial{std::move(coefficients), 0}, options);
	REQUIRE(request);
	auto result = run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE_FALSE(result);
	auto const& evidence = result.error().available_evidence();
	REQUIRE(evidence);
	REQUIRE(evidence->source);
	REQUIRE(evidence->normalized_target);
	REQUIRE(evidence->completion);
	options.nlft = {};
	return std::make_shared<detail::ReflectionInput<Real>>(
			detail::ReflectionInput<Real>{
					.prepared = {
							.source = evidence->source,
							.target = *evidence->normalized_target,
							.options = options,
							.retention = {
									.policy = options.retention,
									.evidence = std::make_shared<PipelinePartialEvidence<Real>>(
											*evidence)}},
					.completion = evidence->completion});
}

TEST_CASE("Inverse placement rejection preserves completion and admitted plan",
          "[unit][qsp][pipeline][evidence][inverse-late][placement]") {
	// A multi-node plan is needed to overflow a placement range. A two-entry
	// serial plan has only ordinal zero and accepts every representable base.
	auto input = completed_input(2048);
	auto const retained = input->prepared.retention.evidence;
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0x1a7eU}});
	REQUIRE(context);
	auto root = detail::submit_gamma_graph(
			*context, std::move(input), std::numeric_limits<std::size_t>::max());
	auto failed = root.task.get();
	REQUIRE_FALSE(failed);
	auto failure = detail::public_failure<Real>(std::move(failed.error()));
	CHECK(failure.location() == PipelineFailureLocation{
			.stage = PipelineStage::inverse_nlft, .index = 0});
	CHECK(failure.code() == PipelineFailureCode::resource_limit);
	CHECK(std::get<qsp_tools::nlft::Error>(failure.cause()) ==
	      qsp_tools::nlft::Error::ResourceLimit);
	REQUIRE(failure.available_evidence());
	CHECK(failure.available_evidence() == retained);
	REQUIRE(failure.available_evidence()->nlft);
	CHECK(failure.available_evidence()->nlft->coefficient_count == 2049);
	CHECK_FALSE(failure.available_evidence()->nlft->final_telemetry);
	CHECK(failure.available_evidence()->completion == retained->completion);
	CHECK(failure.available_evidence()->admitted_gap_lower_bound ==
	      retained->completion->admission().gap_lower_bound());
}

TEST_CASE("Exceptional inverse root retains committed evidence after drainage",
          "[unit][qsp][pipeline][evidence][inverse-late][infrastructure]") {
	using Report = PipelineReport<Real>;
	using Failure = detail::PipelineStageFailure<Real>;
	auto input = completed_input();
	auto retained = input->prepared.retention.evidence;
	auto evidence = std::make_shared<detail::PipelineEvidenceState<Real>>();
	evidence->latest = retained;
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0x1a7e2U}});
	REQUIRE(context);
	auto const root = graph::NodeId{
			.stage = graph::StageId::inverse_nlft, .index = 7};
	auto seal = detail::make_pipeline_root_seal<Real>(*context, root, evidence);
	auto held = context->begin_activity();
	auto source = hpx::promise<graph::NodeResult<Report, Failure>>{};
	detail::bind_pipeline_root<Real>({root, source.get_future()}, seal.state,
	                                 seal.construction);
	source.set_exception(std::make_exception_ptr(std::bad_alloc{}));
	CHECK_FALSE(seal.public_result.is_ready());
	input.reset();
	held.complete();
	auto result = seal.public_result.get();
	REQUIRE_FALSE(result);
	CHECK(result.error().location() == PipelineFailureLocation{
			.stage = PipelineStage::inverse_nlft, .index = 7});
	CHECK(result.error().code() == PipelineFailureCode::resource_limit);
	CHECK(std::get<PipelineInfrastructureFailure>(result.error().cause()).kind ==
	      PipelineInfrastructureFailureKind::allocation_failure);
	REQUIRE(result.error().available_evidence());
	CHECK(result.error().available_evidence() == retained);
	CHECK(result.error().available_evidence()->source == retained->source);
	CHECK(result.error().available_evidence()->normalized_target ==
	      retained->normalized_target);
	CHECK(result.error().available_evidence()->completion == retained->completion);
}

}  // namespace

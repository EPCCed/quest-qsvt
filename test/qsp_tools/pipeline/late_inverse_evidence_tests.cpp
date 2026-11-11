#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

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
auto completed_input(int degree = 1, bool controls = false)
		-> std::shared_ptr<detail::ReflectionInput<Real>> {
	auto options = Options{};
	options.collect_fast_diagnostic = false;
	options.retention = {
			.source = true, .normalized_target = true, .completion = true};
	options.nlft.max_resident_bytes = 1;
	auto coefficients = Eigen::VectorX<Scalar>::Zero(degree + 1).eval();
	coefficients(degree) = Scalar{0.25, 0.0};
	auto polynomial = Polynomial{std::move(coefficients), 0};
	auto result = [&]() {
		if (controls) {
			auto request = make_polynomial_control_request(polynomial, options);
			REQUIRE(request);
			return run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));
		}
		auto request = make_polynomial_phase_request(polynomial, options);
		REQUIRE(request);
		return run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));
	}();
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

template <typename Context, typename Submission>
auto publish_inverse_failure(
		Context const& context,
		std::shared_ptr<detail::ReflectionInput<Real>> input,
		Submission submission) -> hpx::future<Result> {
	using Failure = detail::PipelineStageFailure<Real>;
	auto const planner = graph::NodeId{
			.stage = graph::StageId::inverse_nlft, .index = 0};
	auto seal = detail::make_pipeline_root_seal<Real>(context, planner);
	seal.state->evidence->latest = input->prepared.retention.evidence;
	input->prepared.retention.publication = seal.state->evidence;
	auto inverse = graph::dataflow_subgraph(
			context, planner, graph::SemanticNode::nlft_inverse_upper,
			graph::IndexedNodeTask<std::shared_ptr<detail::ReflectionInput<Real>>,
			                       Failure>{
					{.stage = graph::StageId::completion, .index = 0},
					hpx::make_ready_future(graph::NodeResult<
							std::shared_ptr<detail::ReflectionInput<Real>>, Failure>{
							std::move(input)})},
			[context, submission = std::move(submission)](auto&& ready) mutable {
				return detail::submit_gamma_graph(context, std::move(ready), 1,
				                                  std::move(submission)).task;
			});
	auto const report_node = graph::NodeId{
			.stage = graph::StageId::report_seal, .index = 0};
	auto report = graph::dataflow_leaf(
			context, report_node, graph::SemanticNode::report_seal, 0,
			graph::IndexedNodeTask<detail::ReflectionReady<Real>, Failure>{
					{.stage = graph::StageId::reconstruction, .index = 1},
					std::move(inverse)},
			[](detail::ReflectionReady<Real>&&) -> std::expected<PipelineReport<Real>, Failure> {
				// A successful inverse is not an outcome of these fault cases.
				return std::unexpected(detail::map_nlft_failure<Real>(
						qsp_tools::nlft::Error::InvalidInput));
			});
	detail::bind_pipeline_root<Real>({report_node, std::move(report)}, seal.state,
	                                 seal.construction);
	return std::move(seal.public_result);
}

struct RejectedInverseSubmission final {
	bool allocation_failure{};

	template <typename Context, typename ScalarType>
	auto operator()(Context const&, qsp_tools::nlft::details::NlftPlan,
	                qsp_tools::polynomial::Laurent<ScalarType>,
	                qsp_tools::polynomial::Laurent<ScalarType>,
	                detail::nlft_graph::PlanNodePlacement) const
			-> std::expected<detail::nlft_graph::InverseGraphSubmission<ScalarType>,
			                 qsp_tools::nlft::Error> {
		if (allocation_failure) {
			throw std::bad_alloc{};
		}
		return std::unexpected(qsp_tools::nlft::Error::ResourceLimit);
	}
};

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

TEST_CASE("Inverse setup rejection keeps upstream evidence and admitted plan",
          "[unit][qsp][pipeline][evidence][inverse-late][setup]") {
	auto const controls = GENERATE(false, true);
	auto const allocation = GENERATE(false, true);
	CAPTURE(controls, allocation);
	auto input = completed_input(1, controls);
	auto const retained = input->prepared.retention.evidence;
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0x1a7e3U}});
	REQUIRE(context);
	auto result = publish_inverse_failure(
			*context, std::move(input), RejectedInverseSubmission{allocation}).get();
	REQUIRE_FALSE(result);
	CHECK(result.error().location() == PipelineFailureLocation{
			.stage = PipelineStage::inverse_nlft, .index = 0});
	CHECK(result.error().code() == PipelineFailureCode::resource_limit);
	if (allocation) {
		CHECK(std::get<PipelineInfrastructureFailure>(result.error().cause()).kind ==
		      PipelineInfrastructureFailureKind::allocation_failure);
	} else {
		CHECK(std::get<qsp_tools::nlft::Error>(result.error().cause()) ==
		      qsp_tools::nlft::Error::ResourceLimit);
	}
	REQUIRE(result.error().available_evidence());
	CHECK(result.error().available_evidence() == retained);
	REQUIRE(retained->nlft);
	CHECK(retained->nlft->coefficient_count == 2);
	CHECK_FALSE(retained->nlft->final_telemetry);
	CHECK(retained->source);
	CHECK(retained->normalized_target);
	CHECK(retained->completion);
	CHECK(retained->admitted_gap_lower_bound ==
	      retained->completion->admission().gap_lower_bound());
}

}  // namespace

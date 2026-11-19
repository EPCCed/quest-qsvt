#include "late_inverse_test_support.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <memory>
#include <utility>
#include <variant>

namespace qsp_pipeline_test {

using namespace qsp_tools::solvers;

template <PipelineRoute Route>
auto submit_plan_rejection(
		qsp_tools::detail::graph_execution::GraphContext<
				hpx::execution::sequenced_executor,
				qsp_tools::detail::graph_execution::NoopObserver> const& context,
		std::shared_ptr<detail::PipelineEvidenceState<Real>> publication)
		-> detail::PipelineNodeTask<Real, PipelineSynthesisValue<Real, Route>> {
	auto options = Options{};
	options.retention = {
			.source = true, .normalized_target = true, .completion = true};
	options.nlft.max_resident_bytes = 1;
	auto polynomial = Polynomial{{Scalar{}, Scalar{0.25, 0.0}}, 0};
	auto request = [&] {
		if constexpr (Route == PipelineRoute::controls)
			return make_polynomial_control_request(polynomial, options);
		else
			return make_polynomial_phase_request(polynomial, options);
	}();
	REQUIRE(request);
	return detail::PipelineBuilder<
			std::remove_cvref_t<decltype(*request)>>::submit(context,
			                                                 std::move(*request),
			                                                 std::move(publication));
}

template auto submit_plan_rejection<PipelineRoute::phases>(
		qsp_tools::detail::graph_execution::GraphContext<
				hpx::execution::sequenced_executor,
				qsp_tools::detail::graph_execution::NoopObserver> const&,
		std::shared_ptr<detail::PipelineEvidenceState<Real>>)
		-> detail::PipelineNodeTask<Real, PhaseSynthesisResult<Real>>;
template auto submit_plan_rejection<PipelineRoute::controls>(
		qsp_tools::detail::graph_execution::GraphContext<
				hpx::execution::sequenced_executor,
				qsp_tools::detail::graph_execution::NoopObserver> const&,
		std::shared_ptr<detail::PipelineEvidenceState<Real>>)
		-> detail::PipelineNodeTask<Real, ControlSynthesisResult<Real>>;

// Obtain completed upstream artifacts through the supported public request.
// The private tail seam supplies only faults that cannot be forced naturally.
template <PipelineRoute Route>
auto completed_input_for_route(int degree)
		-> std::shared_ptr<detail::ReflectionInput<Real>> {
	auto options = Options{};
	options.retention = {
			.source = true, .normalized_target = true, .completion = true};
	options.nlft.max_resident_bytes = 1;
	auto coefficients = Eigen::VectorX<Scalar>::Zero(degree + 1).eval();
	coefficients(degree) = Scalar{0.25, 0.0};
	auto polynomial = Polynomial{std::move(coefficients), 0};
	auto request = [&] {
		if constexpr (Route == PipelineRoute::controls)
			return make_polynomial_control_request(polynomial, options);
		else
			return make_polynomial_phase_request(polynomial, options);
	}();
	REQUIRE(request);
	auto result =
			run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE_FALSE(result);
	auto const& evidence = result.error().available_evidence();
	REQUIRE(evidence);
	REQUIRE(evidence->source);
	REQUIRE(evidence->normalized_target);
	REQUIRE(evidence->completion);
	options.nlft = {};
	return std::make_shared<detail::ReflectionInput<Real>>(
			detail::ReflectionInput<Real>{
					.prepared = {.source = evidence->source,
					             .target = *evidence->normalized_target,
					             .options = options,
					             .retention =
					                 {.policy = options.retention,
					                  .evidence =
					                      std::make_shared<PipelinePartialEvidence<Real>>(
																		*evidence)}},
					.completion = evidence->completion});
}

auto completed_input(int degree, bool controls)
		-> std::shared_ptr<detail::ReflectionInput<Real>> {
	return controls ? completed_input_for_route<PipelineRoute::controls>(degree)
	                : completed_input_for_route<PipelineRoute::phases>(degree);
}

}  // namespace qsp_pipeline_test

namespace {

using namespace qsp_pipeline_test;
using namespace qsp_tools::solvers;
namespace graph = qsp_tools::detail::graph_execution;

struct RejectedInverseSubmission final {
	bool allocation_failure{};

	template <typename Context, typename ScalarType>
	auto operator()(Context const&,
	                qsp_tools::nlft::details::NlftPlan,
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

TEST_CASE("Exceptional inverse root retains committed evidence after drainage",
          "[unit][qsp][pipeline][evidence][inverse-late][infrastructure]") {
	using Report = PhaseSynthesisResult<Real>;
	using Failure = detail::PipelineStageFailure<Real>;
	auto input = completed_input();
	auto retained = input->prepared.retention.evidence;
	auto evidence = std::make_shared<detail::PipelineEvidenceState<Real>>();
	evidence->latest = retained;
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0x1a7e2U}});
	REQUIRE(context);
	auto const root =
			graph::NodeId{.stage = graph::StageId::inverse_nlft, .index = 7};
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
	CHECK(result.error().location() ==
	      PipelineFailureLocation{.stage = PipelineStage::inverse_nlft,
	                              .index = 7});
	CHECK(result.error().code() == PipelineFailureCode::resource_limit);
	CHECK(std::get<PipelineInfrastructureFailure>(result.error().cause()).kind ==
	      PipelineInfrastructureFailureKind::allocation_failure);
	REQUIRE(result.error().available_evidence());
	CHECK(result.error().available_evidence() == retained);
	CHECK(result.error().available_evidence()->source == retained->source);
	CHECK(result.error().available_evidence()->normalized_target ==
	      retained->normalized_target);
	CHECK(result.error().available_evidence()->completion ==
	      retained->completion);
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
	auto result = publish_inverse_failure(*context, std::move(input),
	                                      RejectedInverseSubmission{allocation})
	                  .get();
	REQUIRE_FALSE(result);
	CHECK(result.error().location() ==
	      PipelineFailureLocation{.stage = PipelineStage::inverse_nlft,
	                              .index = 0});
	CHECK(result.error().code() == PipelineFailureCode::resource_limit);
	if (allocation) {
		CHECK(
				std::get<PipelineInfrastructureFailure>(result.error().cause()).kind ==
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

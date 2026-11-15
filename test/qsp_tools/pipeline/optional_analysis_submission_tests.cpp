#include "late_inverse_test_support.hpp"

#include <catch2/catch_test_macros.hpp>

namespace {
using namespace qsp_pipeline_test;
using namespace qsp_tools::solvers;
namespace graph = qsp_tools::detail::graph_execution;

struct DeferredPhaseCertificate final {
	std::shared_ptr<hpx::promise<void>> entered;
	hpx::shared_future<void> release;

	auto operator()(std::span<Real const> phases,
	                qsp_tools::polynomial::Laurent<Scalar> const& target,
	                direct_certificate::Options const& options) const {
		entered->set_value();
		release.get();
		return direct_certificate::certify_phases<Real>(phases, target, options);
	}
};

struct RejectAnalysisRecovery final {
	template <typename Context, typename Function, typename Task>
	auto operator()(Context const& context,
	                Function&& function,
	                Task&& task) const
			-> decltype(hpx::dataflow(context.executor(),
			                          std::forward<Function>(function),
			                          std::forward<Task>(task))) {
		throw std::bad_alloc{};
	}
};

TEST_CASE(
		"Analysis recovery submission drains before collecting completed "
		"certificate",
		"[unit][qsp][pipeline][analysis-submission][phase][scheduled]") {
	auto options = Options{};
	options.retention.admitted_target = true;
	auto request = make_polynomial_phase_request(
			Polynomial{{Scalar{}, Scalar{0.25, 0.0}}, 0}, options);
	REQUIRE(request);
	auto numerical =
			run_qsp(qsp_tools::execution::SequencedExecutor{}, std::move(*request));
	REQUIRE(numerical);
	REQUIRE(numerical->retained->admitted_target);
	{
		auto runtime = RuntimeOwner{};
		auto executor = hpx::run_as_hpx_thread([] {
			return qsp_tools::execution::make_scheduled_executor(
					hpx::resource::get_thread_pool("default"));
		});
		auto context = graph::make_graph_context(
				executor, graph::GraphDescriptor{.graph_id = graph::GraphId{0xa81U}});
		REQUIRE(context);
		auto seal = detail::make_pipeline_root_seal<Real>(
				*context, {graph::StageId::lowering, 1});
		auto retained =
				std::make_shared<PipelinePartialEvidence<Real>>(*numerical->retained);
		seal.state->evidence->latest = retained;
		options.analysis.phase_certificate = true;
		auto prepared = detail::PipelineAdmittedTargetFactory::prepare(
				*numerical->retained->admitted_target, options, seal.state->evidence);
		REQUIRE(prepared);
		prepared->retention.evidence = retained;
		seal.state->evidence->latest = retained;
		auto input = std::make_shared<detail::ReflectionInput<Real>>(
				detail::ReflectionInput<Real>{.prepared = std::move(*prepared)});
		auto data = std::make_shared<detail::ReflectionData<Real>>(
				detail::ReflectionData<Real>{.input = std::move(input)});
		auto state = detail::PipelineNumericalState<Real, PipelineRoute::phases>{
				.reflection = std::move(data), .value = *numerical};
		state.value.retained = retained;
		auto entered = std::make_shared<hpx::promise<void>>();
		auto began = entered->get_future();
		auto release = hpx::promise<void>{};
		auto analysis = detail::submit_phase_analysis(
				*context, std::move(state),
				DeferredPhaseCertificate{entered, release.get_future().share()},
				RejectAnalysisRecovery{});
		began.get();
		auto fallback = analysis.task.get();
		REQUIRE(fallback);
		REQUIRE(fallback->value.analysis.phase_certificate);
		REQUIRE_FALSE(fallback->value.analysis.phase_certificate->has_value());
		CHECK(fallback->value.analysis.phase_certificate->error().location ==
		      PipelineFailureLocation{PipelineStage::lowering, 1});
		// The blocked producer owns this slot; recovery must not write it.
		CHECK_FALSE(retained->phase_certificate);
		auto root = detail::PipelineNodeTask<Real>{
				{graph::StageId::report_seal, 0},
				hpx::make_ready_future(
						graph::NodeResult<PhaseSynthesisResult<Real>,
						                  detail::PipelineStageFailure<Real>>{
								std::move(fallback->value)})};
		detail::bind_pipeline_root(std::move(root), seal.state, seal.construction);
		CHECK_FALSE(seal.public_result.is_ready());
		release.set_value();
		auto result = seal.public_result.get();
		REQUIRE(result);
		REQUIRE(result->analysis.phase_certificate);
		REQUIRE(result->analysis.phase_certificate->has_value());
		REQUIRE(result->analysis.execution_failure);
		CHECK(result->analysis.execution_failure->location ==
		      PipelineFailureLocation{PipelineStage::lowering, 1});
		CHECK(std::get<PipelineInfrastructureFailure>(
							result->analysis.execution_failure->cause)
		          .kind == PipelineInfrastructureFailureKind::allocation_failure);
		REQUIRE(result->retained->analysis_execution_failure);
		CHECK(result->retained->analysis_execution_failure->location ==
		      result->analysis.execution_failure->location);
		CHECK(result->analysis.phase_certificate->value().numerical() ==
		      numerical->numerical);
		CHECK(result->analysis.phase_certificate->value().target().coeffs_dense() ==
		      numerical->retained->admitted_target->polynomial().coeffs_dense());
	}
}
}  // namespace

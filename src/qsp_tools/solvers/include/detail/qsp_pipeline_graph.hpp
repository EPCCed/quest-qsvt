#pragma once

#include "detail/graph_publication.hpp"
#include "detail/remez_resources.hpp"
#include "nlft.hpp"
#include "qsp_pipeline_nodes.hpp"
#include "weiss.hpp"

#include <hpx/modules/async_combinators.hpp>
#include <hpx/modules/executors.hpp>
#include <hpx/modules/futures.hpp>

#include <algorithm>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

/** @cond INTERNAL */
namespace qsp_tools::solvers::detail {

namespace nlft_graph = nlft::details::nlft_graph_implementation;

template <PipelineReal Real, typename Value = PhaseSynthesisResult<Real>>
using PipelineNodeTask =
		graph::IndexedNodeTask<Value, PipelineStageFailure<Real>>;

struct PipelineFailureAccess final {
	template <PipelineReal Real>
	static auto attach_completion_progress(
			PipelineFailure<Real>& failure,
			std::optional<weiss::CompletionProgress<Real>> const& progress) noexcept
			-> void {
		if (progress)
			failure.completion_progress_ = progress;
	}
	template <PipelineReal Real>
	static auto retain_if_absent(
			PipelineFailure<Real>& failure,
			std::shared_ptr<PipelinePartialEvidence<Real>> const& evidence) noexcept
			-> void {
		if (!failure.evidence_) {
			failure.evidence_ = evidence;
		}
	}
};

[[nodiscard]] constexpr auto pipeline_stage(graph::StageId stage) noexcept
		-> PipelineStage {
	switch (stage) {
		case graph::StageId::validation:
			return PipelineStage::validation;
		case graph::StageId::approximation:
			return PipelineStage::approximation;
		case graph::StageId::materialization:
			return PipelineStage::materialization;
		case graph::StageId::preparation:
			return PipelineStage::preparation;
		case graph::StageId::normalization:
			return PipelineStage::normalization;
		case graph::StageId::norm:
			return PipelineStage::norm;
		case graph::StageId::completion:
			return PipelineStage::completion;
		case graph::StageId::inverse_nlft:
			return PipelineStage::inverse_nlft;
		case graph::StageId::reconstruction:
			return PipelineStage::reconstruction;
		case graph::StageId::lowering:
			return PipelineStage::lowering;
		case graph::StageId::report_seal:
			return PipelineStage::report;
	}
	return PipelineStage::report;
}

[[nodiscard]] constexpr auto map_infrastructure_kind(
		graph::InfrastructureFailureKind kind) noexcept
		-> PipelineInfrastructureFailureKind {
	switch (kind) {
		case graph::InfrastructureFailureKind::workspace_limit:
			return PipelineInfrastructureFailureKind::workspace_limit;
		case graph::InfrastructureFailureKind::invalid_block_policy:
			return PipelineInfrastructureFailureKind::invalid_block_policy;
		case graph::InfrastructureFailureKind::index_overflow:
			return PipelineInfrastructureFailureKind::index_overflow;
		case graph::InfrastructureFailureKind::floating_environment_capture:
			return PipelineInfrastructureFailureKind::floating_environment_capture;
		case graph::InfrastructureFailureKind::floating_environment_install:
			return PipelineInfrastructureFailureKind::floating_environment_install;
		case graph::InfrastructureFailureKind::floating_environment_restore:
			return PipelineInfrastructureFailureKind::floating_environment_restore;
		case graph::InfrastructureFailureKind::allocation_failure:
			return PipelineInfrastructureFailureKind::allocation_failure;
		case graph::InfrastructureFailureKind::length_error:
			return PipelineInfrastructureFailureKind::length_error;
		case graph::InfrastructureFailureKind::unexpected_exception:
			return PipelineInfrastructureFailureKind::unexpected_exception;
	}
	return PipelineInfrastructureFailureKind::unexpected_exception;
}

[[nodiscard]] constexpr auto infrastructure_code(
		graph::InfrastructureFailureKind kind) noexcept -> PipelineFailureCode {
	switch (kind) {
		case graph::InfrastructureFailureKind::workspace_limit:
		case graph::InfrastructureFailureKind::index_overflow:
		case graph::InfrastructureFailureKind::allocation_failure:
		case graph::InfrastructureFailureKind::length_error:
			return PipelineFailureCode::resource_limit;
		case graph::InfrastructureFailureKind::floating_environment_capture:
		case graph::InfrastructureFailureKind::floating_environment_install:
		case graph::InfrastructureFailureKind::floating_environment_restore:
			return PipelineFailureCode::numerical_failure;
		case graph::InfrastructureFailureKind::invalid_block_policy:
		case graph::InfrastructureFailureKind::unexpected_exception:
			return PipelineFailureCode::executor_failure;
	}
	return PipelineFailureCode::executor_failure;
}

template <PipelineReal Real>
[[nodiscard]] auto public_failure(
		graph::IndexedFailure<PipelineStageFailure<Real>> failure)
		-> PipelineFailure<Real> {
	auto const location = PipelineFailureLocation{
			.stage = pipeline_stage(failure.node.stage), .index = failure.node.index};
	if (auto* body = failure.body_error(); body != nullptr) {
		return PipelineFailure<Real>{location, body->code, std::move(body->cause),
		                             std::move(body->evidence)};
	}
	auto const& infrastructure = *failure.infrastructure_error();
	return PipelineFailure<Real>{
			location, infrastructure_code(infrastructure.kind),
			PipelineInfrastructureFailure{
					.kind = map_infrastructure_kind(infrastructure.kind),
					.requested = infrastructure.requested,
					.available = infrastructure.available}};
}

template <PipelineReal Real>
[[nodiscard]] auto make_pipeline_infrastructure_failure(
		graph::NodeId node,
		graph::InfrastructureFailure const& cause) -> PipelineFailure<Real> {
	return PipelineFailure<Real>{
			{.stage = pipeline_stage(node.stage), .index = node.index},
			infrastructure_code(cause.kind),
			PipelineInfrastructureFailure{.kind = map_infrastructure_kind(cause.kind),
			                              .requested = cause.requested,
			                              .available = cause.available}};
}

template <PipelineReal Real>
[[nodiscard]] auto analysis_failure(
		PipelineFailure<Real> const& failure) noexcept
		-> PipelineAnalysisFailure<Real> {
	auto cause = std::visit(
			[](auto const& value) -> PipelineExecutionFailureCause {
				if constexpr (std::constructible_from<PipelineExecutionFailureCause,
				                                      decltype(value)>)
					return value;
				else
					return PipelineInfrastructureFailure{
							.kind = PipelineInfrastructureFailureKind::unexpected_exception};
			},
			failure.cause());
	return {failure.location(), failure.code(), std::move(cause)};
}

template <typename Failure>
auto retain_execution_failure(
		std::optional<PipelineExecutionFailure>& destination,
		Failure const& failure) noexcept -> void {
	static_assert(std::is_nothrow_copy_constructible_v<PipelineExecutionFailure>);
	if (!destination || failure.location < destination->location)
		destination.emplace(PipelineExecutionFailure{failure.location, failure.code,
		                                             failure.cause});
}

enum class PipelineResponseAnalysis : std::uint8_t {
	phase,
	reflection,
	total,
	diagnostic
};

template <
		PipelineRoute Route,
		PipelineResponseAnalysis Kind = Route == PipelineRoute::phases
		                                    ? PipelineResponseAnalysis::phase
		                                    : PipelineResponseAnalysis::reflection,
		typename Holder>
[[nodiscard]] auto& response_certificate_slot(Holder& holder) noexcept {
	if constexpr (Kind == PipelineResponseAnalysis::total)
		return holder.total_certificate;
	else if constexpr (Kind == PipelineResponseAnalysis::diagnostic)
		return holder.fast_diagnostic;
	else if constexpr (Kind == PipelineResponseAnalysis::phase)
		return holder.phase_certificate;
	else if constexpr (Route == PipelineRoute::phases &&
	                   requires { holder.phase_reflection_certificate; })
		return holder.phase_reflection_certificate;
	else
		return holder.reflection_certificate;
}

template <PipelineReal Real>
struct PipelinePublication {
	std::shared_ptr<PipelineEvidenceState<Real>> evidence;

	[[nodiscard]] static constexpr auto quiescence_failure_root(
			graph::NodeId fallback,
			graph::NodeId) noexcept -> graph::NodeId {
		return fallback;
	}

	[[nodiscard]] auto failure(graph::NodeId root,
	                           graph::InfrastructureFailure cause) const
			-> PipelineFailure<Real> {
		return make_pipeline_infrastructure_failure<Real>(root, cause);
	}

	[[nodiscard]] auto failure(
			graph::IndexedFailure<PipelineStageFailure<Real>> cause) const
			-> PipelineFailure<Real> {
		return public_failure<Real>(std::move(cause));
	}

	template <typename Value>
	auto after_drain(std::expected<Value, PipelineFailure<Real>>& result)
			const noexcept -> void {
		if constexpr (std::same_as<Value, PhaseSynthesisResult<Real>> ||
		              std::same_as<Value, ControlSynthesisResult<Real>>) {
			if (!result && evidence->latest) {
				auto const& retained = evidence->latest;
				auto const& numerical = [&]() -> auto const& {
					if constexpr (std::same_as<Value, PhaseSynthesisResult<Real>>)
						return retained->numerical_phases;
					else
						return retained->numerical_controls;
				}();
				if (numerical) {
					// All producers have drained. A completed output remains a numerical
					// success even if optional analysis or root translation failed.
					auto failure = analysis_failure(result.error());
					retain_execution_failure(retained->execution_failure, failure);
					static_assert(std::is_nothrow_move_constructible_v<Value>);
					result.emplace(Value{.numerical = numerical, .retained = retained});
				}
			}
		}
		if (!result) {
			PipelineFailureAccess::retain_if_absent(result.error(), evidence->latest);
			PipelineFailureAccess::attach_completion_progress(
					result.error(), evidence->completion_progress);
		} else if constexpr (requires { result->execution_failure; }) {
			constexpr auto route = std::same_as<Value, PhaseSynthesisResult<Real>>
			                           ? PipelineRoute::phases
			                           : PipelineRoute::controls;
			if (auto const& retained = evidence->latest; retained) {
				// Producers have drained. Only this finalizer can now reconcile the
				// completed slot with a locally recorded recovery-submission failure.
				if (result->execution_failure)
					retain_execution_failure(retained->execution_failure,
					                         *result->execution_failure);
				if (retained->execution_failure)
					retain_execution_failure(result->execution_failure,
					                         *retained->execution_failure);
				auto reconcile = [&](auto& completed, auto& published,
				                     bool selected) noexcept {
					using Outcome = std::remove_cvref_t<decltype(completed)>;
					static_assert(std::is_nothrow_copy_constructible_v<
												typename Outcome::value_type>);
					if (!completed && published)
						completed.emplace(*published);
					if (!completed && selected && result->execution_failure) {
						auto const& failure = *result->execution_failure;
						completed.emplace(std::unexpected(PipelineAnalysisFailure<Real>{
								failure.location, failure.code, failure.cause}));
					}
					if (completed)
						published.emplace(*completed);
				};
				auto const selection = evidence->selection;
				reconcile(response_certificate_slot<route>(*retained),
				          response_certificate_slot<route>(result->analysis),
				          route == PipelineRoute::phases ? selection.phase
				                                         : selection.reflection);
				if constexpr (route == PipelineRoute::phases) {
					reconcile(retained->total_certificate,
					          result->analysis.total_certificate, selection.total);
					reconcile(retained->phase_reflection_certificate,
					          result->analysis.reflection_certificate,
					          selection.reflection);
				}
				reconcile(retained->fast_diagnostic, result->analysis.fast_diagnostic,
				          selection.diagnostic);
			}
		}
	}
};

template <PipelineReal Real, typename Value = PhaseSynthesisResult<Real>>
using PipelineRootState =
		graph::publication::RootState<std::expected<Value, PipelineFailure<Real>>,
		                              PipelinePublication<Real>>;

using PipelineConstructionGuard = graph::publication::ConstructionGuard;

template <PipelineReal Real,
          graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          typename Value = PhaseSynthesisResult<Real>>
using PendingPipelineRootSeal = graph::publication::PendingRootSeal<
		std::expected<Value, PipelineFailure<Real>>,
		PipelinePublication<Real>>;

template <PipelineReal Real,
          typename Value = PhaseSynthesisResult<Real>,
          graph::GraphExecutor Executor,
          graph::GraphObserver Observer>
[[nodiscard]] auto make_pipeline_root_seal(
		graph::GraphContext<Executor, Observer> const& context,
		graph::NodeId fallback,
		std::shared_ptr<PipelineEvidenceState<Real>> evidence = {})
		-> PendingPipelineRootSeal<Real, Executor, Observer, Value> {
	return graph::publication::make_root_seal<
			std::expected<Value, PipelineFailure<Real>>>(
			context, fallback,
			PipelinePublication<Real>{
					.evidence = evidence
					                ? std::move(evidence)
					                : std::make_shared<PipelineEvidenceState<Real>>()});
}

template <PipelineReal Real, typename Value>
auto bind_pipeline_root(
		PipelineNodeTask<Real, Value> root,
		std::shared_ptr<PipelineRootState<Real, Value>> const& state,
		std::shared_ptr<PipelineConstructionGuard> const& construction) -> void {
	auto const root_node = root.node;
	try {
		graph::publication::bind_root(
				std::move(root), state, construction,
				graph::publication::ValueProjection<Value, PipelineFailure<Real>>{});
	} catch (...) {
		graph::publication::record_root_failure(
				state, construction, root_node,
				graph::implementation::classify_current_exception());
	}
}

template <PipelineReal Real,
          graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          typename Value>
[[nodiscard]] auto project_pipeline_root(
		graph::GraphContext<Executor, Observer> const& context,
		PipelineNodeTask<Real, Value> root)
		-> hpx::future<std::expected<Value, PipelineFailure<Real>>> {
	auto const root_node = root.node;
	auto seal = make_pipeline_root_seal<Real, Value>(context, root_node);
	bind_pipeline_root(std::move(root), seal.state, seal.construction);
	return std::move(seal.public_result);
}

template <typename Value, PipelineReal Real>
[[nodiscard]] auto body_failure_task(graph::NodeId node,
                                     PipelineStageFailure<Real> error)
		-> graph::IndexedNodeTask<Value, PipelineStageFailure<Real>> {
	using Result = graph::NodeResult<Value, PipelineStageFailure<Real>>;
	return {node, hpx::make_ready_future(Result{std::unexpected(
										graph::IndexedFailure<PipelineStageFailure<Real>>{
												node, std::move(error)})})};
}

template <PipelineReal Real>
[[nodiscard]] auto map_weiss_failure(weiss::Error cause)
		-> PipelineStageFailure<Real> {
	switch (cause) {
		case weiss::Error::InvalidConfiguration:
			return stage_failure<Real>(PipelineFailureCode::invalid_configuration,
			                           cause);
		case weiss::Error::InvalidInterpolationInput:
		case weiss::Error::NonFiniteInput:
		case weiss::Error::NonAnalyticPolynomial:
			return stage_failure<Real>(PipelineFailureCode::invalid_polynomial,
			                           cause);
		case weiss::Error::InvalidPolynomial:
			return stage_failure<Real>(PipelineFailureCode::non_contractive_target,
			                           cause);
		case weiss::Error::InsufficientContractivityMargin:
		case weiss::Error::NotConverged:
			return stage_failure<Real>(PipelineFailureCode::convergence_failure,
			                           cause);
		case weiss::Error::GridLimit:
		case weiss::Error::WorkspaceLimit:
		case weiss::Error::WorkLimit:
		case weiss::Error::ResourceOverflow:
		case weiss::Error::AllocationFailure:
			return stage_failure<Real>(PipelineFailureCode::resource_limit, cause);
		case weiss::Error::SupNormFailure:
		case weiss::Error::DirectedRoundingFailure:
		case weiss::Error::OutwardArithmeticFailure:
		case weiss::Error::NumericalInstability:
			return stage_failure<Real>(PipelineFailureCode::numerical_failure, cause);
	}
	return stage_failure<Real>(PipelineFailureCode::unknown_failure, cause);
}

template <PipelineReal Real>
[[nodiscard]] auto map_nlft_failure(nlft::Error cause)
		-> PipelineStageFailure<Real> {
	switch (cause) {
		case nlft::Error::ResourceLimit:
			return stage_failure<Real>(PipelineFailureCode::resource_limit, cause);
		case nlft::Error::InvalidInput:
		case nlft::Error::SizeMismatch:
			return stage_failure<Real>(PipelineFailureCode::invalid_polynomial,
			                           cause);
		case nlft::Error::MultiplyFailed:
		case nlft::Error::FftDomain:
			return stage_failure<Real>(PipelineFailureCode::numerical_failure, cause);
	}
	return stage_failure<Real>(PipelineFailureCode::unknown_failure, cause);
}

template <PipelineReal Real>
[[nodiscard]] auto map_direct_failure(direct_certificate::Failure cause)
		-> PipelineStageFailure<Real> {
	switch (cause) {
		case direct_certificate::Failure::WorkLimit:
		case direct_certificate::Failure::WorkspaceLimit:
		case direct_certificate::Failure::ResourceOverflow:
		case direct_certificate::Failure::AllocationFailure:
			return stage_failure<Real>(PipelineFailureCode::resource_limit, cause);
		case direct_certificate::Failure::InvalidInput:
			return stage_failure<Real>(PipelineFailureCode::numerical_failure, cause);
		case direct_certificate::Failure::SupportRange:
			return stage_failure<Real>(PipelineFailureCode::executor_failure, cause);
		case direct_certificate::Failure::FloatingEnvironment:
		case direct_certificate::Failure::OutwardArithmetic:
			return stage_failure<Real>(PipelineFailureCode::numerical_failure, cause);
	}
	return stage_failure<Real>(PipelineFailureCode::unknown_failure, cause);
}

template <PipelineReal Real>
struct ReflectionInput final {
	PreparedPipelineTarget<Real> prepared;
	std::shared_ptr<weiss::CompletionReport<std::complex<Real>> const> completion;
};

template <PipelineReal Real>
struct ReflectionData final {
	std::shared_ptr<ReflectionInput<Real>> input;
	std::shared_ptr<std::vector<std::complex<Real>> const>
			reflection_coefficients;
	PipelineNlftEvidence nlft;
};

template <PipelineReal Real>
struct ReflectionReady final {
	std::shared_ptr<ReflectionData<Real>> data;
};

template <PipelineReal Real>
struct ReflectionReleaseState final {
	std::shared_ptr<ReflectionData<Real>> data;
	std::shared_ptr<nlft::details::NlftWorkspace<std::complex<Real>>> workspace;
};

template <PipelineReal Real>
[[nodiscard]] auto prepared_partial(
		PreparedPipelineTarget<Real> const& prepared)
		-> std::shared_ptr<PipelinePartialEvidence<Real> const> {
	return prepared.retention.evidence;
}

[[nodiscard]] inline auto nlft_evidence(nlft::details::NlftPlan const& plan)
		-> PipelineNlftEvidence {
	auto const transforms = plan.transforms();
	auto const a_support = plan.a_support();
	auto const b_support = plan.b_support();
	return {.operation = PipelineNlftOperation::gamma,
	        .coefficient_count = plan.coefficient_count(),
	        .a_support = {a_support.first, a_support.last},
	        .b_support = {b_support.first, b_support.last},
	        .logical_work = plan.work(),
	        .requested_workspace_bytes = plan.requested_workspace_bytes(),
	        .admitted_workspace_bytes = plan.admitted_workspace_bytes(),
	        .known_resident_bytes = plan.known_resident_bytes(),
	        .node_count = plan.nodes().size(),
	        .dependency_count = plan.dependencies().size(),
	        .work_score_evaluations = plan.work_score_evaluations(),
	        .forward_transforms = transforms.forward,
	        .inverse_transforms = transforms.inverse,
	        .final_telemetry = std::nullopt};
}

template <PipelineReal Real>
[[nodiscard]] auto completion_attachment_node(weiss::Options const& options)
		-> std::expected<graph::NodeId, PipelineStageFailure<Real>> {
	auto constexpr completion_root_index = std::size_t{1};
	if (options.max_iterations == 0) {
		return std::unexpected(
				stage_failure<Real>(PipelineFailureCode::invalid_configuration,
				                    PipelineRequestFailure::invalid_stage_policy));
	}
	auto const attempt = weiss::details::completion_attempt_base(
			completion_root_index, options.max_iterations - 1U);
	auto const last =
			attempt ? checked_add(*attempt,
			                      weiss::details::completion_iteration_last_offset)
			        : std::nullopt;
	auto const attachment =
			last ? checked_add(*last, std::size_t{1}) : std::nullopt;
	if (!attachment) {
		return std::unexpected(resource_failure<Real>(
				PipelineInfrastructureFailureKind::index_overflow));
	}
	return graph::NodeId{.stage = graph::StageId::completion,
	                     .index = *attachment};
}

// An inconclusive norm enclosure needs accuracy relative to the admission
// threshold, including the initial coefficient baseline. Compute positive
// representable slack using directed arithmetic.
template <PipelineReal Real>
[[nodiscard]] auto admission_refinement_tolerance(
		polynomial::SupNormEnclosure<Real> const& enclosure,
		Real margin) -> std::expected<Real, weiss::Error> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding)
		return std::unexpected(weiss::Error::DirectedRoundingFailure);
	auto const tolerance = (Interval::point(Real{1}) - Interval::point(margin) -
	                        Interval::point(enclosure.lower_bound())) *
	                       Interval::point(Real{0.5});
	if (tolerance.is_empty() || !std::isfinite(tolerance.lower_unchecked()))
		return std::unexpected(weiss::Error::OutwardArithmeticFailure);
	return std::max(Real{}, tolerance.lower_unchecked());
}

template <PipelineRoute Route, PipelineReal Real>
[[nodiscard]] auto admit_normalized_target(
		PreparedPipelineTarget<Real> const& prepared)
		-> std::expected<AdmittedSynthesisTarget<Real>,
		                 PipelineStageFailure<Real>> {
	using Target = polynomial::Laurent<std::complex<Real>>;
	auto target = prepared.target_owner
	                  ? std::shared_ptr<Target const>{prepared.target_owner,
	                                                  &**prepared.target_owner}
	                  : std::make_shared<Target const>(prepared.target);
	auto input = polynomial::make_certified_disc_norm_input(
			*target, std::complex<Real>{}, Real{1});
	if (!input) {
		auto failure = map_weiss_failure<Real>(
				weiss::details::map_sup_norm_failure(input.error()));
		failure.evidence = prepared_partial(prepared);
		return std::unexpected(std::move(failure));
	}
	auto options = polynomial::SupNormOptions<Real>{};
	options.maximum_grid_size = prepared.options.norm.max_grid_size;
	options.maximum_workspace_bytes = prepared.options.norm.max_workspace_bytes;
	// The mandatory coefficient baseline is rigorous even when no adaptive
	// work is admitted. Only an inconclusive baseline reaches refinement.
	options.maximum_adaptive_work = 0;
	auto config = polynomial::SupNormConfig<Real>::create(options);
	if (!config) {
		auto failure = map_weiss_failure<Real>(
				weiss::details::map_sup_norm_failure(config.error()));
		failure.evidence = prepared_partial(prepared);
		return std::unexpected(std::move(failure));
	}
	auto enclosure = polynomial::certify_sup_norm_on_disc(*input, *config);
	auto work = std::size_t{};
	auto adaptive_work = std::size_t{};
	for (auto refinement = false;; refinement = true) {
		if (!enclosure) {
			auto failure = map_weiss_failure<Real>(
					weiss::details::map_sup_norm_failure(enclosure.error()));
			failure.evidence = prepared_partial(prepared);
			return std::unexpected(std::move(failure));
		}
		retain_completed_norm_bound(prepared, *enclosure);
		// Each norm report describes its own call. Admission also includes the
		// initial coefficient pass and every threshold-driven refinement call.
		auto cumulative = checked_add(work, enclosure->work().total_work_units());
		auto cumulative_adaptive =
				checked_add(adaptive_work, enclosure->work().adaptive_work_units());
		if (!cumulative || !cumulative_adaptive ||
		    *cumulative_adaptive > prepared.options.norm.max_work) {
			return std::unexpected(resource_failure<Real>(
					PipelineInfrastructureFailureKind::index_overflow, 0, 0,
					prepared_partial(prepared)));
		}
		work = *cumulative;
		adaptive_work = *cumulative_adaptive;
		auto reject = [&](weiss::Error cause) {
			auto failure = map_weiss_failure<Real>(cause);
			failure.evidence = prepared_partial(prepared);
			return std::unexpected(std::move(failure));
		};
		if (enclosure->lower_bound() >= Real{1}) {
			return reject(weiss::Error::InvalidPolynomial);
		}
		auto gap = weiss::details::contractivity_gap_lower_bound(*enclosure);
		if (!gap)
			return reject(gap.error());
		if (*gap >= prepared.options.required_contractivity_margin) {
			return PipelineAdmittedTargetFactory::create(
					Route, prepared, std::move(target), std::move(*enclosure), *gap,
					work);
		}
		if (refinement && enclosure->resource_evidence()) {
			return reject(weiss::details::map_sup_norm_resource(
					enclosure->resource_evidence()->kind()));
		}
		if (enclosure->termination() ==
		        polynomial::SupNormTermination::CertifiedTolerance ||
		    enclosure->resource_evidence()) {
			auto tolerance = admission_refinement_tolerance(
					*enclosure, prepared.options.required_contractivity_margin);
			if (!tolerance)
				return reject(tolerance.error());
			if (*tolerance > Real{}) {
				options.absolute_tolerance = *tolerance;
				options.relative_tolerance = Real{};
			} else if (!enclosure->resource_evidence()) {
				return reject(weiss::Error::InsufficientContractivityMargin);
			}
			// A resource-limited baseline without positive slack retains the
			// generic accuracy until refinement reaches a terminal result or cap.
		} else if (!enclosure->resource_evidence()) {
			// Analytic completion and precision stall are terminal; a narrower
			// requested accuracy cannot create an established gap from them.
			return reject(weiss::Error::InsufficientContractivityMargin);
		}
		// Repeated norm calls share one adaptive budget. Mandatory baseline work
		// remains separately counted in the cumulative admission metric above.
		options.maximum_adaptive_work =
				prepared.options.norm.max_work - adaptive_work;
		config = polynomial::SupNormConfig<Real>::create(options);
		if (!config)
			return reject(weiss::details::map_sup_norm_failure(config.error()));
		enclosure = polynomial::certify_sup_norm_on_disc(*input, *config);
	}
}

template <PipelineReal Real>
struct PipelineCompletionProgress final {
	std::shared_ptr<PreparedPipelineTarget<Real>> state;

	auto operator()(weiss::CompletionProgress<Real> const& facts) const noexcept
			-> void {
		state->completion_progress = facts;
		if (state->retention.publication) {
			state->retention.publication->completion_progress = facts;
		}
	}
};

template <PipelineReal Real>
struct PipelineCompletionAdmission final {
	std::shared_ptr<PreparedPipelineTarget<Real>> state;

	template <typename Enclosure>
	auto operator()(Enclosure const&, Real gap) const noexcept -> void {
		if (state->retention.evidence) {
			state->retention.evidence->admitted_gap_lower_bound = gap;
		}
	}
};

}  // namespace qsp_tools::solvers::detail

#ifndef QUEST_QSVT_QSP_DEFINING_STAGE_COMPLETION_KERNELS
namespace qsp_tools::weiss::details {

extern template auto check_completion_gap<
		std::complex<double>,
		qsp_tools::solvers::detail::PipelineCompletionAdmission<double>,
		qsp_tools::solvers::detail::PipelineCompletionProgress<double>>(
		completion_state_pointer<std::complex<double>>,
		qsp_tools::solvers::detail::PipelineCompletionAdmission<double> const&,
		qsp_tools::solvers::detail::PipelineCompletionProgress<double> const&)
		-> std::expected<completion_state_pointer<std::complex<double>>, Error>;

extern template auto complete_exact_constant<
		std::complex<double>,
		qsp_tools::solvers::detail::PipelineCompletionProgress<double>>(
		completion_state_pointer<std::complex<double>>,
		qsp_tools::solvers::detail::PipelineCompletionProgress<double> const&)
		-> CompletionResult<std::complex<double>>;

extern template auto preflight_completion_iteration<
		std::complex<double>,
		qsp_tools::solvers::detail::PipelineCompletionProgress<double>>(
		completion_state_pointer<std::complex<double>>,
		qsp_tools::solvers::detail::PipelineCompletionProgress<double> const&)
		-> std::expected<completion_state_pointer<std::complex<double>>, Error>;

extern template auto decide_completion_iteration<
		std::complex<double>,
		qsp_tools::solvers::detail::PipelineCompletionProgress<double>>(
		completion_state_pointer<std::complex<double>>,
		qsp_tools::solvers::detail::PipelineCompletionProgress<double> const&)
		-> std::expected<completion_decision<std::complex<double>>, Error>;

}  // namespace qsp_tools::weiss::details
#endif

namespace qsp_tools::solvers::detail {

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          PipelineReal Real,
          typename Allocator = PipelineRetentionAllocator>
[[nodiscard]] auto submit_completion_graph(
		graph::GraphContext<Executor, Observer> const& context,
		PreparedPipelineTarget<Real> prepared,
		graph::NodeId attachment,
		Allocator allocate = {})
		-> graph::IndexedNodeTask<std::shared_ptr<ReflectionInput<Real>>,
		                          PipelineStageFailure<Real>> {
	using Complex = std::complex<Real>;
	auto const completion_root =
			graph::NodeId{.stage = graph::StageId::completion, .index = 1};
	using Completion = weiss::CompletionReport<Complex>;
	auto const factor_bytes = checked_multiply(
			static_cast<std::size_t>(prepared.target.size()), sizeof(Complex));
	auto const report_bytes =
			factor_bytes
	        ? checked_add(*factor_bytes,
	                      sizeof(polynomial::detail::SupNormEnclosureState<Real>))
	        : std::nullopt;
	auto reserved = reserve_pipeline_artifact<Completion>(
			prepared.retention, prepared.retention.policy.completion, report_bytes);
	if (!reserved) {
		return body_failure_task<std::shared_ptr<ReflectionInput<Real>>>(
				completion_root, std::move(reserved.error()));
	}
	prepared.retention = reserved->state;
	auto state = allocate.template operator()<PreparedPipelineTarget<Real>>(
			std::move(prepared));
	auto const norm_policy = weiss::details::NormOptions{
			.max_grid_size = state->options.norm.max_grid_size,
			.max_workspace_bytes = state->options.norm.max_workspace_bytes,
			.max_work = state->options.norm.max_work};
	auto progress = PipelineCompletionProgress<Real>{state};
	auto submitted = weiss::details::submit_complete(
			context, completion_root, polynomial::Laurent<Complex>{state->target},
			state->options.completion_tolerance, state->options.completion,
			norm_policy, PipelineCompletionAdmission<Real>{state},
			std::optional<Real>{state->options.required_contractivity_margin},
			state->admitted ? std::optional{state->admitted->norm_enclosure()}
			                : std::nullopt,
			progress);
	auto mapped = graph::map_indexed_error(
			context, std::move(submitted), [state](weiss::Error cause) {
				auto failure = map_weiss_failure<Real>(cause);
				failure.cause = PipelineCompletionFailure<Real>{
						cause, state->completion_progress.value_or(
											 weiss::CompletionProgress<Real>{})};
				failure.evidence = prepared_partial(*state);
				return failure;
			});
	auto attached = graph::dataflow_leaf(
			context, attachment, graph::SemanticNode::nlft_inverse_upper, 0,
			std::move(mapped),
			[state, progress, reservation = std::move(*reserved)](
					weiss::CompletionReport<Complex>&& completion)
					-> std::expected<std::shared_ptr<ReflectionInput<Real>>,
					                 PipelineStageFailure<Real>> {
				auto owned = reservation.commit(std::move(completion));
				auto const& resources = owned->resources();
				progress(weiss::CompletionProgress<Real>{
						.residual_upper_bound = owned->residual().upper_bound(),
						.completed_iteration = resources.iterations(),
						.completed_grid_size = resources.final_grid_size(),
						.charged_logical_work = resources.work(),
						.modeled_workspace_bytes = resources.final_workspace_bytes(),
						.peak_admitted_workspace_bytes = resources.peak_workspace_bytes()});
				if (state->retention.policy.completion) {
					state->retention.evidence->completion = owned;
					state->retention.evidence->admitted_gap_lower_bound =
							owned->admission().gap_lower_bound();
				}
				try {
					return std::make_shared<ReflectionInput<Real>>(ReflectionInput<Real>{
							.prepared = std::move(*state), .completion = std::move(owned)});
				} catch (std::bad_alloc const&) {
					return std::unexpected(resource_failure<Real>(
							PipelineInfrastructureFailureKind::allocation_failure, 0, 0,
							reservation.state.evidence));
				}
			});
	return {attachment, std::move(attached)};
}

struct PipelineInverseSubmission final {
	template <typename Context, typename Scalar>
	[[nodiscard]] auto operator()(Context const& context,
	                              nlft::details::NlftPlan plan,
	                              polynomial::Laurent<Scalar> factor,
	                              polynomial::Laurent<Scalar> target,
	                              nlft_graph::PlanNodePlacement placement) const {
		return nlft_graph::submit_inverse_graph(
				context, std::move(plan), std::move(factor), std::move(target), true,
				std::move(placement));
	}
};

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          PipelineReal Real,
          typename Submission = PipelineInverseSubmission,
          typename Allocator = PipelineRetentionAllocator>
[[nodiscard]] auto submit_gamma_graph(
		graph::GraphContext<Executor, Observer> const& context,
		std::shared_ptr<ReflectionInput<Real>> input,
		std::size_t placement_base = 1,
		Submission submission = {},
		Allocator const& allocate = {})
		-> graph::IndexedNodeTask<ReflectionReady<Real>,
		                          PipelineStageFailure<Real>> {
	using Complex = std::complex<Real>;
	auto const planner =
			graph::NodeId{.stage = graph::StageId::inverse_nlft, .index = 0};
	auto const count = static_cast<std::size_t>(input->prepared.target.size());
	auto plan = nlft::details::make_gamma_plan(
			count, input->completion->factor().offset(),
			input->prepared.target.offset(), sizeof(Complex),
			{.max_work = input->prepared.options.nlft.max_work,
			 .max_resident_bytes = input->prepared.options.nlft.max_resident_bytes});
	if (!plan) {
		auto failure =
				map_nlft_failure<Real>(nlft_graph::map_plan_failure(plan.error()));
		failure.evidence = prepared_partial(input->prepared);
		return body_failure_task<ReflectionReady<Real>>(planner,
		                                                std::move(failure));
	}
	auto evidence = nlft_evidence(*plan);
	if (auto const& retained = input->prepared.retention.evidence; retained) {
		retained->nlft = evidence;
	}
	auto placement = nlft_graph::PlanNodePlacement::create(
			*plan, graph::StageId::inverse_nlft, placement_base);
	if (!placement) {
		auto failure = map_nlft_failure<Real>(placement.error());
		failure.evidence = prepared_partial(input->prepared);
		return body_failure_task<ReflectionReady<Real>>(planner,
		                                                std::move(failure));
	}
	// Reserve immutable output ownership before inverse work can produce gamma.
	// The kernel keeps its existing workspace-owned vector; completion moves it
	// into this admitted slot without allocating or copying coefficients.
	auto bytes = checked_multiply(count, sizeof(Complex));
	auto reservation = reserve_pipeline_artifact<std::vector<Complex>>(
			input->prepared.retention,
			input->prepared.retention.policy.reflection_coefficients, bytes,
			allocate);
	if (!reservation)
		return body_failure_task<ReflectionReady<Real>>(
				planner, std::move(reservation.error()));
	input->prepared.retention = reservation->state;
	if (input->prepared.retention.evidence)
		input->prepared.retention.evidence->nlft = evidence;
	auto data = std::shared_ptr<ReflectionData<Real>>{};
	try {
		data = allocate.template operator()<ReflectionData<Real>>(
				ReflectionData<Real>{.input = input, .nlft = evidence});
	} catch (std::bad_alloc const&) {
		return body_failure_task<ReflectionReady<Real>>(
				planner, resource_failure<Real>(
										 PipelineInfrastructureFailureKind::allocation_failure, 0,
										 0, prepared_partial(input->prepared)));
	} catch (std::length_error const&) {
		return body_failure_task<ReflectionReady<Real>>(
				planner,
				resource_failure<Real>(PipelineInfrastructureFailureKind::length_error,
				                       0, 0, prepared_partial(input->prepared)));
	}
	auto const attachment =
			graph::NodeId{.stage = graph::StageId::reconstruction, .index = 0};
	auto submitted =
			submission(context, std::move(*plan),
			           polynomial::Laurent<Complex>{input->completion->factor()},
			           polynomial::Laurent<Complex>{input->prepared.target},
			           std::move(*placement));
	if (!submitted) {
		auto failure = map_nlft_failure<Real>(submitted.error());
		failure.evidence = prepared_partial(input->prepared);
		return body_failure_task<ReflectionReady<Real>>(planner,
		                                                std::move(failure));
	}
	auto gamma = std::move(submitted->reflection_coefficients);
	auto workspace = std::move(submitted->workspace);
	auto mapped = graph::map_indexed_error(
			context, std::move(submitted->root), [input](nlft::Error cause) {
				auto failure = map_nlft_failure<Real>(cause);
				failure.evidence = prepared_partial(input->prepared);
				return failure;
			});
	auto attached = graph::dataflow_leaf(
			context, attachment, graph::SemanticNode::reconstruction_certified, 0,
			std::move(mapped),
			[data = std::move(data), reservation = std::move(*reservation),
			 gamma = std::move(gamma), workspace = std::move(workspace)](
					nlft_graph::ResidentInverseAuxiliary<Complex>&& auxiliary) mutable
					-> std::expected<ReflectionReleaseState<Real>,
					                 PipelineStageFailure<Real>> {
				// The inverse result owns an auxiliary coefficient-accounting lease.
				// Release it explicitly: an HPX continuation may retain its callable
				// after invocation, so relying on capture destruction would make the
				// reconstruction boundary scheduler-dependent.
				{
					auto released_residence = std::move(auxiliary.residence);
					static_cast<void>(released_residence);
				}
				auto detached = reservation.commit(std::move(*gamma));
				if (reservation.state.policy.reflection_coefficients)
					reservation.state.evidence->reflection_coefficients = detached;
				gamma.reset();
				data->reflection_coefficients = std::move(detached);
				return ReflectionReleaseState<Real>{.data = std::move(data),
				                                    .workspace = std::move(workspace)};
			});
	auto const release_node =
			graph::NodeId{.stage = graph::StageId::reconstruction, .index = 1};
	auto released = graph::dataflow_leaf(
			context, release_node, graph::SemanticNode::reconstruction_certified, 0,
			graph::IndexedNodeTask<ReflectionReleaseState<Real>,
			                       PipelineStageFailure<Real>>{attachment,
			                                                   std::move(attached)},
			[](ReflectionReleaseState<Real>&& state)
					-> std::expected<ReflectionReady<Real>, PipelineStageFailure<Real>> {
				auto const final_telemetry = state.workspace->telemetry();
				state.data->nlft.final_telemetry = PipelineNlftTelemetry{
						.resident_coefficients_bytes =
								final_telemetry.resident_coefficients_bytes,
						.leased_physical_bytes = final_telemetry.leased_physical_bytes,
						.active_coefficient_leases =
								final_telemetry.active_coefficient_leases,
						.active_leases = final_telemetry.active_leases};
				if (auto const& retained =
				        state.data->input->prepared.retention.evidence;
				    retained) {
					retained->nlft = state.data->nlft;
				}
				state.workspace.reset();
				return ReflectionReady<Real>{.data = std::move(state.data)};
			});
	return {release_node, std::move(released)};
}

template <typename Request>
struct FunctionApproximationState final {
	Request request;
	std::shared_ptr<PipelineSourceEvidence<typename Request::real_type> const>
			source;
	PipelineRetentionState<typename Request::real_type> retention;

	[[nodiscard]] auto report() const noexcept
			-> remez::RemezReport<typename Request::real_type> const& {
		return std::get<FunctionSourceEvidence<typename Request::real_type>>(
							 *source)
		    .approximation;
	}
};

template <typename Request>
struct PolynomialMaterializationState final {
	Request request;
	std::shared_ptr<PipelineSourceEvidence<typename Request::real_type> const>
			source;
	PipelineRetentionState<typename Request::real_type> retention;
};

template <PipelineReal Real>
struct FunctionMaterializationState final {
	polynomial::Chebyshev<Real> polynomial;
	std::shared_ptr<PipelineSourceEvidence<Real> const> source;
	PipelineOptions<Real> options;
	PipelineRetentionState<Real> retention;
};

template <PipelineReal Real>
[[nodiscard]] auto source_upper_bound(
		PipelineSourceEvidence<Real> const& source) -> Real {
	if (auto const* function =
	        std::get_if<FunctionSourceEvidence<Real>>(&source)) {
		return function->approximation.upper_bound();
	}
	return Real{};
}

template <PipelineReal Real>
using FastForwardAttempt = std::expected<
		nlft_graph::ResidentValue<std::complex<Real>,
		                          nlft::ScatteringPair<std::complex<Real>>>,
		nlft::Error>;

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          PipelineReal Real>
[[nodiscard]] auto recover_fast_forward(
		graph::GraphContext<Executor, Observer> const& context,
		graph::IndexedNodeTask<
				nlft_graph::ResidentValue<std::complex<Real>,
				                          nlft::ScatteringPair<std::complex<Real>>>,
				nlft::Error> source)
		-> graph::IndexedNodeTask<FastForwardAttempt<Real>,
		                          PipelineStageFailure<Real>> {
	using Resident =
			nlft_graph::ResidentValue<std::complex<Real>,
			                          nlft::ScatteringPair<std::complex<Real>>>;
	using Result =
			graph::NodeResult<FastForwardAttempt<Real>, PipelineStageFailure<Real>>;
	auto const source_node = source.node;
	auto activity = context.begin_activity();
	auto recovered = hpx::dataflow(
			context.executor(),
			[source_node, activity = std::move(activity)](
					graph::NodeTask<Resident, nlft::Error> completed) mutable -> Result {
				[[maybe_unused]] auto activity_completion = std::move(activity);
				try {
					auto ready = completed.get();
					if (ready) {
						return FastForwardAttempt<Real>{std::move(*ready)};
					}
					if (auto* body = ready.error().body_error(); body != nullptr) {
						return FastForwardAttempt<Real>{std::unexpected(*body)};
					}
					return std::unexpected(
							graph::IndexedFailure<PipelineStageFailure<Real>>{
									ready.error().node, *ready.error().infrastructure_error()});
				} catch (...) {
					return std::unexpected(
							graph::IndexedFailure<PipelineStageFailure<Real>>{
									source_node,
									graph::implementation::classify_current_exception()});
				}
			},
			std::move(source.task));
	return {source_node, std::move(recovered)};
}

template <PipelineReal Real>
using FastDiagnosticAttempt =
		std::expected<FastReconstructionBounds<Real>, FastDiagnosticFailureCause>;

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          PipelineReal Real>
[[nodiscard]] auto submit_fast_reconstruction_graph(
		graph::GraphContext<Executor, Observer> const& context,
		std::shared_ptr<ReflectionData<Real>> data,
		nlft::Options const& options)
		-> graph::IndexedNodeTask<FastDiagnosticAttempt<Real>,
		                          PipelineStageFailure<Real>> {
	using Complex = std::complex<Real>;
	using Diagnostic = FastDiagnosticAttempt<Real>;
	auto const count = data->reflection_coefficients->size();
	auto plan = nlft::details::make_forward_plan(
			count, data->input->prepared.target.offset(), sizeof(Complex),
			{.max_work = options.max_work,
			 .max_resident_bytes = options.max_resident_bytes},
			data->reflection_coefficients->capacity());
	auto unavailable = [&](nlft::Error cause, graph::NodeId node) {
		return graph::IndexedNodeTask<Diagnostic, PipelineStageFailure<Real>>{
				node,
				graph::submit_leaf(
						context, node, graph::SemanticNode::reconstruction_fast, 0,
						[data,
						 cause]() -> std::expected<Diagnostic, PipelineStageFailure<Real>> {
							return Diagnostic{
									std::unexpected(FastDiagnosticFailureCause{cause})};
						})};
	};

	using FastTask =
			graph::IndexedNodeTask<Diagnostic, PipelineStageFailure<Real>>;
	auto fast = std::optional<FastTask>{};
	if (!plan) {
		fast.emplace(unavailable(
				nlft_graph::map_plan_failure(plan.error()),
				graph::NodeId{.stage = graph::StageId::reconstruction, .index = 16}));
	} else {
		auto const maximum =
				std::ranges::max(plan->nodes(), {}, &nlft::details::PlanNode::ordinal)
						.ordinal;
		auto diagnostic_index = checked_add(std::size_t{16}, maximum);
		diagnostic_index = diagnostic_index
		                       ? checked_add(*diagnostic_index, std::size_t{1})
		                       : std::nullopt;
		if (!diagnostic_index) {
			fast.emplace(unavailable(
					nlft::Error::ResourceLimit,
					graph::NodeId{.stage = graph::StageId::reconstruction, .index = 16}));
		} else {
			auto placement = nlft_graph::PlanNodePlacement::create(
					*plan, graph::StageId::reconstruction, 16);
			if (!placement) {
				fast.emplace(
						unavailable(placement.error(),
						            graph::NodeId{.stage = graph::StageId::reconstruction,
						                          .index = *diagnostic_index}));
			} else {
				auto coefficients = std::shared_ptr<std::vector<Complex> const>{
						data->reflection_coefficients};
				auto submitted = nlft_graph::submit_forward_graph(
						context, std::move(*plan), std::move(coefficients),
						data->reflection_coefficients->capacity(),
						data->input->prepared.target.offset(), std::move(*placement));
				if (!submitted) {
					fast.emplace(
							unavailable(submitted.error(),
							            graph::NodeId{.stage = graph::StageId::reconstruction,
							                          .index = *diagnostic_index}));
				} else {
					auto recovered = recover_fast_forward<Executor, Observer, Real>(
							context, std::move(submitted->root));
					auto workspace = std::move(submitted->workspace);
					auto diagnostic_node =
							graph::NodeId{.stage = graph::StageId::reconstruction,
							              .index = *diagnostic_index};
					auto diagnosed = graph::dataflow_leaf(
							context, diagnostic_node,
							graph::SemanticNode::reconstruction_fast, 0, std::move(recovered),
							[data, workspace = std::move(workspace)](
									FastForwardAttempt<Real>&& attempt) mutable
									-> std::expected<Diagnostic, PipelineStageFailure<Real>> {
								if (!attempt) {
									workspace.reset();
									return Diagnostic{std::unexpected(
											FastDiagnosticFailureCause{attempt.error()})};
								}
								auto resident = std::move(*attempt);
								auto bounds = fast_reconstruction_bounds<Real>(
										data->input->completion->factor(),
										data->input->prepared.target, resident.value);
								// HPX may retain an invoked continuation. Release
								// graph-accounted storage explicitly before publishing the
								// diagnostic.
								{
									auto released_residence = std::move(resident.residence);
									static_cast<void>(released_residence);
								}
								workspace.reset();
								auto diagnostic = std::expected<FastReconstructionBounds<Real>,
								                                FastDiagnosticFailureCause>{};
								if (bounds) {
									diagnostic = *bounds;
								} else {
									diagnostic = std::unexpected(
											FastDiagnosticFailureCause{bounds.error()});
								}
								return diagnostic;
							});
					fast.emplace(diagnostic_node, std::move(diagnosed));
				}
			}
		}
	}

	return std::move(*fast);
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          PipelineReal Real>
[[nodiscard]] auto submit_normalization_graph(
		graph::GraphContext<Executor, Observer> const& context,
		graph::IndexedNodeTask<PreparedPipelineTarget<Real>,
		                       PipelineStageFailure<Real>> prepared)
		-> graph::IndexedNodeTask<PreparedPipelineTarget<Real>,
		                          PipelineStageFailure<Real>> {
	auto const normalization_node =
			graph::NodeId{.stage = graph::StageId::normalization, .index = 0};
	auto normalized_task = graph::dataflow_leaf(
			context, normalization_node, graph::SemanticNode::support_normalize, 0,
			std::move(prepared),
			[](PreparedPipelineTarget<Real>&& target)
					-> std::expected<PreparedPipelineTarget<Real>,
					                 PipelineStageFailure<Real>> {
				auto retained = target.retention.evidence;
				try {
					auto normalized = normalize_target(std::move(target));
					if (!normalized) {
						normalized.error().evidence = retained;
					}
					return normalized;
				} catch (std::bad_alloc const&) {
					return std::unexpected(resource_failure<Real>(
							PipelineInfrastructureFailureKind::allocation_failure, 0, 0,
							retained));
				} catch (std::length_error const&) {
					return std::unexpected(resource_failure<Real>(
							PipelineInfrastructureFailureKind::length_error, 0, 0, retained));
				}
			});
	return {normalization_node, std::move(normalized_task)};
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          PipelineReal Real,
          PipelineRoute Route>
[[nodiscard]] auto submit_target_admission(
		graph::GraphContext<Executor, Observer> const& context,
		graph::IndexedNodeTask<PreparedPipelineTarget<Real>,
		                       PipelineStageFailure<Real>> prepared)
		-> graph::IndexedNodeTask<PreparedPipelineTarget<Real>,
		                          PipelineStageFailure<Real>> {
	using Value = PreparedPipelineTarget<Real>;
	using Failure = PipelineStageFailure<Real>;
	auto normalized = submit_normalization_graph(context, std::move(prepared));
	auto const reservation_node =
			graph::NodeId{.stage = graph::StageId::norm, .index = 0};
	auto const planner_node =
			graph::NodeId{.stage = graph::StageId::normalization, .index = 1};
	auto const root = graph::NodeId{.stage = graph::StageId::norm, .index = 1};
	// Reserve report ownership before launching a norm producer. Reused targets
	// already own a sufficient report and only attach it under the new policy.
	auto admitted_task = graph::dataflow_subgraph(
			context, planner_node, graph::SemanticNode::target_prepare,
			std::move(normalized),
			[context, reservation_node,
			 root](Value&& target) -> graph::NodeTask<Value, Failure> {
				if (target.options.retention.norm_bound ||
				    target.options.retention.admitted_target) {
					using Bound = polynomial::SupNormEnclosure<Real>;
					auto owner = reserve_pipeline_artifact<Bound>(
							target.retention, true,
							sizeof(polynomial::detail::SupNormEnclosureState<Real>));
					if (!owner)
						return body_failure_task<Value>(reservation_node,
						                                std::move(owner.error()))
						    .task;
					target.retention = std::move(owner->state);
					target.norm_owner = std::move(owner->owner);
					// Reuse already has a completed bound. Preserve it before a later
					// ownership reservation can reject; raw targets have no report yet.
					if (target.admitted)
						retain_completed_norm_bound(target,
						                            target.admitted->norm_enclosure());
				}
				if (target.options.retention.admitted_target) {
					auto owner = reserve_pipeline_artifact<AdmittedSynthesisTarget<Real>>(
							target.retention, true, 0);
					if (!owner)
						return body_failure_task<Value>(reservation_node,
						                                std::move(owner.error()))
						    .task;
					target.retention = std::move(owner->state);
					target.admitted_owner = std::move(owner->owner);
				}
				if (target.admitted) {
					retain_admitted_target(target);
					return hpx::make_ready_future(
							graph::NodeResult<Value, Failure>{std::move(target)});
				}
				return graph::submit_leaf_with_completion_metrics(
						context, root, graph::SemanticNode::norm_batch,
						graph::transient_resource_metrics(0),
						[](auto const& result) noexcept -> graph::GraphEventMetrics {
							if (!result)
								return {};
							return {
									.logical_work = PipelineAdmittedTargetFactory::admission_work(
											*result->admitted),
									.has_logical_work = true};
						},
						[target =
						     std::move(target)]() mutable -> std::expected<Value, Failure> {
							auto admitted = admit_normalized_target<Route>(target);
							if (!admitted)
								return std::unexpected(std::move(admitted.error()));
							target.admitted.emplace(std::move(*admitted));
							retain_admitted_target(target);
							return std::move(target);
						});
			});
	return {root, std::move(admitted_task)};
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          PipelineReal Real,
          PipelineRoute Route>
[[nodiscard]] auto submit_prepared_admission(
		graph::GraphContext<Executor, Observer> const& context,
		graph::IndexedNodeTask<PreparedPipelineTarget<Real>,
		                       PipelineStageFailure<Real>> prepared)
		-> PipelineNodeTask<Real, AdmittedSynthesisTarget<Real>> {
	auto admitted = submit_target_admission<Executor, Observer, Real, Route>(
			context, std::move(prepared));
	auto const root =
			graph::NodeId{.stage = graph::StageId::report_seal, .index = 0};
	auto projected = graph::dataflow_leaf(
			context, root, graph::SemanticNode::report_seal, 0, std::move(admitted),
			[](PreparedPipelineTarget<Real>&& target)
					-> std::expected<AdmittedSynthesisTarget<Real>,
					                 PipelineStageFailure<Real>> {
				return std::move(*target.admitted);
			});
	return {root, std::move(projected)};
}

struct PipelineCertificateFactory final {
	template <PipelineReal Real>
	[[nodiscard]] static auto total(
			Real upper_bound,
			std::shared_ptr<PipelineSourceEvidence<Real> const> source,
			PhaseResponseCertificate<Real> phase) -> PhaseTotalCertificate<Real> {
		return {upper_bound, std::move(source), std::move(phase)};
	}

	template <PipelineReal Real>
	[[nodiscard]] static auto phase(
			direct_certificate::Report<Real> report,
			std::shared_ptr<polynomial::Laurent<std::complex<Real>> const> target,
			std::shared_ptr<NumericalPhaseResult<Real> const> numerical)
			-> PhaseResponseCertificate<Real> {
		return {std::move(report), std::move(target), std::move(numerical)};
	}
	template <PipelineReal Real, PipelineRoute Route>
	[[nodiscard]] static auto reflection(
			direct_certificate::Report<Real> report,
			std::shared_ptr<polynomial::Laurent<std::complex<Real>> const> target,
			std::shared_ptr<std::vector<std::complex<Real>> const> reflection,
			std::shared_ptr<weiss::CompletionReport<std::complex<Real>> const>
					completion,
			std::shared_ptr<std::conditional_t<Route == PipelineRoute::phases,
			                                   NumericalPhaseResult<Real>,
			                                   NumericalControlResult<Real>> const>
					numerical) -> ReflectionResponseCertificate<Real, Route> {
		return {std::move(report), std::move(target), std::move(reflection),
		        std::move(completion), std::move(numerical)};
	}
};

template <PipelineReal Real, PipelineRoute Route>
struct PipelineNumericalState final {
	std::shared_ptr<ReflectionData<Real>> reflection;
	PipelineSynthesisValue<Real, Route> value;
	std::size_t analysis_owned_bytes{};
	bool analysis_owns_target{};
};

template <PipelineResponseAnalysis Kind, PipelineReal Real, PipelineRoute Route>
auto record_analysis_failure(PipelineNumericalState<Real, Route>& state,
                             PipelineAnalysisFailure<Real> failure,
                             bool publish = true) noexcept -> void {
	if (!publish) {
		// Submission can fail while the producer is still running. Its slot has
		// one writer until drainage; retain recovery's cause only in this value.
		retain_execution_failure(state.value.execution_failure, failure);
		response_certificate_slot<Route, Kind>(state.value.analysis)
				.emplace(std::unexpected(failure));
		return;
	}
	auto& evidence = *state.reflection->input->prepared.retention.evidence;
	// A producer may have committed its completed certificate before a later
	// infrastructure error. Preserve that established result if it is present.
	if (!response_certificate_slot<Route, Kind>(evidence))
		response_certificate_slot<Route, Kind>(evidence).emplace(
				std::unexpected(failure));
	else {
		retain_execution_failure(evidence.execution_failure, failure);
		retain_execution_failure(state.value.execution_failure, failure);
	}
	response_certificate_slot<Route, Kind>(state.value.analysis)
			.emplace(*response_certificate_slot<Route, Kind>(evidence));
}

struct PipelinePhaseCertificateComputation final {
	template <PipelineReal Real>
	[[nodiscard]] auto operator()(
			std::span<Real const> phases,
			polynomial::Laurent<std::complex<Real>> const& target,
			direct_certificate::Options options) const {
		return direct_certificate::certify_phases<Real>(phases, target, options);
	}
};

struct PipelineReflectionCertificateComputation final {
	template <PipelineReal Real>
	[[nodiscard]] auto operator()(
			std::span<std::complex<Real> const> reflection,
			polynomial::Laurent<std::complex<Real>> const& factor,
			polynomial::Laurent<std::complex<Real>> const& target,
			direct_certificate::Options options) const {
		return direct_certificate::certify_gamma<Real>(reflection, factor, target,
		                                               options);
	}
};

struct PipelineAnalysisRecoverySubmission final {
	template <typename Context, typename Function, typename Task>
	[[nodiscard]] auto operator()(Context const& context,
	                              Function&& function,
	                              Task&& task) const {
		return hpx::dataflow(context.executor(), std::forward<Function>(function),
		                     std::forward<Task>(task));
	}
};

template <PipelineResponseAnalysis Kind = PipelineResponseAnalysis::phase,
          graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          PipelineReal Real,
          PipelineRoute Route,
          typename Computation = PipelinePhaseCertificateComputation,
          typename Recovery = PipelineAnalysisRecoverySubmission>
[[nodiscard]] auto submit_response_analysis(
		graph::GraphContext<Executor, Observer> const& context,
		PipelineNumericalState<Real, Route> state,
		Computation computation = {},
		Recovery recovery = {})
		-> PipelineNodeTask<Real, PipelineNumericalState<Real, Route>> {
	using State = PipelineNumericalState<Real, Route>;
	using Failure = PipelineStageFailure<Real>;
	using Result = graph::NodeResult<State, Failure>;
	auto const node =
			Kind == PipelineResponseAnalysis::phase
	        ? graph::NodeId{.stage = graph::StageId::lowering, .index = 1}
	        : graph::NodeId{.stage = graph::StageId::reconstruction, .index = 3};
	if (state.value.execution_failure)
		return {node, hpx::make_ready_future(Result{std::move(state)})};
	auto const& selection = state.reflection->input->prepared.options.analysis;
	if (!(Kind == PipelineResponseAnalysis::phase
						? (selection.phase_certificate || selection.phase_total_certificate)
						: selection.reflection_certificate))
		return {node, hpx::make_ready_future(Result{std::move(state)})};
	auto record = [node](State& fallback, auto failure, bool publish = true) {
		auto mapped = public_failure<Real>(
				graph::IndexedFailure<Failure>{node, std::move(failure)});
		record_analysis_failure<Kind>(fallback, analysis_failure(mapped), publish);
	};
	try {
		auto& input = *state.reflection->input;
		auto const& options = input.prepared.options.analysis;
		auto target =
				PipelineAdmittedTargetFactory::target_handle(*input.prepared.admitted);
		auto bytes =
				state.analysis_owns_target
		        ? std::optional<std::size_t>{0}
		        : checked_multiply(static_cast<std::size_t>(target->size()),
		                           sizeof(std::complex<Real>));
		bytes =
				bytes ? checked_add(*bytes,
				                    sizeof(std::conditional_t<
																	 Kind == PipelineResponseAnalysis::phase,
																	 PhaseResponseCertificate<Real>,
																	 ReflectionResponseCertificate<Real, Route>>))
				      : std::nullopt;
		if (!state.analysis_owns_target)
			bytes = bytes
			            ? checked_add(*bytes,
			                          sizeof(polynomial::Laurent<std::complex<Real>>))
			            : std::nullopt;
		if constexpr (Kind == PipelineResponseAnalysis::reflection) {
			auto reflection_bytes =
					checked_multiply(state.reflection->reflection_coefficients->size(),
					                 sizeof(std::complex<Real>));
			auto factor_bytes = checked_multiply(
					static_cast<std::size_t>(input.completion->factor().size()),
					sizeof(std::complex<Real>));
			bytes = bytes && reflection_bytes ? checked_add(*bytes, *reflection_bytes)
			                                  : std::nullopt;
			bytes = bytes && factor_bytes ? checked_add(*bytes, *factor_bytes)
			                              : std::nullopt;
			bytes =
					bytes
			        ? checked_add(
										*bytes,
										sizeof(std::vector<std::complex<Real>>) +
												sizeof(weiss::CompletionReport<std::complex<Real>>) +
												sizeof(polynomial::detail::SupNormEnclosureState<Real>))
			        : std::nullopt;
		}
		bytes =
				bytes ? checked_add(*bytes, state.analysis_owned_bytes) : std::nullopt;
		if (!bytes || *bytes > options.max_owned_bytes) {
			record_analysis_failure<Kind>(
					state,
					{.location = {pipeline_stage(node.stage), node.index},
					 .code = PipelineFailureCode::resource_limit,
					 .cause = PipelineInfrastructureFailure{
							 .kind = PipelineInfrastructureFailureKind::workspace_limit,
							 .requested =
									 bytes.value_or(std::numeric_limits<std::size_t>::max()),
							 .available = options.max_owned_bytes}});
			return {node, hpx::make_ready_future(Result{std::move(state)})};
		}
		auto task = graph::submit_leaf_with_completion_metrics(
				context, node, graph::SemanticNode::reconstruction_certified,
				graph::transient_resource_metrics(0),
				[](auto const& result) noexcept -> graph::GraphEventMetrics {
					if (!result ||
					    !response_certificate_slot<Route, Kind>(result->value.analysis) ||
					    !*response_certificate_slot<Route, Kind>(result->value.analysis))
						return {};
					return {.logical_work = response_certificate_slot<Route, Kind>(
																			result->value.analysis)
					                            ->value()
					                            .report()
					                            .plan()
					                            .work(),
					        .has_logical_work = true};
				},
				[state, node, owned_bytes = *bytes, target = std::move(target),
				 computation = std::move(
						 computation)]() mutable -> std::expected<State, Failure> {
					auto& owned_input = *state.reflection->input;
					auto const& owned_options = owned_input.prepared.options.analysis;
					auto report = [&] {
						if constexpr (Kind == PipelineResponseAnalysis::phase)
							return computation(state.value.numerical->phases.values(),
							                   *target, owned_options.direct_certificate);
						else
							return computation(
									std::span<std::complex<Real> const>{
											*state.reflection->reflection_coefficients},
									owned_input.completion->factor(), *target,
									owned_options.direct_certificate);
					}();
					if (!report) {
						auto failure = map_direct_failure<Real>(report.error());
						record_analysis_failure<Kind>(
								state, {.location = {pipeline_stage(node.stage), node.index},
								        .code = failure.code,
								        .cause = report.error()});
					} else {
						state.analysis_owned_bytes = owned_bytes;
						state.analysis_owns_target = true;
						auto certificate = [&] {
							if constexpr (Kind == PipelineResponseAnalysis::phase)
								return PipelineCertificateFactory::phase(std::move(*report),
								                                         std::move(target),
								                                         state.value.numerical);
							else
								return PipelineCertificateFactory::reflection<Real, Route>(
										std::move(*report), std::move(target),
										state.reflection->reflection_coefficients, owned_input.completion,
										state.value.numerical);
						}();
						response_certificate_slot<Route, Kind>(
								*owned_input.prepared.retention.evidence)
								.emplace(std::move(certificate));
						response_certificate_slot<Route, Kind>(state.value.analysis)
								.emplace(*response_certificate_slot<Route, Kind>(
										*owned_input.prepared.retention.evidence));
					}
					return std::move(state);
				});
		auto activity = context.begin_activity();
		auto recovered = recovery(
				context,
				[state, record, activity = std::move(activity)](
						graph::NodeTask<State, Failure> completed) mutable -> Result {
					[[maybe_unused]] auto finished = std::move(activity);
					try {
						auto result = completed.get();
						if (result)
							return std::move(*result);
						auto mapped = public_failure<Real>(std::move(result.error()));
						record_analysis_failure<Kind>(state, analysis_failure(mapped));
					} catch (...) {
						record(state, graph::implementation::classify_current_exception());
					}
					return std::move(state);
				},
				std::move(task));
		return {node, std::move(recovered)};
	} catch (...) {
		record(state, graph::implementation::classify_current_exception(), false);
		return {node, hpx::make_ready_future(Result{std::move(state)})};
	}
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          PipelineReal Real,
          typename Computation = PipelinePhaseCertificateComputation,
          typename Recovery = PipelineAnalysisRecoverySubmission>
[[nodiscard]] auto submit_phase_analysis(
		graph::GraphContext<Executor, Observer> const& context,
		PipelineNumericalState<Real, PipelineRoute::phases> state,
		Computation computation = {},
		Recovery recovery = {}) {
	return submit_response_analysis(context, std::move(state),
	                                std::move(computation), std::move(recovery));
}

template <PipelineReal Real>
[[nodiscard]] auto phase_total_upper_bound(
		PreparedPipelineTarget<Real> const& prepared,
		PhaseResponseCertificate<Real> const& phase)
		-> std::expected<Real, direct_certificate::Failure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding)
		return std::unexpected(direct_certificate::Failure::FloatingEnvironment);
	auto const total = Interval::point(source_upper_bound(*prepared.source)) +
	                   Interval::point(prepared.projection_upper_bound) +
	                   Interval::point(phase.report().response_upper_bound());
	if (total.is_empty() || !std::isfinite(total.upper_unchecked()))
		return std::unexpected(direct_certificate::Failure::OutwardArithmetic);
	return total.upper_unchecked();
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          PipelineReal Real>
[[nodiscard]] auto submit_total_analysis(
		graph::GraphContext<Executor, Observer> const& context,
		PipelineNumericalState<Real, PipelineRoute::phases> state)
		-> PipelineNodeTask<Real,
		                    PipelineNumericalState<Real, PipelineRoute::phases>> {
	using State = PipelineNumericalState<Real, PipelineRoute::phases>;
	using Failure = PipelineStageFailure<Real>;
	using Result = graph::NodeResult<State, Failure>;
	auto const node =
			graph::NodeId{.stage = graph::StageId::reconstruction, .index = 7};
	if (state.value.execution_failure)
		return {node, hpx::make_ready_future(Result{std::move(state)})};
	auto record = [node](State& fallback, auto cause, bool publish = true) {
		auto failure = public_failure<Real>(
				graph::IndexedFailure<Failure>{node, std::move(cause)});
		record_analysis_failure<PipelineResponseAnalysis::total>(
				fallback, analysis_failure(failure), publish);
	};
	try {
		auto const& prepared = state.reflection->input->prepared;
		auto const& phase = state.value.analysis.phase_certificate;
		if (!phase || !*phase || !prepared.outward_total_available) {
			auto failure =
					phase && !*phase
			        ? phase->error()
			        : PipelineAnalysisFailure<Real>{
										.location = {pipeline_stage(node.stage), node.index},
										.code = PipelineFailureCode::invalid_configuration,
										.cause =
												phase
										        ? PipelineAnalysisUnavailable::source_scope
										        : PipelineAnalysisUnavailable::phase_prerequisite};
			record_analysis_failure<PipelineResponseAnalysis::total>(state, failure);
			return {node, hpx::make_ready_future(Result{std::move(state)})};
		}
		// This separate analysis owns the original source interpretation.
		// Target-only phase certification does not retain or charge the function's
		// Remez report.
		auto bytes = pipeline_source_payload_bytes<Real>(*prepared.source);
		bytes = bytes ? checked_add(
												*bytes,
												sizeof(std::optional<PipelineSourceEvidence<Real>>) +
														sizeof(PhaseTotalCertificate<Real>))
		              : std::nullopt;
		bytes =
				bytes ? checked_add(*bytes, state.analysis_owned_bytes) : std::nullopt;
		auto const capacity = prepared.options.analysis.max_owned_bytes;
		if (!bytes || *bytes > capacity) {
			record_analysis_failure<PipelineResponseAnalysis::total>(
					state,
					{.location = {pipeline_stage(node.stage), node.index},
					 .code = PipelineFailureCode::resource_limit,
					 .cause = PipelineInfrastructureFailure{
							 .kind = PipelineInfrastructureFailureKind::workspace_limit,
							 .requested =
									 bytes.value_or(std::numeric_limits<std::size_t>::max()),
							 .available = capacity}});
			return {node, hpx::make_ready_future(Result{std::move(state)})};
		}
		auto task = graph::submit_leaf(
				context, node, graph::SemanticNode::reconstruction_certified, 0,
				[state, node,
				 owned_bytes = *bytes]() mutable -> std::expected<State, Failure> {
					auto const& owned_prepared = state.reflection->input->prepared;
					auto const& owned_phase = state.value.analysis.phase_certificate->value();
					auto bound = phase_total_upper_bound(owned_prepared, owned_phase);
					if (!bound) {
						auto failure = map_direct_failure<Real>(bound.error());
						record_analysis_failure<PipelineResponseAnalysis::total>(
								state, {.location = {pipeline_stage(node.stage), node.index},
								        .code = failure.code,
								        .cause = bound.error()});
					} else {
						state.analysis_owned_bytes = owned_bytes;
						auto& slot = owned_prepared.retention.evidence->total_certificate;
						slot.emplace(PipelineCertificateFactory::total(
								*bound, owned_prepared.source, owned_phase));
						state.value.analysis.total_certificate.emplace(*slot);
					}
					return std::move(state);
				});
		auto activity = context.begin_activity();
		auto recovered = PipelineAnalysisRecoverySubmission{}(
				context,
				[state, record, activity = std::move(activity)](
						graph::NodeTask<State, Failure> completed) mutable -> Result {
					[[maybe_unused]] auto finished = std::move(activity);
					try {
						auto result = completed.get();
						if (result)
							return std::move(*result);
						auto failure = public_failure<Real>(std::move(result.error()));
						record_analysis_failure<PipelineResponseAnalysis::total>(
								state, analysis_failure(failure));
					} catch (...) {
						record(state, graph::implementation::classify_current_exception());
					}
					return std::move(state);
				},
				std::move(task));
		return {node, std::move(recovered)};
	} catch (...) {
		record(state, graph::implementation::classify_current_exception(), false);
		return {node, hpx::make_ready_future(Result{std::move(state)})};
	}
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          PipelineReal Real,
          PipelineRoute Route>
[[nodiscard]] auto submit_diagnostic_analysis(
		graph::GraphContext<Executor, Observer> const& context,
		PipelineNumericalState<Real, Route> state)
		-> PipelineNodeTask<Real, PipelineNumericalState<Real, Route>> {
	using State = PipelineNumericalState<Real, Route>;
	using Failure = PipelineStageFailure<Real>;
	using Result = graph::NodeResult<State, Failure>;
	auto node =
			graph::NodeId{.stage = graph::StageId::reconstruction, .index = 5};
	if (state.value.execution_failure)
		return {node, hpx::make_ready_future(Result{std::move(state)})};
	auto const record = [](State& fallback, graph::NodeId location, auto cause,
	                       bool publish = true) {
		auto failure = public_failure<Real>(
				graph::IndexedFailure<Failure>{location, std::move(cause)});
		record_analysis_failure<PipelineResponseAnalysis::diagnostic>(
				fallback, analysis_failure(failure), publish);
	};
	try {
		auto const& options = state.reflection->input->prepared.options.analysis;
		auto bytes = checked_add(state.analysis_owned_bytes,
		                         sizeof(FastReconstructionBounds<Real>));
		if (!bytes || *bytes > options.max_owned_bytes) {
			record_analysis_failure<PipelineResponseAnalysis::diagnostic>(
					state,
					{.location = {pipeline_stage(node.stage), node.index},
					 .code = PipelineFailureCode::resource_limit,
					 .cause = PipelineInfrastructureFailure{
							 .kind = PipelineInfrastructureFailureKind::workspace_limit,
							 .requested =
									 bytes.value_or(std::numeric_limits<std::size_t>::max()),
							 .available = options.max_owned_bytes}});
			return {node, hpx::make_ready_future(Result{std::move(state)})};
		}
		auto forward = submit_fast_reconstruction_graph(context, state.reflection,
		                                                options.forward_nlft);
		auto const result_index = checked_add(forward.node.index, std::size_t{1});
		if (!result_index) {
			record(state, node,
			       graph::InfrastructureFailure{
								 .kind = graph::InfrastructureFailureKind::index_overflow},
			       false);
			return {node, hpx::make_ready_future(Result{std::move(state)})};
		}
		node.index = *result_index;
		auto const failure_node = forward.node;
		auto task = graph::dataflow_leaf(
				context, node, graph::SemanticNode::reconstruction_join, 0,
				std::move(forward),
				[state, failure_node,
				 owned_bytes = *bytes](FastDiagnosticAttempt<Real>&& attempt) mutable
						-> std::expected<State, Failure> {
					if (attempt) {
						state.analysis_owned_bytes = owned_bytes;
						auto& evidence =
								*state.reflection->input->prepared.retention.evidence;
						evidence.fast_diagnostic.emplace(*attempt);
						state.value.analysis.fast_diagnostic.emplace(*attempt);
					} else {
						auto failure = std::visit(
								[failure_node](auto cause) {
									auto code = PipelineFailureCode::numerical_failure;
									if constexpr (std::same_as<decltype(cause), nlft::Error>)
										code = map_nlft_failure<Real>(cause).code;
									return PipelineAnalysisFailure<Real>{
											{pipeline_stage(failure_node.stage), failure_node.index},
											code,
											cause};
								},
								attempt.error());
						record_analysis_failure<PipelineResponseAnalysis::diagnostic>(
								state, failure);
					}
					return std::move(state);
				});
		auto activity = context.begin_activity();
		auto recovered = PipelineAnalysisRecoverySubmission{}(
				context,
				[state, node, record, activity = std::move(activity)](
						graph::NodeTask<State, Failure> completed) mutable -> Result {
					[[maybe_unused]] auto finished = std::move(activity);
					try {
						auto result = completed.get();
						if (result)
							return std::move(*result);
						auto failure = public_failure<Real>(std::move(result.error()));
						record_analysis_failure<PipelineResponseAnalysis::diagnostic>(
								state, analysis_failure(failure));
					} catch (...) {
						record(state, node,
						       graph::implementation::classify_current_exception());
					}
					return std::move(state);
				},
				std::move(task));
		return {node, std::move(recovered)};
	} catch (...) {
		record(state, node, graph::implementation::classify_current_exception(),
		       false);
		return {node, hpx::make_ready_future(Result{std::move(state)})};
	}
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          PipelineReal Real,
          PipelineRoute Route>
[[nodiscard]] auto submit_optional_analysis(
		graph::GraphContext<Executor, Observer> const& context,
		PipelineNumericalState<Real, Route> state)
		-> PipelineNodeTask<Real, PipelineNumericalState<Real, Route>> {
	using State = PipelineNumericalState<Real, Route>;
	using Failure = PipelineStageFailure<Real>;
	auto const selection = state.reflection->input->prepared.options.analysis;
	auto task = PipelineNodeTask<Real, State>{
			{.stage = graph::StageId::lowering, .index = 0},
			hpx::make_ready_future(
					graph::NodeResult<State, Failure>{std::move(state)})};
	if constexpr (Route == PipelineRoute::phases) {
		if (selection.phase_certificate || selection.phase_total_certificate) {
			auto const node =
					graph::NodeId{.stage = graph::StageId::lowering, .index = 3};
			auto submitted = graph::dataflow_subgraph(
					context, node, graph::SemanticNode::reconstruction_join,
					std::move(task), [context](State&& ready) {
						return submit_phase_analysis(context, std::move(ready)).task;
					});
			task = {node, std::move(submitted)};
		}
	}
	if (selection.reflection_certificate) {
		auto const node =
				graph::NodeId{.stage = graph::StageId::reconstruction, .index = 4};
		auto submitted = graph::dataflow_subgraph(
				context, node, graph::SemanticNode::reconstruction_join,
				std::move(task), [context](State&& ready) {
					return submit_response_analysis<PipelineResponseAnalysis::reflection>(
										 context, std::move(ready),
										 PipelineReflectionCertificateComputation{})
					    .task;
				});
		task = {node, std::move(submitted)};
	}
	if constexpr (Route == PipelineRoute::phases) {
		if (selection.phase_total_certificate) {
			auto const node =
					graph::NodeId{.stage = graph::StageId::reconstruction, .index = 6};
			auto submitted = graph::dataflow_subgraph(
					context, node, graph::SemanticNode::reconstruction_join,
					std::move(task), [context](State&& ready) {
						return submit_total_analysis(context, std::move(ready)).task;
					});
			task = {node, std::move(submitted)};
		}
	}
	if (selection.fast_diagnostic) {
		auto const node =
				graph::NodeId{.stage = graph::StageId::reconstruction, .index = 5};
		auto submitted = graph::dataflow_subgraph(
				context, node, graph::SemanticNode::reconstruction_join,
				std::move(task), [context](State&& ready) {
					return submit_diagnostic_analysis(context, std::move(ready)).task;
				});
		task = {node, std::move(submitted)};
	}
	return task;
}

}  // namespace qsp_tools::solvers::detail

#define QUEST_QSVT_QSP_PIPELINE_DECLARE_ALIASES 1
#ifndef QUEST_QSVT_QSP_DEFINING_STAGE_ADMISSION
#define QUEST_QSVT_QSP_STAGE_ADMISSION(Exec, Obs, Real, Route)                \
	extern template auto submit_target_admission<Exec, Obs, Real, Route>(       \
			graph::GraphContext<Exec, Obs> const&,                                  \
			graph::IndexedNodeTask<PreparedPipelineTarget<Real>,                    \
			                       PipelineStageFailure<Real>>)                     \
			-> graph::IndexedNodeTask<PreparedPipelineTarget<Real>,                 \
			                          PipelineStageFailure<Real>>;                  \
	extern template auto submit_prepared_admission<Exec, Obs, Real, Route>(     \
			graph::GraphContext<Exec, Obs> const&,                                  \
			graph::IndexedNodeTask<PreparedPipelineTarget<Real>,                    \
			                       PipelineStageFailure<Real>>)                     \
			-> PipelineNodeTask<Real, AdmittedSynthesisTarget<Real>>;
#endif
#ifndef QUEST_QSVT_QSP_DEFINING_STAGE_COMPLETION
#define QUEST_QSVT_QSP_STAGE_COMPLETION(Exec, Obs, Real)                      \
	extern template auto                                                        \
	submit_completion_graph<Exec, Obs, Real, PipelineRetentionAllocator>(       \
			graph::GraphContext<Exec, Obs> const&, PreparedPipelineTarget<Real>,    \
			graph::NodeId, PipelineRetentionAllocator)                              \
			-> graph::IndexedNodeTask<std::shared_ptr<ReflectionInput<Real>>,       \
			                          PipelineStageFailure<Real>>;
#endif
#ifndef QUEST_QSVT_QSP_DEFINING_STAGE_GAMMA
#define QUEST_QSVT_QSP_STAGE_GAMMA(Exec, Obs, Real)                           \
	extern template auto                                                        \
	submit_gamma_graph<Exec, Obs, Real, PipelineInverseSubmission,              \
	                   PipelineRetentionAllocator>(                             \
			graph::GraphContext<Exec, Obs> const&,                                  \
			std::shared_ptr<ReflectionInput<Real>>, std::size_t,                    \
			PipelineInverseSubmission, PipelineRetentionAllocator const&)           \
			-> graph::IndexedNodeTask<ReflectionReady<Real>,                        \
			                          PipelineStageFailure<Real>>;
#endif
#ifndef QUEST_QSVT_QSP_DEFINING_STAGE_ANALYSIS
#define QUEST_QSVT_QSP_STAGE_ANALYSIS(Exec, Obs, Real, Route)                 \
	extern template auto submit_optional_analysis<Exec, Obs, Real, Route>(      \
			graph::GraphContext<Exec, Obs> const&,                                  \
			PipelineNumericalState<Real, Route>)                                    \
			-> PipelineNodeTask<Real, PipelineNumericalState<Real, Route>>;
#endif
#include "detail/qsp_pipeline_instantiations.inc"
#undef QUEST_QSVT_QSP_PIPELINE_DECLARE_ALIASES
#undef QUEST_QSVT_QSP_STAGE_ADMISSION
#undef QUEST_QSVT_QSP_STAGE_COMPLETION
#undef QUEST_QSVT_QSP_STAGE_GAMMA
#undef QUEST_QSVT_QSP_STAGE_ANALYSIS

namespace qsp_tools::solvers::detail {

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          PipelineReal Real,
          PipelineRoute Route>
[[nodiscard]] auto submit_prepared_tail(
		graph::GraphContext<Executor, Observer> const& context,
		graph::IndexedNodeTask<PreparedPipelineTarget<Real>,
		                       PipelineStageFailure<Real>> prepared,
		graph::NodeId completion_attachment)
		-> PipelineNodeTask<Real, PipelineSynthesisValue<Real, Route>> {
	auto admitted = submit_target_admission<Executor, Observer, Real, Route>(
			context, std::move(prepared));
	auto completion_task = graph::dataflow_subgraph(
			context, graph::NodeId{.stage = graph::StageId::completion, .index = 0},
			graph::SemanticNode::weiss_certify, std::move(admitted),
			[context, completion_attachment](PreparedPipelineTarget<Real>&& target) {
				return submit_completion_graph(context, std::move(target),
				                               completion_attachment)
				    .task;
			});
	auto gamma = graph::dataflow_subgraph(
			context, graph::NodeId{.stage = graph::StageId::inverse_nlft, .index = 0},
			graph::SemanticNode::nlft_inverse_upper,
			graph::IndexedNodeTask<std::shared_ptr<ReflectionInput<Real>>,
			                       PipelineStageFailure<Real>>{completion_attachment,
			                                                   std::move(completion_task)},
			[context](std::shared_ptr<ReflectionInput<Real>>&& input) {
				return submit_gamma_graph(context, std::move(input)).task;
			});
	auto const gamma_node =
			graph::NodeId{.stage = graph::StageId::reconstruction, .index = 1};
	auto const lowering_node =
			graph::NodeId{.stage = graph::StageId::lowering, .index = 0};
	using Numerical = std::conditional_t<Route == PipelineRoute::phases,
	                                     NumericalPhaseResult<Real>,
	                                     NumericalControlResult<Real>>;
	using Value = PipelineSynthesisValue<Real, Route>;
	using State = PipelineNumericalState<Real, Route>;
	auto const lowering_planner =
			graph::NodeId{.stage = graph::StageId::lowering, .index = 2};
	auto lowered_task = graph::dataflow_subgraph(
			context, lowering_planner, graph::SemanticNode::request_validation,
			graph::IndexedNodeTask<ReflectionReady<Real>, PipelineStageFailure<Real>>{
					gamma_node, std::move(gamma)},
			[context, lowering_node, lowering_planner](ReflectionReady<Real>&& ready)
					-> graph::NodeTask<State, PipelineStageFailure<Real>> {
				auto& ready_data = *ready.data;
				auto& ready_input = *ready_data.input;
				auto const coefficient_count = ready_data.reflection_coefficients->size();
				auto const element =
						Route == PipelineRoute::phases
				        ? sizeof(Real)
				        : sizeof(typename GQSPControlSequence<Real>::gate_type);
				auto bytes = checked_multiply(coefficient_count, element);
				if constexpr (Route == PipelineRoute::phases)
					bytes = bytes ? checked_add(*bytes, sizeof(std::vector<Real>))
					              : std::nullopt;
				auto owner = reserve_pipeline_artifact<Numerical>(
						ready_input.prepared.retention, false, bytes,
						PipelineRetentionAllocator{},
						ready_input.prepared.options.lowering.max_output_bytes);
				if (!owner)
					return body_failure_task<State>(lowering_planner,
					                                std::move(owner.error()))
					    .task;
				ready_input.prepared.retention = owner->state;
				return graph::submit_leaf_with_completion_metrics(
						context, lowering_node,
						Route == PipelineRoute::phases
								? graph::SemanticNode::phase_lowering
								: graph::SemanticNode::control_lowering,
						graph::transient_resource_metrics(0),
						[](auto const& result) noexcept -> graph::GraphEventMetrics {
							if (!result)
								return {};
							auto count = std::size_t{};
							if constexpr (Route == PipelineRoute::phases)
								count = result->value.numerical->phases.values().size();
							else
								count = result->value.numerical->controls.gates.size();
							auto work = checked_multiply(
									count, Route == PipelineRoute::phases ? 3U : 5U);
							return work ? graph::GraphEventMetrics{.logical_work = *work,
							                                       .has_logical_work = true}
							            : graph::GraphEventMetrics{};
						},
						[ready = std::move(ready), owner = std::move(*owner)]() mutable
								-> std::expected<State, PipelineStageFailure<Real>> {
							auto& data = *ready.data;
							auto& input = *data.input;
							auto const& completion = *input.completion;
							auto const& resources = completion.resources();
							auto facts = PipelineNumericalFacts<Real>{
									.admitted_gap_lower_bound =
											completion.admission().gap_lower_bound(),
									.completion_residual_upper_bound =
											completion.residual().upper_bound(),
									.completion_iterations = resources.iterations(),
									.completion_final_grid_size = resources.final_grid_size(),
									.completion_peak_grid_size = resources.peak_grid_size(),
									.completion_final_workspace_bytes =
											resources.final_workspace_bytes(),
									.completion_peak_workspace_bytes =
											resources.peak_workspace_bytes(),
									.completion_charged_work = resources.work(),
									.output_owned_bytes = owner.state.output_bytes,
									.inverse = data.nlft,
									.original_support_shift =
											input.prepared.original_support_shift,
									.projection_upper_bound =
											input.prepared.projection_upper_bound};
							auto lowered = [&] {
								if constexpr (Route == PipelineRoute::phases)
									return lower_phases<Real>(*data.reflection_coefficients,
									                          input.prepared.options.lowering);
								else
									return lower_controls<Real>(*data.reflection_coefficients,
									                            input.prepared.options.lowering);
							}();
							if (!lowered) {
								lowered.error().evidence = owner.state.evidence;
								return std::unexpected(std::move(lowered.error()));
							}
							auto numerical = [&] {
								if constexpr (Route == PipelineRoute::phases)
									return owner.commit(
											Numerical{std::move(lowered->phases), facts});
								else
									return owner.commit(Numerical{std::move(*lowered), facts});
							}();
							auto& evidence = *owner.state.evidence;
							if constexpr (Route == PipelineRoute::phases) {
								evidence.numerical_phases = numerical;
								evidence.lowered_phases = numerical->phases;
							} else {
								evidence.numerical_controls = numerical;
								evidence.lowered_controls = {numerical, &numerical->controls};
							}
							return State{.reflection = std::move(ready.data),
							             .value = Value{.numerical = std::move(numerical),
							                            .retained = owner.state.evidence}};
						});
			});
	auto const analysis_node =
			graph::NodeId{.stage = graph::StageId::reconstruction, .index = 2};
	auto analyzed = graph::dataflow_subgraph(
			context, analysis_node, graph::SemanticNode::reconstruction_join,
			graph::IndexedNodeTask<State, PipelineStageFailure<Real>>{
					lowering_planner, std::move(lowered_task)},
			[context](State&& state) {
				return submit_optional_analysis(context, std::move(state)).task;
			});
	auto const report_node =
			graph::NodeId{.stage = graph::StageId::report_seal, .index = 0};
	auto report = graph::dataflow_leaf(
			context, report_node, graph::SemanticNode::report_seal, 0,
			graph::IndexedNodeTask<State, PipelineStageFailure<Real>>{
					analysis_node, std::move(analyzed)},
			[](State&& state) -> std::expected<Value, PipelineStageFailure<Real>> {
				return std::move(state.value);
			});
	return {report_node, std::move(report)};
}

}  // namespace qsp_tools::solvers::detail

#define QUEST_QSVT_QSP_PIPELINE_DECLARE_ALIASES 1
#ifndef QUEST_QSVT_QSP_DEFINING_STAGE_TAIL
#define QUEST_QSVT_QSP_STAGE_TAIL(Exec, Obs, Real, Route)                     \
	extern template auto submit_prepared_tail<Exec, Obs, Real, Route>(          \
			graph::GraphContext<Exec, Obs> const&,                                  \
			graph::IndexedNodeTask<PreparedPipelineTarget<Real>,                    \
			                       PipelineStageFailure<Real>>,                     \
			graph::NodeId)                                                          \
			-> PipelineNodeTask<Real, PipelineSynthesisValue<Real, Route>>;
#endif
#include "detail/qsp_pipeline_instantiations.inc"
#undef QUEST_QSVT_QSP_PIPELINE_DECLARE_ALIASES
#undef QUEST_QSVT_QSP_STAGE_TAIL

namespace qsp_tools::solvers::detail {

template <PipelineReal Real, typename Callable>
struct PipelineBuilder<FunctionPhaseRequest<Real, Callable>> final {
	using Request = FunctionPhaseRequest<Real, Callable>;
	using value_type = PhaseSynthesisResult<Real>;

	[[nodiscard]] static auto instance(Request const& request) noexcept
			-> std::size_t {
		return static_cast<std::size_t>(request.degree()) + 1U;
	}

	template <graph::GraphExecutor Executor, graph::GraphObserver Observer>
	[[nodiscard]] static auto submit(
			graph::GraphContext<Executor, Observer> const& context,
			Request request,
			std::shared_ptr<PipelineEvidenceState<Real>> publication = {})
			-> PipelineNodeTask<Real, value_type> {
		auto completion_attachment =
				completion_attachment_node<Real>(request.options().completion);
		if (!completion_attachment) {
			return body_failure_task<value_type>(
					graph::NodeId{.stage = graph::StageId::completion, .index = 0},
					std::move(completion_attachment.error()));
		}
		auto const validation_node =
				graph::NodeId{.stage = graph::StageId::validation, .index = 0};
		auto validation = graph::submit_leaf(
				context, validation_node, graph::SemanticNode::request_validation, 0,
				[request = std::move(request)]() mutable
						-> std::expected<Request, PipelineStageFailure<Real>> {
					return std::move(request);
				});
		auto const approximation_node =
				graph::NodeId{.stage = graph::StageId::approximation, .index = 0};
		auto approximation_task = graph::dataflow_leaf_with_completion_metrics(
				context, approximation_node, graph::SemanticNode::remez_approximation,
				graph::transient_resource_metrics(0),
				graph::IndexedNodeTask<Request, PipelineStageFailure<Real>>{
						validation_node, std::move(validation)},
				[](auto const& result) noexcept -> graph::GraphEventMetrics {
					if (!result) {
						return {};
					}
					auto const& work = result->report().work();
					auto total =
							checked_add(work.linear_solves(), work.point_evaluations());
					total = total ? checked_add(*total, work.interval_evaluations())
					              : std::nullopt;
					return total ? graph::GraphEventMetrics{.logical_work = *total,
					                                        .has_logical_work = true}
					             : graph::GraphEventMetrics{};
				},
				[publication = std::move(publication)](Request&& owned)
						-> std::expected<FunctionApproximationState<Request>,
						                 PipelineStageFailure<Real>> {
					auto const policy = owned.options().retention;
					auto const retain_source = policy.source || policy.admitted_target;
					// Includes coefficient, alternation, root-isolation and provenance
					// payloads. The reservation adds its owner and evidence envelope;
					// this retention charge is not a bound on producer scratch or RSS.
					auto report_bytes = std::size_t{};
					if (retain_source) {
						auto plan = remez::detail::plan_remez_report_resources<Real>(
								owned.degree(), owned.remez_config());
						if (!plan) {
							return std::unexpected(stage_failure<Real>(
									PipelineFailureCode::approximation_failure,
									PipelineApproximationFailure<Real>{.cause = plan.error()}));
						}
						report_bytes = plan->report_payload_bytes;
					}
					auto reserved =
							reserve_pipeline_artifact<PipelineSourceEvidence<Real>>(
									PipelineRetentionState<Real>{.policy = policy,
									                             .publication = publication},
									retain_source, report_bytes);
					if (!reserved) {
						return std::unexpected(std::move(reserved.error()));
					}
					auto report = remez::detail::run_remez(
							owned.function(), owned.degree(), owned.domain_map(),
							owned.remez_config());
					if (!report) {
						return std::unexpected(stage_failure<Real>(
								PipelineFailureCode::approximation_failure,
								PipelineApproximationFailure<Real>{.cause = report.error()},
								reserved->state.evidence));
					}
					auto source = reserved->commit(
							PipelineSourceEvidence<Real>{FunctionSourceEvidence<Real>{
									.approximation = std::move(*report)}});
					if (retain_source) {
						reserved->state.evidence->source = source;
					}
					auto const& approximation =
							std::get<FunctionSourceEvidence<Real>>(*source).approximation;
					if (approximation.termination() !=
					    remez::RemezTermination::Certified) {
						auto retained = std::shared_ptr<remez::RemezReport<Real> const>{};
						if (retain_source) {
							retained = {source, std::addressof(approximation)};
						}
						return std::unexpected(stage_failure<Real>(
								PipelineFailureCode::approximation_failure,
								PipelineApproximationFailure<Real>{
										.report = std::move(retained),
										.termination = approximation.termination()},
								reserved->state.evidence));
					}
					return FunctionApproximationState<Request>{
							.request = std::move(owned),
							.source = std::move(source),
							.retention = std::move(reserved->state)};
				});
		auto const materialization_node =
				graph::NodeId{.stage = graph::StageId::materialization, .index = 0};
		auto materialization = graph::dataflow_leaf(
				context, materialization_node, graph::SemanticNode::target_materialize,
				0,
				graph::IndexedNodeTask<FunctionApproximationState<Request>,
				                       PipelineStageFailure<Real>>{
						approximation_node, std::move(approximation_task)},
				[](FunctionApproximationState<Request>&& state)
						-> std::expected<FunctionMaterializationState<Real>,
						                 PipelineStageFailure<Real>> {
					auto const count = static_cast<std::size_t>(
							state.report().polynomial().coefficients().size());
					if (count > state.request.options().preparation.max_coefficients) {
						return std::unexpected(resource_failure<Real>(
								PipelineInfrastructureFailureKind::coefficient_limit, count,
								state.request.options().preparation.max_coefficients,
								state.retention.evidence));
					}
					auto coefficients = state.report().polynomial().coefficients().eval();
					auto polynomial =
							polynomial::Chebyshev<Real>{std::move(coefficients), 0};
					return FunctionMaterializationState<Real>{
							.polynomial = std::move(polynomial),
							.source = std::move(state.source),
							.options = state.request.options(),
							.retention = std::move(state.retention)};
				});
		auto const preparation_node =
				graph::NodeId{.stage = graph::StageId::preparation, .index = 0};
		auto preparation = graph::dataflow_leaf(
				context, preparation_node, graph::SemanticNode::target_prepare, 0,
				graph::IndexedNodeTask<FunctionMaterializationState<Real>,
				                       PipelineStageFailure<Real>>{
						materialization_node, std::move(materialization)},
				[](FunctionMaterializationState<Real>&& state) {
					return prepare_retained_target<PipelineRoute::phases, Real>(
							state.polynomial, std::move(state.source),
							std::move(state.options), std::move(state.retention), true);
				});
		return submit_prepared_tail<Executor, Observer, Real,
		                            PipelineRoute::phases>(
				context, {preparation_node, std::move(preparation)},
				*completion_attachment);
	}
};

template <typename Request, PipelineRoute Route, bool AdmissionOnly = false>
struct PolynomialPipelineBuilder {
	using Real = typename Request::real_type;
	using value_type = std::conditional_t<AdmissionOnly,
	                                      AdmittedSynthesisTarget<Real>,
	                                      PipelineSynthesisValue<Real, Route>>;

	[[nodiscard]] static auto instance(Request const& request) noexcept
			-> std::size_t {
		return static_cast<std::size_t>(request.polynomial().size());
	}

	template <graph::GraphExecutor Executor, graph::GraphObserver Observer>
	[[nodiscard]] static auto submit(
			graph::GraphContext<Executor, Observer> const& context,
			Request request,
			std::shared_ptr<PipelineEvidenceState<Real>> publication = {})
			-> PipelineNodeTask<Real, value_type> {
		auto completion_attachment = std::optional<graph::NodeId>{};
		if constexpr (!AdmissionOnly) {
			auto planned =
					completion_attachment_node<Real>(request.options().completion);
			if (!planned) {
				return body_failure_task<value_type>(
						graph::NodeId{.stage = graph::StageId::completion, .index = 0},
						std::move(planned.error()));
			}
			completion_attachment = *planned;
		}
		auto const validation_node =
				graph::NodeId{.stage = graph::StageId::validation, .index = 0};
		auto validation = graph::submit_leaf(
				context, validation_node, graph::SemanticNode::request_validation, 0,
				[request = std::move(request)]() mutable
						-> std::expected<Request, PipelineStageFailure<Real>> {
					return std::move(request);
				});
		auto const materialization_node =
				graph::NodeId{.stage = graph::StageId::materialization, .index = 0};
		auto materialization = graph::dataflow_leaf(
				context, materialization_node, graph::SemanticNode::target_materialize,
				0,
				graph::IndexedNodeTask<Request, PipelineStageFailure<Real>>{
						validation_node, std::move(validation)},
				[publication = std::move(publication)](Request&& owned)
						-> std::expected<PolynomialMaterializationState<Request>,
						                 PipelineStageFailure<Real>> {
					auto admitted = admit_preparation<Real>(owned.polynomial(),
					                                        owned.options().preparation);
					if (!admitted) {
						return std::unexpected(std::move(admitted.error()));
					}
					auto const bytes = checked_multiply(
							static_cast<std::size_t>(owned.polynomial().size()),
							sizeof(std::complex<Real>));
					auto retention = PipelineRetentionState<Real>{
							.policy = owned.options().retention, .publication = publication};
					auto reserved =
							reserve_pipeline_artifact<PipelineSourceEvidence<Real>>(
									std::move(retention),
									owned.options().retention.source ||
											owned.options().retention.admitted_target,
									bytes);
					if (!reserved) {
						return std::unexpected(std::move(reserved.error()));
					}
					auto source = reserved->commit(PipelineSourceEvidence<Real>{
							snapshot_polynomial(owned.polynomial())});
					if (owned.options().retention.source ||
					    owned.options().retention.admitted_target) {
						reserved->state.evidence->source = source;
					}
					return PolynomialMaterializationState<Request>{
							.request = std::move(owned),
							.source = std::move(source),
							.retention = std::move(reserved->state)};
				});
		auto const preparation_node =
				graph::NodeId{.stage = graph::StageId::preparation, .index = 0};
		auto preparation = graph::dataflow_leaf(
				context, preparation_node, graph::SemanticNode::target_prepare, 0,
				graph::IndexedNodeTask<PolynomialMaterializationState<Request>,
				                       PipelineStageFailure<Real>>{
						materialization_node, std::move(materialization)},
				[](PolynomialMaterializationState<Request>&& state) {
					constexpr auto exact_scope =
							Request::polynomial_type::basis_v == polynomial::Basis::Chebyshev;
					return prepare_retained_target<Route, Real>(
							state.request.polynomial(), std::move(state.source),
							state.request.options(), std::move(state.retention), exact_scope);
				});
		if constexpr (AdmissionOnly) {
			return submit_prepared_admission<Executor, Observer, Real, Route>(
					context, {preparation_node, std::move(preparation)});
		} else {
			return submit_prepared_tail<Executor, Observer, Real, Route>(
					context, {preparation_node, std::move(preparation)},
					*completion_attachment);
		}
	}
};

template <PipelineReal Real, PipelineRoute Route>
struct PipelineBuilder<AdmittedSynthesisRequest<Real, Route>> final {
	using Request = AdmittedSynthesisRequest<Real, Route>;
	using value_type = PipelineSynthesisValue<Real, Route>;
	[[nodiscard]] static auto instance(Request const& request) noexcept
			-> std::size_t {
		return static_cast<std::size_t>(request.target().polynomial().size());
	}
	template <graph::GraphExecutor Executor, graph::GraphObserver Observer>
	[[nodiscard]] static auto submit(
			graph::GraphContext<Executor, Observer> const& context,
			Request request,
			std::shared_ptr<PipelineEvidenceState<Real>> publication = {})
			-> PipelineNodeTask<Real, value_type> {
		auto attachment =
				completion_attachment_node<Real>(request.options().completion);
		if (!attachment) {
			return body_failure_task<value_type>(
					graph::NodeId{.stage = graph::StageId::completion, .index = 0},
					std::move(attachment.error()));
		}
		auto const node =
				graph::NodeId{.stage = graph::StageId::preparation, .index = 0};
		auto prepared = graph::submit_leaf(
				context, node, graph::SemanticNode::target_prepare, 0,
				[request = std::move(request), publication = std::move(publication)]() {
					return PipelineAdmittedTargetFactory::prepare(
							request.target(), request.options(), publication);
				});
		return submit_prepared_tail<Executor, Observer, Real, Route>(
				context, {node, std::move(prepared)}, *attachment);
	}
};

template <typename Polynomial>
struct PipelineBuilder<PolynomialPhaseRequest<Polynomial>> final
    : PolynomialPipelineBuilder<PolynomialPhaseRequest<Polynomial>,
                                PipelineRoute::phases> {};

template <typename Polynomial>
struct PipelineBuilder<PolynomialControlRequest<Polynomial>> final
    : PolynomialPipelineBuilder<PolynomialControlRequest<Polynomial>,
                                PipelineRoute::controls> {};

template <typename Request>
struct AdmissionRequest final {
	using real_type = typename Request::real_type;
	using polynomial_type = typename Request::polynomial_type;
	static constexpr auto route = Request::route;
	Request request;
	[[nodiscard]] auto polynomial() const noexcept -> polynomial_type const& {
		return request.polynomial();
	}
	[[nodiscard]] auto options() const noexcept
			-> PipelineOptions<real_type> const& {
		return request.options();
	}
};

template <typename Request>
struct PipelineBuilder<AdmissionRequest<Request>> final
    : PolynomialPipelineBuilder<AdmissionRequest<Request>,
                                Request::route,
                                true> {};

template <typename Request>
using PipelineOperationResult =
		std::expected<typename PipelineBuilder<Request>::value_type,
		              PipelineFailure<typename Request::real_type>>;

/**
 * Submit an ordinary QSP pipeline into an existing graph context.
 *
 * Build-tree drivers use this installed-internal seam to select a compile-time
 * observer without adding profiler types or overloads to the public API. The
 * context remains the sole owner of the executor, observer, fenv, admission
 * state, and graph identity.
 */
template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          QSPPipelineRequest Request>
[[nodiscard]] auto submit_qsp_on_context(
		graph::GraphContext<Executor, Observer> const& context,
		Request request) -> hpx::future<PipelineOperationResult<Request>> {
	using Real = typename Request::real_type;
	using Result = PipelineOperationResult<Request>;
	try {
		auto const validation =
				graph::NodeId{.stage = graph::StageId::validation, .index = 0};
		auto seal =
				make_pipeline_root_seal<Real,
				                        typename PipelineBuilder<Request>::value_type>(
						context, validation);
		auto failure_root = validation;
		try {
			auto root = PipelineBuilder<Request>::submit(context, std::move(request),
			                                             seal.state->evidence);
			failure_root = root.node;
			bind_pipeline_root(std::move(root), seal.state, seal.construction);
		} catch (...) {
			seal.record_failure(failure_root,
			                    graph::implementation::classify_current_exception());
		}
		return std::move(seal.public_result);
	} catch (...) {
		auto const cause = graph::implementation::classify_current_exception();
		return hpx::make_ready_future(Result{std::unexpected(
				PipelineFailure<Real>{{.stage = PipelineStage::validation, .index = 0},
				                      infrastructure_code(cause.kind),
				                      PipelineInfrastructureFailure{
																	.kind = map_infrastructure_kind(cause.kind),
																	.requested = cause.requested,
																	.available = cause.available}})});
	}
}

template <graph::GraphExecutor Executor,
          graph::GraphObserver Observer,
          QSPPipelineRequest Request>
[[nodiscard]] auto submit_qsp_observed(Executor executor,
                                       Request request,
                                       graph::RootDescriptor root,
                                       std::size_t requested_workers,
                                       std::size_t effective_workers,
                                       Observer observer)
		-> hpx::future<PipelineOperationResult<Request>> {
	using Real = typename Request::real_type;
	using Result = PipelineOperationResult<Request>;
	try {
		root.instance = PipelineBuilder<Request>::instance(request);
		root.route = static_cast<std::uint64_t>(Request::route);
		auto const options = request.options();
		auto context = graph::make_graph_context(
				std::move(executor), root, requested_workers, effective_workers,
				graph::GraphOptions{.transient_workspace_capacity =
				                        options.max_graph_transient_workspace_bytes,
				                    .weiss_blocks = options.completion.block_execution},
				std::move(observer));
		if (!context) {
			auto const& cause = context.error();
			return hpx::make_ready_future(
					Result{std::unexpected(PipelineFailure<Real>{
							{.stage = PipelineStage::validation, .index = 0},
							infrastructure_code(cause.kind),
							PipelineInfrastructureFailure{
									.kind = map_infrastructure_kind(cause.kind),
									.requested = cause.requested,
									.available = cause.available}})});
		}
		return submit_qsp_on_context(*context, std::move(request));
	} catch (...) {
		auto const cause = graph::implementation::classify_current_exception();
		return hpx::make_ready_future(Result{std::unexpected(
				PipelineFailure<Real>{{.stage = PipelineStage::validation, .index = 0},
				                      infrastructure_code(cause.kind),
				                      PipelineInfrastructureFailure{
																	.kind = map_infrastructure_kind(cause.kind),
																	.requested = cause.requested,
																	.available = cause.available}})});
	}
}

}  // namespace qsp_tools::solvers::detail

#define QUEST_QSVT_QSP_PIPELINE_DECLARE_ALIASES 1
#ifndef QUEST_QSVT_QSP_DEFINING_ENTRY_TEMPLATES
#define QUEST_QSVT_QSP_ENTRY_SUBMIT_OBSERVED(Exec, Obs, Req)                   \
	extern template auto submit_qsp_observed<Exec, Obs, Req>(                  \
			Exec, Req, graph::RootDescriptor, std::size_t, std::size_t, Obs)       \
			-> hpx::future<PipelineOperationResult<Req>>;
#endif
#include "detail/qsp_pipeline_instantiations.inc"
#undef QUEST_QSVT_QSP_PIPELINE_DECLARE_ALIASES
#undef QUEST_QSVT_QSP_ENTRY_SUBMIT_OBSERVED

namespace qsp_tools::solvers {

template <qsp_tools::execution::QSPExecutor Executor,
          QSPPipelineRequest Request>
	requires requires(Request const& request) {
		typename Request::polynomial_type;
		request.polynomial();
	}
[[nodiscard]] auto admit_qsp(Executor executor, Request request)
		-> std::expected<AdmittedSynthesisTarget<typename Request::real_type>,
		                 PipelineFailure<typename Request::real_type>> {
	auto const workers = detail::nlft_graph::executor_worker_count(executor);
	return detail::submit_qsp_observed(
						 std::move(executor),
						 detail::AdmissionRequest<Request>{std::move(request)},
						 detail::graph::RootDescriptor{
								 .domain = std::uint64_t{0x51535041444d4954ULL},
								 .attempt = 0,
								 .route = static_cast<std::uint64_t>(Request::route)},
						 workers, workers, detail::graph::NoopObserver{})
	    .get();
}

template <qsp_tools::execution::QSPExecutor Executor,
          QSPPipelineRequest Request>
[[nodiscard]] auto submit_qsp(Executor executor, Request request)
		-> hpx::future<
				PipelineResult<typename Request::real_type, Request::route>> {
	auto const workers = detail::nlft_graph::executor_worker_count(executor);
	return detail::submit_qsp_observed(
			std::move(executor), std::move(request),
			detail::graph::RootDescriptor{
					.domain = std::uint64_t{0x51535050495045ULL},
					.attempt = 0,
					.route = static_cast<std::uint64_t>(Request::route)},
			workers, workers, detail::graph::NoopObserver{});
}

template <qsp_tools::execution::QSPExecutor Executor,
          QSPPipelineRequest Request>
[[nodiscard]] auto run_qsp(Executor executor, Request request)
		-> PipelineResult<typename Request::real_type, Request::route> {
	return submit_qsp(std::move(executor), std::move(request)).get();
}

}  // namespace qsp_tools::solvers
/** @endcond */

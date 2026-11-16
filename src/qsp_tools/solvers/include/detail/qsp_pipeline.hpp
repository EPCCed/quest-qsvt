#pragma once

#include "qsp_control_sequence.hpp"
#include "qsp_direct_certificate.hpp"
#include "qsp_executor.hpp"
#include "qsp_phase_convention.hpp"
#include "qsp_utils.hpp"

#include <hpx/modules/executors.hpp>
#include <hpx/modules/futures.hpp>

#include <cmath>
#include <compare>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace qsp_tools::solvers {

/** Endpoint types supported by the certified QSP pipeline. */
template <typename Real>
concept PipelineReal =
		quest_qsvt::intervals::production_interval_endpoint<Real>;

/** @cond INTERNAL */
namespace detail {
namespace graph = qsp_tools::detail::graph_execution;
struct PipelineReportFactory;
struct PipelineRequestFactory;
struct PipelineAdmittedTargetFactory;
struct PipelineFailureAccess;
struct PipelineCertificateFactory;
template <typename Request>
struct PipelineBuilder;
}  // namespace detail
/** @endcond */

/** Result route selected by one statically typed QSP request. */
enum class PipelineRoute : std::uint8_t { phases, controls };

/** Stable public pipeline stages used in failures and profiling. */
enum class PipelineStage : std::uint8_t {
	validation,
	approximation,
	materialization,
	preparation,
	normalization,
	norm,
	completion,
	inverse_nlft,
	reconstruction,
	lowering,
	report,
};

/** Stable stage/index location for one deterministic pipeline failure. */
struct PipelineFailureLocation final {
	PipelineStage stage{};
	std::size_t index{};
	auto operator<=>(PipelineFailureLocation const&) const = default;
};

/** Broad failure vocabulary used by driver retry policy. */
enum class PipelineFailureCode : std::uint8_t {
	invalid_request,
	invalid_configuration,
	approximation_failure,
	invalid_polynomial,
	basis_conversion_failure,
	non_contractive_target,
	convergence_failure,
	numerical_failure,
	resource_limit,
	executor_failure,
	unknown_failure,
};

/** Checked-request construction failures. */
enum class PipelineRequestFailure : std::uint8_t {
	invalid_degree,
	invalid_domain,
	invalid_tolerance,
	invalid_stage_policy,
	empty_polynomial,
	non_finite_polynomial,
	allocation_failure,
};

/** Infrastructure failure category translated at the public QSP root. */
enum class PipelineInfrastructureFailureKind : std::uint8_t {
	coefficient_limit,
	work_limit,
	workspace_limit,
	invalid_block_policy,
	index_overflow,
	floating_environment_capture,
	floating_environment_install,
	floating_environment_restore,
	allocation_failure,
	length_error,
	retention_limit,
	retention_allocation_failure,
	unexpected_exception,
};

/** Infrastructure/resource evidence retained outside numerical causes. */
struct PipelineInfrastructureFailure final {
	PipelineInfrastructureFailureKind kind{};
	std::size_t requested{};
	std::size_t available{};
	auto operator<=>(PipelineInfrastructureFailure const&) const = default;
};

template <PipelineReal Real>
struct PipelineApproximationFailure final {
	std::optional<remez::RemezFailure> cause;
	/** Complete report sharing its preallocated source owner, when available. */
	std::shared_ptr<remez::RemezReport<Real> const> report;
	/** Actual completed constructor stopping status, even without full retention.
	 */
	std::optional<remez::RemezTermination> termination;
};

enum class PipelineToleranceKind : std::uint8_t {
	projection,
	gamma_reconstruction,
	gamma_response,
	phase_response,
	outward_total,
};

template <PipelineReal Real>
struct PipelineToleranceFailure final {
	PipelineToleranceKind kind{};
	Real upper_bound{};
	Real tolerance{};
	std::optional<direct_certificate::Report<Real>> direct_report;
};

template <PipelineReal Real>
struct PipelineCompletionFailure final {
	weiss::Error cause;
	weiss::CompletionProgress<Real> facts;
};

template <PipelineReal Real>
using PipelineFailureCause = std::variant<PipelineRequestFailure,
                                          PipelineApproximationFailure<Real>,
                                          PipelineToleranceFailure<Real>,
                                          polynomial::PolynomialError,
                                          polynomial::SupNormFailure,
                                          weiss::Error,
                                          PipelineCompletionFailure<Real>,
                                          nlft::Error,
                                          direct_certificate::Failure,
                                          QSPPhaseError,
                                          PipelineInfrastructureFailure>;

/**
 * Independent preprocessing resource policy. Reusing an admitted target charges
 * its dense execution copy: N coefficients, their complex payload bytes and N
 * copy operations. Failure-retention owners have a separate byte policy.
 */
struct PipelinePreparationOptions final {
	std::size_t max_coefficients{std::size_t{1} << 20U};
	std::size_t max_workspace_bytes{std::size_t{1} << 30U};
	std::size_t max_work{std::size_t{1} << 33U};
};

/** Independent certified disc-norm policy used by Weiss admission. */
struct PipelineNormOptions final {
	std::size_t max_grid_size{std::size_t{1} << 20U};
	std::size_t max_workspace_bytes{std::size_t{1} << 30U};
	std::size_t max_work{std::size_t{1} << 33U};
};

/** Independent phase/control materialization and lowering policy. */
struct PipelineLoweringOptions final {
	std::size_t max_workspace_bytes{std::size_t{1} << 30U};
	std::size_t max_work{std::size_t{1} << 33U};
	/** Required immutable output and publication ownership, excluding allocator
	 * metadata. */
	std::size_t max_output_bytes{std::size_t{1} << 30U};
};

/** Explicitly selected upstream failure evidence, bounded independently of
 * required numerical output and selected additional analysis. */
struct PipelineRetentionOptions final {
	bool source{false};
	bool normalized_target{false};
	/** Retain the completed unit-disc bound and its exact normalized target. */
	bool norm_bound{false};
	/** Retain reusable admission together with its source, target and bound. */
	bool admitted_target{false};
	bool completion{false};
	/** Cumulative admitted payload/owner bytes, excluding allocator metadata. */
	std::size_t max_bytes{std::size_t{1} << 30U};
};

/** Independent, opt-in response-analysis selection and resource policy. */
struct PipelineAnalysisOptions final {
	bool phase_certificate{false};
	/** Original-source total; also selects the phase-response prerequisite. */
	bool phase_total_certificate{false};
	bool reflection_certificate{false};
	bool fast_diagnostic{false};
	direct_certificate::Options direct_certificate{};
	nlft::Options forward_nlft{};
	/** Retained exact target association and analysis values, excluding allocator
	 * metadata. */
	std::size_t max_owned_bytes{std::size_t{1} << 30U};
};

/** Complete per-stage policy for one unified QSP graph. */
template <PipelineReal Real>
struct PipelineOptions final {
	remez::RemezOptions<Real> remez{};
	Real projection_tolerance{static_cast<Real>(1e-12)};
	// Intermediate certified Weiss stopping budget for the committed catalog;
	// final reflection/phase response is independently certified below.
	Real completion_tolerance{static_cast<Real>(2e-12)};
	/** Positive required gap on the actual stored target, independent of residual
	 * stopping. */
	Real required_contractivity_margin{static_cast<Real>(2e-12)};
	// These are fixed direct-certificate acceptance budgets, separate from the
	// approximation and completion tolerances. Reports retain the actual
	// outward bounds, and the exported phase bound enters the application total.
	Real gamma_reconstruction_tolerance{static_cast<Real>(1e-11)};
	Real gamma_response_tolerance{static_cast<Real>(1e-11)};
	Real phase_response_tolerance{static_cast<Real>(1e-11)};
	PipelinePreparationOptions preparation{};
	PipelineNormOptions norm{};
	weiss::Options completion{};
	nlft::Options nlft{};
	direct_certificate::Options direct_certificate{};
	PipelineLoweringOptions lowering{};
	PipelineRetentionOptions retention{};
	PipelineAnalysisOptions analysis{};
	std::size_t max_graph_transient_workspace_bytes{
			std::numeric_limits<std::size_t>::max()};
	std::optional<Real> max_outward_response_error;
	bool collect_fast_diagnostic{false};
	bool verbose{false};
};

/** Exact canonical snapshot of an admitted polynomial source. */
template <PipelineReal Real>
struct PolynomialSourceSnapshot final {
	polynomial::Basis basis{polynomial::Basis::Monomial};
	Eigen::VectorX<std::complex<Real>> coefficients;
	int offset{};
	polynomial::BasisParams<Real> parameters{};
};

/** Function source evidence with the one affine map used by Remez. */
template <PipelineReal Real>
struct FunctionSourceEvidence final {
	remez::RemezReport<Real> approximation;
	[[nodiscard]] auto domain_map() const noexcept
			-> remez::RemezDomainMap<Real> const& {
		return approximation.polynomial().domain_map();
	}
};

template <PipelineReal Real>
using PipelineSourceEvidence =
		std::variant<FunctionSourceEvidence<Real>, PolynomialSourceSnapshot<Real>>;

/**
 * Immutable prepared analytic polynomial and its established unit-disc gap.
 * The route records the phase lift or analytic control interpretation. Copies
 * and moves share the exact source, prepared coefficients and bound evidence.
 */
template <PipelineReal Real>
class AdmittedSynthesisTarget final {
 public:
	using real_type = Real;
	using polynomial_type = qsp_tools::polynomial::Laurent<std::complex<Real>>;

	AdmittedSynthesisTarget(AdmittedSynthesisTarget const&) noexcept = default;
	AdmittedSynthesisTarget(AdmittedSynthesisTarget&& other) noexcept
			: AdmittedSynthesisTarget{other} {}
	auto operator=(AdmittedSynthesisTarget const&)
			-> AdmittedSynthesisTarget& = delete;
	auto operator=(AdmittedSynthesisTarget&&)
			-> AdmittedSynthesisTarget& = delete;

	[[nodiscard]] auto route() const noexcept -> PipelineRoute { return route_; }
	[[nodiscard]] auto polynomial() const noexcept -> polynomial_type const& {
		return *target_;
	}
	[[nodiscard]] auto source() const noexcept
			-> PipelineSourceEvidence<Real> const& {
		return *source_;
	}
	[[nodiscard]] auto norm_enclosure() const noexcept
			-> qsp_tools::polynomial::SupNormEnclosure<Real> const& {
		return enclosure_;
	}
	/** Outward lower bound on one minus the closed-unit-disc supremum. */
	[[nodiscard]] auto gap_lower_bound() const noexcept -> Real { return gap_; }
	[[nodiscard]] auto covers_margin(Real margin) const noexcept -> bool {
		return std::isfinite(margin) && margin > Real{} && margin <= gap_;
	}
	[[nodiscard]] auto original_support_shift() const noexcept -> int {
		return original_support_shift_;
	}
	[[nodiscard]] auto projection_upper_bound() const noexcept -> Real {
		return projection_upper_bound_;
	}

 private:
	friend struct detail::PipelineAdmittedTargetFactory;
	friend struct detail::PipelineRequestFactory;
	AdmittedSynthesisTarget(
			PipelineRoute route,
			std::shared_ptr<PipelineSourceEvidence<Real> const> source,
			std::shared_ptr<polynomial_type const> target,
			qsp_tools::polynomial::SupNormEnclosure<Real> enclosure,
			Real gap,
			std::size_t admission_work,
			Real projection,
			int shift,
			bool outward_total_available)
			: route_{route},
				source_{std::move(source)},
				target_{std::move(target)},
				enclosure_{std::move(enclosure)},
				gap_{gap},
				admission_work_{admission_work},
				projection_upper_bound_{projection},
				original_support_shift_{shift},
				outward_total_available_{outward_total_available} {}

	PipelineRoute route_;
	std::shared_ptr<PipelineSourceEvidence<Real> const> source_;
	std::shared_ptr<polynomial_type const> target_;
	qsp_tools::polynomial::SupNormEnclosure<Real> enclosure_;
	Real gap_;
	std::size_t admission_work_;
	Real projection_upper_bound_;
	int original_support_shift_;
	bool outward_total_available_;
};

/** Public summary of the admitted gamma-only NLFT plan and workspace. */
enum class PipelineNlftOperation : std::uint8_t { gamma };

/** Measurements captured after inverse execution releases its workspace. */
struct PipelineNlftTelemetry final {
	std::size_t resident_coefficients_bytes{};
	std::size_t leased_physical_bytes{};
	std::size_t active_coefficient_leases{};
	std::size_t active_leases{};
};

struct PipelineNlftEvidence final {
	PipelineNlftOperation operation{PipelineNlftOperation::gamma};
	std::size_t coefficient_count{};
	std::pair<int, int> a_support{};
	std::pair<int, int> b_support{};
	std::size_t logical_work{};
	std::size_t requested_workspace_bytes{};
	std::size_t admitted_workspace_bytes{};
	std::size_t known_resident_bytes{};
	std::size_t node_count{};
	std::size_t dependency_count{};
	std::size_t work_score_evaluations{};
	std::size_t forward_transforms{};
	std::size_t inverse_transforms{};
	std::optional<PipelineNlftTelemetry> final_telemetry;
};

/** Available non-authoritative fast-transform diagnostic bounds. */
template <PipelineReal Real>
struct FastReconstructionBounds final {
	Real pair_l1_upper_bound{};
	Real response_l1_upper_bound{};
};

enum class FastDiagnosticFailure : std::uint8_t {
	outward_residual_arithmetic,
};

using FastDiagnosticFailureCause =
		std::variant<nlft::Error, FastDiagnosticFailure>;

/** Disabled, available, or attempted-but-unavailable fast diagnostic. */
template <PipelineReal Real>
using FastReconstructionDiagnostic = std::optional<
		std::expected<FastReconstructionBounds<Real>, FastDiagnosticFailureCause>>;

/** Complete evidence shared by phase and control outcomes. */
template <PipelineReal Real>
struct PipelineReflectionEvidence final {
	weiss::CompletionReport<std::complex<Real>> completion;
	polynomial::Laurent<std::complex<Real>> normalized_target;
	std::shared_ptr<std::vector<std::complex<Real>> const>
			reflection_coefficients;
	direct_certificate::Report<Real> direct_certificate;
	PipelineNlftEvidence nlft;
	FastReconstructionDiagnostic<Real> fast_diagnostic;
	int original_support_shift{};
};

/** Atomic and derived evidence for a classic phase outcome. */
template <PipelineReal Real>
struct PhasePipelineEvidence final {
	Real projection_upper_bound{};
	direct_certificate::Report<Real> exported_phase_certificate;
	std::optional<Real> outward_total_upper_bound;
};

template <PipelineReal Real>
struct PhasePipelineOutcome final {
	WxSymmetricPhases<Real> phases;
	PhasePipelineEvidence<Real> evidence;
};

/** Generalized controls with explicitly pre-lowering evidence only. */
template <PipelineReal Real>
struct ControlPipelineOutcome final {
	GQSPControlSequence<Real> controls;
};

template <PipelineReal Real>
using PipelineOutcome =
		std::variant<PhasePipelineOutcome<Real>, ControlPipelineOutcome<Real>>;

/** Complete immutable report produced after every required graph node joins. */
template <PipelineReal Real>
class PipelineReport final {
 public:
	PipelineReport(PipelineReport const&) = default;
	PipelineReport(PipelineReport&&) noexcept = default;
	auto operator=(PipelineReport const&) -> PipelineReport& = delete;
	auto operator=(PipelineReport&&) noexcept -> PipelineReport& = delete;

	[[nodiscard]] auto source() const noexcept
			-> PipelineSourceEvidence<Real> const& {
		return source_;
	}
	[[nodiscard]] auto reflection() const noexcept
			-> PipelineReflectionEvidence<Real> const& {
		return reflection_;
	}
	[[nodiscard]] auto outcome() const noexcept -> PipelineOutcome<Real> const& {
		return outcome_;
	}
	/** Consume the route-specific result without copying phase/control storage.
	 */
	[[nodiscard]] auto into_outcome() && noexcept -> PipelineOutcome<Real> {
		return std::move(outcome_);
	}
	[[nodiscard]] auto options() const noexcept -> PipelineOptions<Real> const& {
		return options_;
	}
	[[nodiscard]] auto outward_total_upper_bound() const noexcept
			-> std::optional<Real> {
		if (auto const* phase =
		        std::get_if<PhasePipelineOutcome<Real>>(&outcome_)) {
			return phase->evidence.outward_total_upper_bound;
		}
		return std::nullopt;
	}

 private:
	friend struct detail::PipelineReportFactory;
	template <typename Request>
	friend struct detail::PipelineBuilder;

	PipelineReport(PipelineSourceEvidence<Real> source,
	               PipelineReflectionEvidence<Real> reflection,
	               PipelineOutcome<Real> outcome,
	               PipelineOptions<Real> options)
			: source_{std::move(source)},
				reflection_{std::move(reflection)},
				outcome_{std::move(outcome)},
				options_{std::move(options)} {}

	PipelineSourceEvidence<Real> source_;
	PipelineReflectionEvidence<Real> reflection_;
	PipelineOutcome<Real> outcome_;
	PipelineOptions<Real> options_;
};

template <PipelineReal Real>
struct NumericalPhaseResult;
template <PipelineReal Real>
struct NumericalControlResult;

template <PipelineReal Real>
struct PipelinePartialEvidence;

/** Compact facts established by mandatory numerical synthesis. Workspace values
 * are algorithmic models; final NLFT telemetry remains separately optional. */
template <PipelineReal Real>
struct PipelineNumericalFacts final {
	Real admitted_gap_lower_bound{};
	Real completion_residual_upper_bound{};
	std::size_t completion_iterations{};
	std::size_t completion_final_grid_size{};
	std::size_t completion_peak_grid_size{};
	std::size_t completion_final_workspace_bytes{};
	std::size_t completion_peak_workspace_bytes{};
	std::size_t completion_charged_work{};
	std::size_t output_owned_bytes{};
	PipelineNlftEvidence inverse;
	int original_support_shift{};
	Real projection_upper_bound{};
};

/** Numerical classic phases; this value makes no response-error guarantee. */
template <PipelineReal Real>
struct NumericalPhaseResult final {
	WxSymmetricPhases<Real> phases;
	PipelineNumericalFacts<Real> facts;
};

/** Numerical generalized controls; reflection bounds do not certify these
 * gates. */
template <PipelineReal Real>
struct NumericalControlResult final {
	GQSPControlSequence<Real> controls;
	PipelineNumericalFacts<Real> facts;
};

/** Selected analysis cannot establish its requested mathematical scope. */
enum class PipelineAnalysisUnavailable : std::uint8_t {
	source_scope,
	phase_prerequisite,
};

/** Scalar failure facts available after numerical output has completed. */
using PipelineExecutionFailureCause =
		std::variant<direct_certificate::Failure,
		             nlft::Error,
		             FastDiagnosticFailure,
		             PipelineAnalysisUnavailable,
		             PipelineInfrastructureFailure>;

/** Recoverable execution failure after numerical completion, including root
 * publication and analysis scheduling; this is independent of analysis
 * selection. */
struct PipelineExecutionFailure final {
	PipelineFailureLocation location;
	PipelineFailureCode code;
	PipelineExecutionFailureCause cause;
};

/** A selected additional analysis was attempted but is unavailable. */
template <PipelineReal Real>
struct PipelineAnalysisFailure final {
	PipelineFailureLocation location;
	PipelineFailureCode code;
	PipelineExecutionFailureCause cause;
};

/** Unrequested, completed, or attempted-but-unavailable additional analysis. */
template <typename Value, PipelineReal Real>
using AnalysisOutcome =
		std::optional<std::expected<Value, PipelineAnalysisFailure<Real>>>;

/** Bound on the exported classic phase response for this exact target/output.
 */
template <PipelineReal Real>
class PhaseResponseCertificate final {
 public:
	[[nodiscard]] auto report() const noexcept
			-> direct_certificate::Report<Real> const& {
		return report_;
	}
	[[nodiscard]] auto target() const noexcept
			-> polynomial::Laurent<std::complex<Real>> const& {
		return *target_;
	}
	[[nodiscard]] auto numerical() const noexcept
			-> std::shared_ptr<NumericalPhaseResult<Real> const> const& {
		return numerical_;
	}

 private:
	friend struct detail::PipelineCertificateFactory;
	PhaseResponseCertificate(
			direct_certificate::Report<Real> report,
			std::shared_ptr<polynomial::Laurent<std::complex<Real>> const> target,
			std::shared_ptr<NumericalPhaseResult<Real> const> numerical)
			: report_{std::move(report)},
				target_{std::move(target)},
				numerical_{std::move(numerical)} {}
	direct_certificate::Report<Real> report_;
	std::shared_ptr<polynomial::Laurent<std::complex<Real>> const> target_;
	std::shared_ptr<NumericalPhaseResult<Real> const> numerical_;
};

/** Reflection-response bound whose mathematical scope ends before lowering.
 * Exact target, completed factor, and reflection coefficients remain owned;
 * numerical() associates this analysis with its originating numerical result.
 */
template <PipelineReal Real, PipelineRoute Route = PipelineRoute::controls>
class ReflectionResponseCertificate final {
	using Numerical = std::conditional_t<Route == PipelineRoute::phases,
	                                     NumericalPhaseResult<Real>,
	                                     NumericalControlResult<Real>>;

 public:
	[[nodiscard]] auto report() const noexcept
			-> direct_certificate::Report<Real> const& {
		return report_;
	}
	[[nodiscard]] auto target() const noexcept
			-> polynomial::Laurent<std::complex<Real>> const& {
		return *target_;
	}
	[[nodiscard]] auto reflection_coefficients() const noexcept
			-> std::span<std::complex<Real> const> {
		return *reflection_;
	}
	[[nodiscard]] auto completion() const noexcept
			-> weiss::CompletionReport<std::complex<Real>> const& {
		return *completion_;
	}
	[[nodiscard]] auto numerical() const noexcept
			-> std::shared_ptr<Numerical const> const& {
		return numerical_;
	}

 private:
	friend struct detail::PipelineCertificateFactory;
	ReflectionResponseCertificate(
			direct_certificate::Report<Real> report,
			std::shared_ptr<polynomial::Laurent<std::complex<Real>> const> target,
			std::shared_ptr<std::vector<std::complex<Real>> const> reflection,
			std::shared_ptr<weiss::CompletionReport<std::complex<Real>> const>
					completion,
			std::shared_ptr<Numerical const> numerical)
			: report_{std::move(report)},
				target_{std::move(target)},
				reflection_{std::move(reflection)},
				completion_{std::move(completion)},
				numerical_{std::move(numerical)} {}
	direct_certificate::Report<Real> report_;
	std::shared_ptr<polynomial::Laurent<std::complex<Real>> const> target_;
	std::shared_ptr<std::vector<std::complex<Real>> const> reflection_;
	std::shared_ptr<weiss::CompletionReport<std::complex<Real>> const>
			completion_;
	std::shared_ptr<Numerical const> numerical_;
};

/** Original-source approximation, projection, and phase-response bound. The
 * source interpretation and exact phase certificate remain immutably owned. */
template <PipelineReal Real>
class PhaseTotalCertificate final {
 public:
	[[nodiscard]] auto upper_bound() const noexcept -> Real {
		return upper_bound_;
	}
	[[nodiscard]] auto source() const noexcept
			-> PipelineSourceEvidence<Real> const& {
		return *source_;
	}
	[[nodiscard]] auto phase_certificate() const noexcept
			-> PhaseResponseCertificate<Real> const& {
		return phase_;
	}
	[[nodiscard]] auto numerical() const noexcept
			-> std::shared_ptr<NumericalPhaseResult<Real> const> const& {
		return phase_.numerical();
	}

 private:
	friend struct detail::PipelineCertificateFactory;
	PhaseTotalCertificate(
			Real upper_bound,
			std::shared_ptr<PipelineSourceEvidence<Real> const> source,
			PhaseResponseCertificate<Real> phase)
			: upper_bound_{upper_bound},
				source_{std::move(source)},
				phase_{std::move(phase)} {}
	Real upper_bound_;
	std::shared_ptr<PipelineSourceEvidence<Real> const> source_;
	PhaseResponseCertificate<Real> phase_;
};

template <PipelineReal Real>
struct ControlAnalysis final {
	AnalysisOutcome<ReflectionResponseCertificate<Real>, Real>
			reflection_certificate;
	AnalysisOutcome<FastReconstructionBounds<Real>, Real> fast_diagnostic;
};

template <PipelineReal Real>
struct PhaseAnalysis final {
	AnalysisOutcome<PhaseResponseCertificate<Real>, Real> phase_certificate;
	AnalysisOutcome<PhaseTotalCertificate<Real>, Real> total_certificate;
	AnalysisOutcome<ReflectionResponseCertificate<Real, PipelineRoute::phases>,
	                Real>
			reflection_certificate;
	AnalysisOutcome<FastReconstructionBounds<Real>, Real> fast_diagnostic;
};

/** Classic synthesis with immutable completed numerical ownership. */
template <PipelineReal Real>
struct PhaseSynthesisResult final {
	std::shared_ptr<NumericalPhaseResult<Real> const> numerical;
	PhaseAnalysis<Real> analysis;
	std::optional<PipelineExecutionFailure> execution_failure;
	std::shared_ptr<PipelinePartialEvidence<Real> const> retained;
};

/** Generalized synthesis with immutable completed numerical ownership. */
template <PipelineReal Real>
struct ControlSynthesisResult final {
	std::shared_ptr<NumericalControlResult<Real> const> numerical;
	ControlAnalysis<Real> analysis;
	std::optional<PipelineExecutionFailure> execution_failure;
	std::shared_ptr<PipelinePartialEvidence<Real> const> retained;
};

template <PipelineReal Real, PipelineRoute Route>
using PipelineSynthesisValue =
		std::conditional_t<Route == PipelineRoute::phases,
		                   PhaseSynthesisResult<Real>,
		                   ControlSynthesisResult<Real>>;

/** Evidence retained when a downstream stage fails after upstream success. */
template <PipelineReal Real>
struct PipelinePartialEvidence final {
	std::shared_ptr<PipelineSourceEvidence<Real> const> source;
	std::shared_ptr<polynomial::Laurent<std::complex<Real>> const>
			normalized_target;
	std::optional<int> original_support_shift;
	std::optional<Real> projection_upper_bound;
	std::optional<Real> admitted_gap_lower_bound;
	/** Completed bound for normalized_target on its stated disc, without an
	 * admission claim when the required gap was not established. */
	std::shared_ptr<polynomial::SupNormEnclosure<Real> const> norm_bound;
	/** Present only after the requested margin was established. */
	std::shared_ptr<AdmittedSynthesisTarget<Real> const> admitted_target;
	std::shared_ptr<weiss::CompletionReport<std::complex<Real>> const> completion;
	std::optional<PipelineNlftEvidence> nlft;
	std::shared_ptr<std::vector<std::complex<Real>> const>
			reflection_coefficients;
	std::optional<direct_certificate::Report<Real>> direct_certificate;
	AnalysisOutcome<FastReconstructionBounds<Real>, Real> fast_diagnostic;
	std::optional<WxSymmetricPhases<Real>> lowered_phases;
	std::shared_ptr<GQSPControlSequence<Real> const> lowered_controls;
	AnalysisOutcome<PhaseResponseCertificate<Real>, Real> phase_certificate;
	AnalysisOutcome<PhaseTotalCertificate<Real>, Real> total_certificate;
	AnalysisOutcome<ReflectionResponseCertificate<Real>, Real>
			reflection_certificate;
	AnalysisOutcome<ReflectionResponseCertificate<Real, PipelineRoute::phases>,
	                Real>
			phase_reflection_certificate;
	std::optional<PipelineExecutionFailure> execution_failure;
	std::shared_ptr<NumericalPhaseResult<Real> const> numerical_phases;
	std::shared_ptr<NumericalControlResult<Real> const> numerical_controls;
};

/** A certified requirement is evaluated without repeating synthesis or
 * analysis. */
enum class CertifiedAcceptanceFailure : std::uint8_t {
	invalid_requirement,
	analysis_unrequested,
	analysis_unavailable,
	output_mismatch,
	bound_exceeded,
};

template <PipelineReal Real>
struct PhaseRequirements final {
	Real max_response_error{static_cast<Real>(1e-11)};
	std::optional<Real> max_total_error;
};

template <PipelineReal Real>
struct CertifiedPhaseResult final {
	PhaseSynthesisResult<Real> result;
};

template <PipelineReal Real>
struct PhaseAcceptanceFailure final {
	CertifiedAcceptanceFailure reason;
	PhaseSynthesisResult<Real> result;
	std::optional<Real> established_upper_bound;
};

/** Accept a completed phase bound, retaining the supplied result on rejection.
 */
template <PipelineReal Real>
[[nodiscard]] auto require_certified(PhaseSynthesisResult<Real> result,
                                     PhaseRequirements<Real> requirements = {})
		-> std::expected<CertifiedPhaseResult<Real>, PhaseAcceptanceFailure<Real>> {
	auto reject =
			[&](CertifiedAcceptanceFailure reason,
			    std::optional<Real> bound =
			        std::nullopt) -> std::expected<CertifiedPhaseResult<Real>,
			                                       PhaseAcceptanceFailure<Real>> {
		return std::unexpected(
				PhaseAcceptanceFailure<Real>{reason, std::move(result), bound});
	};
	if (!std::isfinite(requirements.max_response_error) ||
	    requirements.max_response_error < Real{} ||
	    (requirements.max_total_error &&
	     (!std::isfinite(*requirements.max_total_error) ||
	      *requirements.max_total_error < Real{})))
		return reject(CertifiedAcceptanceFailure::invalid_requirement);
	auto const& analysis = result.analysis.phase_certificate;
	if (!analysis)
		return reject(CertifiedAcceptanceFailure::analysis_unrequested);
	if (!*analysis)
		return reject(CertifiedAcceptanceFailure::analysis_unavailable);
	if (!result.numerical || analysis->value().numerical() != result.numerical)
		return reject(CertifiedAcceptanceFailure::output_mismatch);
	auto bound = analysis->value().report().response_upper_bound();
	if (bound > requirements.max_response_error)
		return reject(CertifiedAcceptanceFailure::bound_exceeded, bound);
	if (requirements.max_total_error) {
		auto const& total = result.analysis.total_certificate;
		if (!total)
			return reject(CertifiedAcceptanceFailure::analysis_unrequested);
		if (!*total)
			return reject(CertifiedAcceptanceFailure::analysis_unavailable);
		if (total->value().numerical() != result.numerical)
			return reject(CertifiedAcceptanceFailure::output_mismatch);
		auto const total_bound = total->value().upper_bound();
		if (total_bound > *requirements.max_total_error)
			return reject(CertifiedAcceptanceFailure::bound_exceeded, total_bound);
	}
	return CertifiedPhaseResult<Real>{std::move(result)};
}

/** Acceptance of the recovered reflection response, without a gate-response
 * claim. */
template <PipelineReal Real>
struct ReflectionRequirements final {
	Real max_response_error{static_cast<Real>(1e-11)};
};
template <PipelineReal Real>
struct CertifiedReflectionResult final {
	ControlSynthesisResult<Real> result;
};
template <PipelineReal Real>
struct ReflectionAcceptanceFailure final {
	CertifiedAcceptanceFailure reason;
	ControlSynthesisResult<Real> result;
	std::optional<Real> established_upper_bound;
};

/** Accept a reflection bound while preserving the supplied controls on
 * rejection. */
template <PipelineReal Real>
[[nodiscard]] auto require_certified(
		ControlSynthesisResult<Real> result,
		ReflectionRequirements<Real> requirements = {})
		-> std::expected<CertifiedReflectionResult<Real>,
		                 ReflectionAcceptanceFailure<Real>> {
	auto reject = [&](CertifiedAcceptanceFailure reason,
	                  std::optional<Real> bound = std::nullopt)
			-> std::expected<CertifiedReflectionResult<Real>,
			                 ReflectionAcceptanceFailure<Real>> {
		return std::unexpected(
				ReflectionAcceptanceFailure<Real>{reason, std::move(result), bound});
	};
	if (!std::isfinite(requirements.max_response_error) ||
	    requirements.max_response_error < Real{})
		return reject(CertifiedAcceptanceFailure::invalid_requirement);
	auto const& analysis = result.analysis.reflection_certificate;
	if (!analysis)
		return reject(CertifiedAcceptanceFailure::analysis_unrequested);
	if (!*analysis)
		return reject(CertifiedAcceptanceFailure::analysis_unavailable);
	if (!result.numerical || analysis->value().numerical() != result.numerical)
		return reject(CertifiedAcceptanceFailure::output_mismatch);
	auto bound = analysis->value().report().response_upper_bound();
	if (bound > requirements.max_response_error)
		return reject(CertifiedAcceptanceFailure::bound_exceeded, bound);
	return CertifiedReflectionResult<Real>{std::move(result)};
}

/** Deterministic typed failure from one unified QSP graph. */
template <PipelineReal Real>
class PipelineFailure final {
 public:
	PipelineFailure(
			PipelineFailureLocation location,
			PipelineFailureCode code,
			PipelineFailureCause<Real> cause,
			std::shared_ptr<PipelinePartialEvidence<Real> const> evidence = {})
			: location_{location},
				code_{code},
				cause_{std::move(cause)},
				evidence_{std::move(evidence)} {}

	[[nodiscard]] auto location() const noexcept -> PipelineFailureLocation {
		return location_;
	}
	[[nodiscard]] auto code() const noexcept -> PipelineFailureCode {
		return code_;
	}
	[[nodiscard]] auto cause() const noexcept
			-> PipelineFailureCause<Real> const& {
		return cause_;
	}
	[[nodiscard]] auto available_evidence() const noexcept
			-> std::shared_ptr<PipelinePartialEvidence<Real> const> const& {
		return evidence_;
	}
	/** Already captured completion progress, including on later infrastructure
	 * failures. Absence means no progress snapshot was captured. */
	[[nodiscard]] auto completion_progress() const noexcept
			-> std::optional<weiss::CompletionProgress<Real>> const& {
		return completion_progress_;
	}

 private:
	friend struct detail::PipelineFailureAccess;
	PipelineFailureLocation location_{};
	PipelineFailureCode code_{PipelineFailureCode::unknown_failure};
	PipelineFailureCause<Real> cause_;
	std::shared_ptr<PipelinePartialEvidence<Real> const> evidence_;
	std::optional<weiss::CompletionProgress<Real>> completion_progress_;
};

template <PipelineReal Real, PipelineRoute Route = PipelineRoute::phases>
using PipelineResult =
		std::expected<PipelineSynthesisValue<Real, Route>, PipelineFailure<Real>>;

/** @cond INTERNAL */
namespace detail {

template <typename Type>
struct PolynomialRequestTraits;

template <typename Scalar, polynomial::Basis BasisValue>
struct PolynomialRequestTraits<polynomial::Polynomial<Scalar, BasisValue>>
		final {
	using scalar_type = Scalar;
	using real_type = real_t<Scalar>;
	static constexpr auto basis = BasisValue;
};

template <typename Type>
concept PipelinePolynomial =
		requires {
			typename PolynomialRequestTraits<std::remove_cvref_t<Type>>::scalar_type;
			typename PolynomialRequestTraits<std::remove_cvref_t<Type>>::real_type;
		} &&
		PipelineReal<
				typename PolynomialRequestTraits<std::remove_cvref_t<Type>>::real_type>;

template <PipelineReal Real>
[[nodiscard]] auto request_failure(
		PipelineRequestFailure cause,
		PipelineFailureCode code = PipelineFailureCode::invalid_request)
		-> PipelineFailure<Real> {
	return PipelineFailure<Real>{
			{.stage = PipelineStage::validation, .index = 0}, code, cause};
}

template <PipelineReal Real>
[[nodiscard]] auto valid_tolerance(Real value) noexcept -> bool {
	return std::isfinite(value) && value > Real{} && value < Real{1};
}

template <PipelineReal Real>
[[nodiscard]] auto valid_common_options(PipelineOptions<Real> const& options)
		-> bool {
	return valid_tolerance(options.completion_tolerance) &&
	       valid_tolerance(options.required_contractivity_margin) &&
	       valid_tolerance(options.gamma_reconstruction_tolerance) &&
	       valid_tolerance(options.gamma_response_tolerance) &&
	       options.preparation.max_coefficients != 0 &&
	       options.preparation.max_workspace_bytes != 0 &&
	       options.preparation.max_work != 0 && options.norm.max_grid_size != 0 &&
	       options.norm.max_workspace_bytes != 0 && options.norm.max_work != 0 &&
	       options.completion.max_iterations != 0 &&
	       options.completion.max_grid_size != 0 &&
	       options.completion.max_workspace_bytes != 0 &&
	       options.completion.max_work != 0 && options.nlft.max_work != 0 &&
	       options.nlft.max_resident_bytes != 0 &&
	       options.direct_certificate.max_work != 0 &&
	       options.direct_certificate.max_workspace_bytes != 0 &&
	       options.lowering.max_workspace_bytes != 0 &&
	       options.lowering.max_output_bytes != 0 &&
	       options.lowering.max_work != 0 &&
	       options.max_graph_transient_workspace_bytes != 0;
}

template <PipelineReal Real>
[[nodiscard]] auto valid_phase_options(PipelineOptions<Real> const& options)
		-> bool {
	return valid_common_options(options) &&
	       valid_tolerance(options.projection_tolerance) &&
	       valid_tolerance(options.phase_response_tolerance) &&
	       (!options.max_outward_response_error ||
	        (std::isfinite(*options.max_outward_response_error) &&
	         *options.max_outward_response_error >= Real{}));
}

template <typename Poly>
[[nodiscard]] auto finite_polynomial(Poly const& polynomial) -> bool {
	return polynomial.size() > 0 && polynomial.coeffs_dense().allFinite();
}

template <typename Poly>
[[nodiscard]] auto snapshot_polynomial(Poly const& polynomial)
		-> PolynomialSourceSnapshot<
				typename PolynomialRequestTraits<Poly>::real_type> {
	using Real = typename PolynomialRequestTraits<Poly>::real_type;
	using Complex = std::complex<Real>;
	return PolynomialSourceSnapshot<Real>{
			.basis = Poly::basis_v,
			.coefficients = polynomial.coeffs_dense().template cast<Complex>().eval(),
			.offset = polynomial.offset(),
			.parameters = polynomial.params()};
}

}  // namespace detail
/** @endcond */

/** Owned statically dispatched function-to-phase request. */
template <PipelineReal Real, typename Callable>
	requires remez::CertifyingRemezFunction<Callable, Real>
class FunctionPhaseRequest final {
 public:
	using real_type = Real;
	using callable_type = Callable;
	static constexpr auto route = PipelineRoute::phases;

	FunctionPhaseRequest(FunctionPhaseRequest const&) = default;
	FunctionPhaseRequest(FunctionPhaseRequest&&) noexcept = default;
	auto operator=(FunctionPhaseRequest const&)
			-> FunctionPhaseRequest& = default;
	auto operator=(FunctionPhaseRequest&&) noexcept
			-> FunctionPhaseRequest& = default;

	[[nodiscard]] auto function() const noexcept -> Callable const& {
		return function_;
	}
	[[nodiscard]] auto degree() const noexcept -> int { return degree_; }
	[[nodiscard]] auto domain_map() const noexcept
			-> remez::RemezDomainMap<Real> const& {
		return domain_map_;
	}
	[[nodiscard]] auto remez_config() const noexcept
			-> remez::RemezConfig<Real> const& {
		return remez_config_;
	}
	[[nodiscard]] auto options() const noexcept -> PipelineOptions<Real> const& {
		return options_;
	}

 private:
	template <typename Request>
	friend struct detail::PipelineBuilder;
	friend struct detail::PipelineRequestFactory;
	template <PipelineReal R, typename Function>
	friend auto make_function_phase_request(Function&&,
	                                        int,
	                                        critical_point::interval_t<R>,
	                                        PipelineOptions<R>)
			-> std::expected<FunctionPhaseRequest<R, std::remove_cvref_t<Function>>,
			                 PipelineFailure<R>>;

	FunctionPhaseRequest(Callable function,
	                     int degree,
	                     remez::RemezDomainMap<Real> domain_map,
	                     remez::RemezConfig<Real> remez_config,
	                     PipelineOptions<Real> options)
			: function_{std::move(function)},
				degree_{degree},
				domain_map_{std::move(domain_map)},
				remez_config_{std::move(remez_config)},
				options_{std::move(options)} {}

	Callable function_;
	int degree_{};
	remez::RemezDomainMap<Real> domain_map_;
	remez::RemezConfig<Real> remez_config_;
	PipelineOptions<Real> options_;
};

template <PipelineReal Real, typename Function>
	requires remez::OwnableCertifyingRemezFunction<Function, Real>
[[nodiscard]] auto make_function_phase_request(
		Function&& function,
		int degree,
		critical_point::interval_t<Real> domain =
				critical_point::interval_t<Real>{Real{-1}, Real{1}},
		PipelineOptions<Real> options = {})
		-> std::expected<FunctionPhaseRequest<Real, std::remove_cvref_t<Function>>,
		                 PipelineFailure<Real>>;

template <detail::PipelinePolynomial Polynomial>
class PolynomialPhaseRequest final {
 public:
	using polynomial_type = Polynomial;
	using real_type =
			typename detail::PolynomialRequestTraits<Polynomial>::real_type;
	static constexpr auto route = PipelineRoute::phases;

	[[nodiscard]] auto polynomial() const noexcept -> Polynomial const& {
		return polynomial_;
	}
	[[nodiscard]] auto options() const noexcept
			-> PipelineOptions<real_type> const& {
		return options_;
	}

 private:
	template <typename Request>
	friend struct detail::PipelineBuilder;
	friend struct detail::PipelineRequestFactory;
	template <typename Poly>
	friend auto make_polynomial_phase_request(
			Poly&&,
			PipelineOptions<typename detail::PolynomialRequestTraits<
					std::remove_cvref_t<Poly>>::real_type>)
			-> std::expected<PolynomialPhaseRequest<std::remove_cvref_t<Poly>>,
			                 PipelineFailure<typename detail::PolynomialRequestTraits<
													 std::remove_cvref_t<Poly>>::real_type>>;

	PolynomialPhaseRequest(Polynomial polynomial,
	                       PipelineOptions<real_type> options)
			: polynomial_{std::move(polynomial)}, options_{std::move(options)} {}

	Polynomial polynomial_;
	PipelineOptions<real_type> options_;
};

template <detail::PipelinePolynomial Polynomial>
class PolynomialControlRequest final {
 public:
	using polynomial_type = Polynomial;
	using real_type =
			typename detail::PolynomialRequestTraits<Polynomial>::real_type;
	static constexpr auto route = PipelineRoute::controls;

	[[nodiscard]] auto polynomial() const noexcept -> Polynomial const& {
		return polynomial_;
	}
	[[nodiscard]] auto options() const noexcept
			-> PipelineOptions<real_type> const& {
		return options_;
	}

 private:
	template <typename Request>
	friend struct detail::PipelineBuilder;
	friend struct detail::PipelineRequestFactory;
	template <typename Poly>
	friend auto make_polynomial_control_request(
			Poly&&,
			PipelineOptions<typename detail::PolynomialRequestTraits<
					std::remove_cvref_t<Poly>>::real_type>)
			-> std::expected<PolynomialControlRequest<std::remove_cvref_t<Poly>>,
			                 PipelineFailure<typename detail::PolynomialRequestTraits<
													 std::remove_cvref_t<Poly>>::real_type>>;

	PolynomialControlRequest(Polynomial polynomial,
	                         PipelineOptions<real_type> options)
			: polynomial_{std::move(polynomial)}, options_{std::move(options)} {}

	Polynomial polynomial_;
	PipelineOptions<real_type> options_;
};

/** A statically routed synthesis request sharing an already admitted target. */
template <PipelineReal Real, PipelineRoute Route>
class AdmittedSynthesisRequest final {
 public:
	using real_type = Real;
	static constexpr auto route = Route;
	[[nodiscard]] auto target() const noexcept
			-> AdmittedSynthesisTarget<Real> const& {
		return target_;
	}
	[[nodiscard]] auto options() const noexcept -> PipelineOptions<Real> const& {
		return options_;
	}

 private:
	friend struct detail::PipelineRequestFactory;
	AdmittedSynthesisRequest(AdmittedSynthesisTarget<Real> target,
	                         PipelineOptions<Real> options)
			: target_{std::move(target)}, options_{std::move(options)} {}
	AdmittedSynthesisTarget<Real> target_;
	PipelineOptions<Real> options_;
};

/** @cond INTERNAL */
namespace detail {

struct PipelineRequestFactory final {
	template <PipelineReal Real>
	[[nodiscard]] static auto has_certified_total_scope(
			AdmittedSynthesisTarget<Real> const& target) noexcept -> bool {
		return target.outward_total_available_;
	}

	template <PipelineReal Real, PipelineRoute Route>
	[[nodiscard]] static auto admitted(AdmittedSynthesisTarget<Real> target,
	                                   PipelineOptions<Real> options)
			-> AdmittedSynthesisRequest<Real, Route> {
		return {std::move(target), std::move(options)};
	}

	template <PipelineReal Real, typename Callable>
	[[nodiscard]] static auto function(Callable callable,
	                                   int degree,
	                                   remez::RemezDomainMap<Real> domain_map,
	                                   remez::RemezConfig<Real> remez_config,
	                                   PipelineOptions<Real> options)
			-> FunctionPhaseRequest<Real, Callable> {
		return FunctionPhaseRequest<Real, Callable>{
				std::move(callable), degree, std::move(domain_map),
				std::move(remez_config), std::move(options)};
	}

	template <PipelinePolynomial Polynomial>
	[[nodiscard]] static auto phase(
			Polynomial polynomial,
			PipelineOptions<typename PolynomialRequestTraits<Polynomial>::real_type>
					options) -> PolynomialPhaseRequest<Polynomial> {
		return PolynomialPhaseRequest<Polynomial>{std::move(polynomial),
		                                          std::move(options)};
	}

	template <PipelinePolynomial Polynomial>
	[[nodiscard]] static auto control(
			Polynomial polynomial,
			PipelineOptions<typename PolynomialRequestTraits<Polynomial>::real_type>
					options) -> PolynomialControlRequest<Polynomial> {
		return PolynomialControlRequest<Polynomial>{std::move(polynomial),
		                                            std::move(options)};
	}
};

}  // namespace detail
/** @endcond */

template <PipelineReal Real, typename Function>
	requires remez::OwnableCertifyingRemezFunction<Function, Real>
[[nodiscard]] auto make_function_phase_request(
		Function&& function,
		int degree,
		critical_point::interval_t<Real> domain,
		PipelineOptions<Real> options)
		-> std::expected<FunctionPhaseRequest<Real, std::remove_cvref_t<Function>>,
		                 PipelineFailure<Real>> {
	if (degree < 0) {
		return std::unexpected(
				detail::request_failure<Real>(PipelineRequestFailure::invalid_degree));
	}
	if (!detail::valid_phase_options(options)) {
		return std::unexpected(detail::request_failure<Real>(
				PipelineRequestFailure::invalid_stage_policy,
				PipelineFailureCode::invalid_configuration));
	}
	auto domain_map = remez::RemezDomainMap<Real>::create(domain);
	if (!domain_map) {
		return std::unexpected(
				detail::request_failure<Real>(PipelineRequestFailure::invalid_domain));
	}
	auto remez_config = remez::RemezConfig<Real>::create(options.remez);
	if (!remez_config) {
		return std::unexpected(detail::request_failure<Real>(
				PipelineRequestFailure::invalid_stage_policy,
				PipelineFailureCode::invalid_configuration));
	}
	try {
		return detail::PipelineRequestFactory::function<Real>(
				std::remove_cvref_t<Function>{std::forward<Function>(function)}, degree,
				std::move(*domain_map), std::move(*remez_config), std::move(options));
	} catch (std::bad_alloc const&) {
		return std::unexpected(detail::request_failure<Real>(
				PipelineRequestFailure::allocation_failure,
				PipelineFailureCode::resource_limit));
	} catch (std::length_error const&) {
		return std::unexpected(detail::request_failure<Real>(
				PipelineRequestFailure::allocation_failure,
				PipelineFailureCode::resource_limit));
	}
}

template <typename Polynomial>
	requires detail::PipelinePolynomial<std::remove_cvref_t<Polynomial>> &&
	         std::constructible_from<std::remove_cvref_t<Polynomial>, Polynomial>
[[nodiscard]] auto make_polynomial_phase_request(
		Polynomial&& polynomial,
		PipelineOptions<typename detail::PolynomialRequestTraits<
				std::remove_cvref_t<Polynomial>>::real_type> options = {})
		-> std::expected<PolynomialPhaseRequest<std::remove_cvref_t<Polynomial>>,
		                 PipelineFailure<typename detail::PolynomialRequestTraits<
												 std::remove_cvref_t<Polynomial>>::real_type>> {
	using Poly = std::remove_cvref_t<Polynomial>;
	using Real = typename detail::PolynomialRequestTraits<Poly>::real_type;
	constexpr auto has_certified_total_scope =
			Poly::basis_v == polynomial::Basis::Chebyshev;
	try {
		auto owned = Poly{std::forward<Polynomial>(polynomial)};
		if (!detail::finite_polynomial(owned)) {
			return std::unexpected(detail::request_failure<Real>(
					owned.size() == 0 ? PipelineRequestFailure::empty_polynomial
					                  : PipelineRequestFailure::non_finite_polynomial));
		}
		if (!detail::valid_phase_options(options) ||
		    (options.max_outward_response_error && !has_certified_total_scope)) {
			return std::unexpected(detail::request_failure<Real>(
					PipelineRequestFailure::invalid_stage_policy,
					PipelineFailureCode::invalid_configuration));
		}
		return detail::PipelineRequestFactory::phase(std::move(owned),
		                                             std::move(options));
	} catch (std::bad_alloc const&) {
		return std::unexpected(detail::request_failure<Real>(
				PipelineRequestFailure::allocation_failure,
				PipelineFailureCode::resource_limit));
	} catch (std::length_error const&) {
		return std::unexpected(detail::request_failure<Real>(
				PipelineRequestFailure::allocation_failure,
				PipelineFailureCode::resource_limit));
	}
}

template <typename Polynomial>
	requires detail::PipelinePolynomial<std::remove_cvref_t<Polynomial>> &&
	         std::constructible_from<std::remove_cvref_t<Polynomial>, Polynomial>
[[nodiscard]] auto make_polynomial_control_request(
		Polynomial&& polynomial,
		PipelineOptions<typename detail::PolynomialRequestTraits<
				std::remove_cvref_t<Polynomial>>::real_type> options = {})
		-> std::expected<PolynomialControlRequest<std::remove_cvref_t<Polynomial>>,
		                 PipelineFailure<typename detail::PolynomialRequestTraits<
												 std::remove_cvref_t<Polynomial>>::real_type>> {
	using Poly = std::remove_cvref_t<Polynomial>;
	using Real = typename detail::PolynomialRequestTraits<Poly>::real_type;
	try {
		auto owned = Poly{std::forward<Polynomial>(polynomial)};
		if (!detail::finite_polynomial(owned)) {
			return std::unexpected(detail::request_failure<Real>(
					owned.size() == 0 ? PipelineRequestFailure::empty_polynomial
					                  : PipelineRequestFailure::non_finite_polynomial));
		}
		// Remez and phase-only fields are intentionally unreachable on this route.
		if (!detail::valid_common_options(options) ||
		    options.max_outward_response_error.has_value()) {
			return std::unexpected(detail::request_failure<Real>(
					PipelineRequestFailure::invalid_stage_policy,
					PipelineFailureCode::invalid_configuration));
		}
		return detail::PipelineRequestFactory::control(std::move(owned),
		                                               std::move(options));
	} catch (std::bad_alloc const&) {
		return std::unexpected(detail::request_failure<Real>(
				PipelineRequestFailure::allocation_failure,
				PipelineFailureCode::resource_limit));
	} catch (std::length_error const&) {
		return std::unexpected(detail::request_failure<Real>(
				PipelineRequestFailure::allocation_failure,
				PipelineFailureCode::resource_limit));
	}
}

/** @cond INTERNAL */
namespace detail {
template <PipelineRoute Route, PipelineReal Real>
[[nodiscard]] auto make_admitted_request(
		AdmittedSynthesisTarget<Real> const& target,
		PipelineOptions<Real> options)
		-> std::expected<AdmittedSynthesisRequest<Real, Route>,
		                 PipelineFailure<Real>> {
	auto const valid = Route == PipelineRoute::phases
	                       ? valid_phase_options(options)
	                       : valid_common_options(options) &&
	                             !options.max_outward_response_error;
	if (!valid || target.route() != Route) {
		return std::unexpected(
				request_failure<Real>(PipelineRequestFailure::invalid_stage_policy,
				                      PipelineFailureCode::invalid_configuration));
	}
	if constexpr (Route == PipelineRoute::phases) {
		if (options.max_outward_response_error &&
		    !PipelineRequestFactory::has_certified_total_scope(target)) {
			return std::unexpected(
					request_failure<Real>(PipelineRequestFailure::invalid_stage_policy,
					                      PipelineFailureCode::invalid_configuration));
		}
		if (target.projection_upper_bound() > options.projection_tolerance) {
			return std::unexpected(PipelineFailure<Real>{
					{.stage = PipelineStage::preparation, .index = 0},
					PipelineFailureCode::invalid_polynomial,
					PipelineToleranceFailure<Real>{
							.kind = PipelineToleranceKind::projection,
							.upper_bound = target.projection_upper_bound(),
							.tolerance = options.projection_tolerance,
							.direct_report = std::nullopt}});
		}
	}
	if (!target.covers_margin(options.required_contractivity_margin)) {
		return std::unexpected(
				PipelineFailure<Real>{{.stage = PipelineStage::norm, .index = 0},
				                      PipelineFailureCode::convergence_failure,
				                      weiss::Error::InsufficientContractivityMargin});
	}
	return PipelineRequestFactory::admitted<Real, Route>(target,
	                                                     std::move(options));
}
}  // namespace detail
/** @endcond */

/** Reuse a phase target when its established gap covers the requested margin.
 */
template <PipelineReal Real>
[[nodiscard]] auto make_admitted_phase_request(
		AdmittedSynthesisTarget<Real> const& target,
		PipelineOptions<Real> options = {})
		-> std::expected<AdmittedSynthesisRequest<Real, PipelineRoute::phases>,
		                 PipelineFailure<Real>> {
	return detail::make_admitted_request<PipelineRoute::phases>(
			target, std::move(options));
}

/** Reuse a control target when its established gap covers the requested margin.
 */
template <PipelineReal Real>
[[nodiscard]] auto make_admitted_control_request(
		AdmittedSynthesisTarget<Real> const& target,
		PipelineOptions<Real> options = {})
		-> std::expected<AdmittedSynthesisRequest<Real, PipelineRoute::controls>,
		                 PipelineFailure<Real>> {
	return detail::make_admitted_request<PipelineRoute::controls>(
			target, std::move(options));
}

template <typename Request>
concept QSPPipelineRequest = requires(Request const& request) {
	typename Request::real_type;
	requires PipelineReal<typename Request::real_type>;
	{ Request::route } -> std::convertible_to<PipelineRoute>;
	{
		request.options()
	} -> std::same_as<PipelineOptions<typename Request::real_type> const&>;
};

template <qsp_tools::execution::QSPExecutor Executor,
          QSPPipelineRequest Request>
[[nodiscard]] auto submit_qsp(Executor executor, Request request)
		-> hpx::future<PipelineResult<typename Request::real_type, Request::route>>;

template <qsp_tools::execution::QSPExecutor Executor,
          QSPPipelineRequest Request>
[[nodiscard]] auto run_qsp(Executor executor, Request request)
		-> PipelineResult<typename Request::real_type, Request::route>;

}  // namespace qsp_tools::solvers

#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <new>
#include <numeric>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

#ifdef _OPENMP
#include <omp.h>
#endif

#include <boost/multiprecision/cpp_int.hpp>

#include "polynomial/disc_norm.hpp"

#include "disc_norm_adaptive.hpp"
#include "disc_norm_general.hpp"
#include "disc_norm_general_evidence.hpp"

namespace qsp_tools::polynomial::detail {

struct DiscNormWorkLedger {
	std::size_t coefficient_scans{};
	std::size_t interval_operations{};
	std::size_t exact_geometry_proofs{};

	[[nodiscard]] auto add_coefficient_scans(std::size_t count = 1)
			-> std::expected<void, SupNormFailure> {
		if (count > std::numeric_limits<std::size_t>::max() - coefficient_scans) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		coefficient_scans += count;
		return {};
	}

	[[nodiscard]] auto add_interval_operations(std::size_t count = 1)
			-> std::expected<void, SupNormFailure> {
		if (count > std::numeric_limits<std::size_t>::max() - interval_operations) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		interval_operations += count;
		return {};
	}

	[[nodiscard]] auto add_exact_geometry_proofs(std::size_t count = 1)
			-> std::expected<void, SupNormFailure> {
		if (count >
		    std::numeric_limits<std::size_t>::max() - exact_geometry_proofs) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		exact_geometry_proofs += count;
		return {};
	}
};

/** Source-private pure selector for the locked resource-preflight order. */
class DiscNormResourceSelector final {
 public:
	struct ResourcesCleared {};
	struct ResourceInconclusive {};
	using Decision = std::
			variant<ResourcesCleared, ResourceInconclusive, SupNormResourceEvidence>;

	struct Requirements {
		std::optional<SupNormResourceRequirement> workspace_peak_bytes;
		std::optional<SupNormResourceRequirement> live_arcs;
		std::optional<SupNormResourceRequirement> grid_size;
		std::optional<SupNormResourceRequirement> refinement_count;
		std::optional<SupNormResourceRequirement> adaptive_work;
	};

	struct Current {
		std::size_t workspace_peak_bytes;
		std::size_t live_arcs;
		std::size_t grid_size;
		std::size_t refinement_count;
		std::size_t adaptive_work_units;
	};

	template <quest_qsvt::intervals::production_interval_endpoint Real>
	[[nodiscard]] static auto select(Requirements requirements,
	                                 Current current,
	                                 SupNormConfig<Real> const& config)
			-> std::expected<Decision, SupNormFailure> {
		auto const admissible = [](auto const& requirement, std::size_t consumed) {
			return !requirement || requirement->lower_bound() >= consumed;
		};
		if (current.workspace_peak_bytes > config.maximum_workspace_bytes() ||
		    current.live_arcs > config.maximum_arc_count() ||
		    current.grid_size > config.maximum_grid_size() ||
		    current.refinement_count > config.maximum_refinements() ||
		    current.adaptive_work_units > config.maximum_adaptive_work() ||
		    !admissible(requirements.workspace_peak_bytes,
		                current.workspace_peak_bytes) ||
		    !admissible(requirements.live_arcs, current.live_arcs) ||
		    !admissible(requirements.grid_size, current.grid_size) ||
		    !admissible(requirements.refinement_count, current.refinement_count) ||
		    !admissible(requirements.adaptive_work, current.adaptive_work_units)) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}

		auto make_evidence = [&](SupNormResourceKind kind,
		                         SupNormResourceRequirement requirement) {
			auto const selected_current = [&] {
				switch (kind) {
					case SupNormResourceKind::WorkspacePeakBytes:
						return current.workspace_peak_bytes;
					case SupNormResourceKind::LiveArcs:
						return current.live_arcs;
					case SupNormResourceKind::GridSize:
						return current.grid_size;
					case SupNormResourceKind::RefinementCount:
						return current.refinement_count;
					case SupNormResourceKind::AdaptiveWork:
						return current.adaptive_work_units;
				}
				return std::size_t{};
			}();
			return SupNormResourceEvidence{kind,
			                               selected_current,
			                               requirement.lower_bound(),
			                               requirement.upper_bound(),
			                               requirements.workspace_peak_bytes,
			                               requirements.live_arcs,
			                               requirements.grid_size,
			                               requirements.refinement_count,
			                               requirements.adaptive_work};
		};
		struct StageResult {
			std::optional<SupNormResourceEvidence> evidence;
			bool cleared{};
		};
		auto select_stage =
				[&](SupNormResourceKind kind, auto const& requirement,
		        std::size_t cap) -> std::expected<StageResult, SupNormFailure> {
			if (!requirement) {
				return StageResult{};
			}
			if (requirement->lower_bound() > cap) {
				return StageResult{make_evidence(kind, *requirement), false};
			}
			if (kind == SupNormResourceKind::WorkspacePeakBytes &&
			    cap == std::numeric_limits<std::size_t>::max()) {
				// This one public sentinel disables prospective workspace admission.
				// It is a policy skip, not a claim that an unknown upper bound was
				// proved; later representability and allocation checks still run.
				return StageResult{std::nullopt, true};
			}
			if (requirement->upper_bound() && *requirement->upper_bound() <= cap) {
				return StageResult{std::nullopt, true};
			}
			return StageResult{std::nullopt, false};
		};

		auto selected = select_stage(SupNormResourceKind::WorkspacePeakBytes,
		                             requirements.workspace_peak_bytes,
		                             config.maximum_workspace_bytes());
		if (!selected) {
			return std::unexpected(selected.error());
		}
		if (selected->evidence) {
			return Decision{std::move(*selected->evidence)};
		}
		if (!selected->cleared) {
			return Decision{ResourceInconclusive{}};
		}
		selected = select_stage(SupNormResourceKind::LiveArcs,
		                        requirements.live_arcs, config.maximum_arc_count());
		if (!selected) {
			return std::unexpected(selected.error());
		}
		if (selected->evidence) {
			return Decision{std::move(*selected->evidence)};
		}
		if (!selected->cleared) {
			return Decision{ResourceInconclusive{}};
		}
		if (requirements.grid_size.has_value() ==
		    requirements.refinement_count.has_value()) {
			return Decision{ResourceInconclusive{}};
		}
		if (requirements.grid_size) {
			selected =
					select_stage(SupNormResourceKind::GridSize, requirements.grid_size,
			                 config.maximum_grid_size());
		} else {
			selected = select_stage(SupNormResourceKind::RefinementCount,
			                        requirements.refinement_count,
			                        config.maximum_refinements());
		}
		if (!selected) {
			return std::unexpected(selected.error());
		}
		if (selected->evidence) {
			return Decision{std::move(*selected->evidence)};
		}
		if (!selected->cleared) {
			return Decision{ResourceInconclusive{}};
		}
		selected = select_stage(SupNormResourceKind::AdaptiveWork,
		                        requirements.adaptive_work,
		                        config.maximum_adaptive_work());
		if (!selected) {
			return std::unexpected(selected.error());
		}
		return selected->evidence  ? Decision{std::move(*selected->evidence)}
		       : selected->cleared ? Decision{ResourcesCleared{}}
		                           : Decision{ResourceInconclusive{}};
	}

	template <quest_qsvt::intervals::production_interval_endpoint Real>
	[[nodiscard]] static auto select_general_preparation(
			general_disc::GeneralLedgerSnapshot const& retained,
			general_disc::GeneralLedgerSnapshot const& prospective,
			SupNormConfig<Real> const& config)
			-> std::expected<Decision, SupNormFailure> {
		if (!general_disc::valid_general_snapshot(retained) ||
		    !general_disc::valid_general_snapshot(prospective) ||
		    retained.stage == prospective.stage ||
		    retained.historical_peak_bytes > config.maximum_workspace_bytes() ||
		    retained.work.adaptive_work_units > config.maximum_adaptive_work() ||
		    prospective.historical_peak_bytes < retained.historical_peak_bytes ||
		    prospective.work.adaptive_work_units <
		        retained.work.adaptive_work_units) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto const workspace =
				SupNormResourceRequirement::exact(prospective.historical_peak_bytes);
		auto const work =
				SupNormResourceRequirement::exact(prospective.work.adaptive_work_units);
		auto make_evidence = [&](SupNormResourceKind kind, std::size_t current,
		                         SupNormResourceRequirement const& requirement) {
			return SupNormResourceEvidence{kind,
			                               current,
			                               requirement.lower_bound(),
			                               requirement.upper_bound(),
			                               workspace,
			                               std::nullopt,
			                               std::nullopt,
			                               std::nullopt,
			                               work};
		};
		if (workspace.lower_bound() > config.maximum_workspace_bytes()) {
			return Decision{make_evidence(SupNormResourceKind::WorkspacePeakBytes,
			                              retained.historical_peak_bytes, workspace)};
		}
		if (work.lower_bound() > config.maximum_adaptive_work()) {
			return Decision{make_evidence(SupNormResourceKind::AdaptiveWork,
			                              retained.work.adaptive_work_units, work)};
		}
		return Decision{ResourcesCleared{}};
	}

	template <quest_qsvt::intervals::production_interval_endpoint Real>
	[[nodiscard]] static auto select_general_cover_action(
			general_disc::GeneralAction action,
			general_disc::GeneralLedgerSnapshot const& retained,
			general_disc::GeneralLedgerSnapshot const& prospective,
			SupNormConfig<Real> const& config)
			-> std::expected<Decision, SupNormFailure> {
		if ((action != general_disc::GeneralAction::InitialBuild &&
		     action != general_disc::GeneralAction::DirectBatch) ||
		    !general_disc::valid_general_snapshot(retained) ||
		    !general_disc::valid_general_snapshot(prospective) ||
		    !general_disc::general_snapshot_within_caps(retained, config)) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto const canonical =
				general_disc::implementation::canonical_resource_requirements(
						action, retained, prospective);
		if (!canonical) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto requirement = [](auto const& sealed)
				-> std::expected<std::optional<SupNormResourceRequirement>,
		                     SupNormFailure> {
			if (!sealed) {
				return std::nullopt;
			}
			if (!sealed->upper_bound) {
				return SupNormResourceRequirement::at_least(sealed->lower_bound);
			}
			return SupNormResourceRequirement::enclosed(sealed->lower_bound,
			                                            *sealed->upper_bound)
			    .transform([](auto value) {
						return std::optional<SupNormResourceRequirement>{value};
					});
		};
		auto workspace = requirement((*canonical)[0]);
		auto live_arcs = requirement((*canonical)[1]);
		auto grid_size = requirement((*canonical)[2]);
		auto refinements = requirement((*canonical)[3]);
		auto adaptive_work = requirement((*canonical)[4]);
		if (!workspace || !live_arcs || !grid_size || !refinements ||
		    !adaptive_work) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto selected = select(
				Requirements{.workspace_peak_bytes = std::move(*workspace),
		                 .live_arcs = std::move(*live_arcs),
		                 .grid_size = std::move(*grid_size),
		                 .refinement_count = std::move(*refinements),
		                 .adaptive_work = std::move(*adaptive_work)},
				Current{.workspace_peak_bytes = retained.historical_peak_bytes,
		            .live_arcs = retained.current_live_arcs,
		            .grid_size = retained.work.final_grid_size,
		            .refinement_count = retained.work.arc_refinements,
		            .adaptive_work_units = retained.work.adaptive_work_units},
				config);
		if (!selected) {
			return std::unexpected(selected.error());
		}
		if (auto const* rejected = std::get_if<SupNormResourceEvidence>(&*selected);
		    rejected &&
		    !general_disc::valid_general_resource_transition(
						action, retained, prospective,
						general_disc::snapshot_general_resource(*rejected), config)) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		return selected;
	}
};

namespace general_disc {

template <quest_qsvt::intervals::production_interval_endpoint Real>
class GeneralWorkingFactory final {
 public:
	using Certificate = GeneralEvidenceCertificate<Real>;

	[[nodiscard]] static constexpr auto native_completion(
			GeneralFingerprint<Real> fingerprint,
			GeneralLedgerSnapshot retained)
			-> std::expected<Certificate, SupNormFailure> {
		return Certificate::native_completion(std::move(fingerprint), retained);
	}

	[[nodiscard]] static constexpr auto conversion_and_classification()
			-> GeneralActionPlan {
		return GeneralActionPlan::conversion_and_classification();
	}

	[[nodiscard]] static constexpr auto trim_execution(
			GeneralTrimExecutionPlan plan) -> GeneralActionPlan {
		return GeneralActionPlan::trim_execution(plan);
	}

	[[nodiscard]] static constexpr auto prepared_working(
			GeneralFingerprint<Real> fingerprint,
			GeneralActionPlan plan,
			GeneralLedgerSnapshot retained,
			GeneralLedgerSnapshot committed)
			-> std::expected<Certificate, SupNormFailure> {
		return Certificate::prepared_working(std::move(fingerprint),
		                                     std::move(plan), retained, committed);
	}

	[[nodiscard]] static constexpr auto rejected_preparation(
			GeneralFingerprint<Real> fingerprint,
			GeneralActionPlan plan,
			GeneralLedgerSnapshot retained,
			GeneralLedgerSnapshot prospective,
			GeneralResourceSnapshot resource)
			-> std::expected<Certificate, SupNormFailure> {
		return Certificate::rejected_preparation(std::move(fingerprint),
		                                         std::move(plan), retained,
		                                         prospective, std::move(resource));
	}
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
class GeneralReportFinalizer final {
 public:
	using Certificate = GeneralEvidenceCertificate<Real>;

	[[nodiscard]] static auto seal(GeneralReportView<Real> const& report)
			-> GeneralReportSeal<Real> {
		return GeneralReportSeal<Real>{report};
	}

	[[nodiscard]] static auto finalize(Certificate const& certificate,
	                                   GeneralLedgerSnapshot reported,
	                                   GeneralReportView<Real> const& report)
			-> std::expected<Certificate, SupNormFailure> {
		return certificate.finalized_for_report(reported, seal(report));
	}
};

}  // namespace general_disc

namespace adaptive {

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto seal_rejected_direct_transition(
		InitialEvidence<Real> const& initial,
		std::size_t parent_count,
		SupNormConfig<Real> const& config)
		-> std::expected<RejectedDirectEvidence<Real>, SupNormFailure> {
	auto const& report_base = initial.ledger_snapshot();
	auto retained = report_base;
	if (retained.work.total_work_units >
	        std::numeric_limits<std::size_t>::max() - 3 ||
	    retained.work.interval_operations >
	        std::numeric_limits<std::size_t>::max() - 3) {
		return std::unexpected(SupNormFailure::AccountingOverflow);
	}
	retained.work.total_work_units += 3;
	retained.work.interval_operations += 3;
	auto timeline = MemoryTimeline<Real>{
			retained.retained_coefficient_count, retained.current_live_arcs,
			retained.historical_peak_bytes, retained.arc_pool_capacity,
			retained.heap_capacity};
	auto projection = project_direct_memory(timeline, parent_count);
	if (!projection) {
		return std::unexpected(SupNormFailure::AccountingOverflow);
	}
	if (retained.retained_coefficient_count == 0) {
		return std::unexpected(SupNormFailure::InvalidSupport);
	}
	auto four_coefficients = implementation::checked_multiply(
			retained.retained_coefficient_count, std::size_t{4});
	auto split_work =
			four_coefficients
					? implementation::checked_add(*four_coefficients, std::size_t{3})
					: std::expected<std::size_t, Failure>{
								std::unexpected(Failure::ResourceOverflow)};
	auto action_work =
			split_work ? implementation::checked_multiply(parent_count, *split_work)
								 : std::expected<std::size_t, Failure>{
											 std::unexpected(Failure::ResourceOverflow)};
	auto twice_parents =
			implementation::checked_multiply(parent_count, std::size_t{2});
	auto recurrence_per_parent = implementation::checked_multiply(
			retained.retained_coefficient_count - 1, std::size_t{4});
	auto four_recurrences = recurrence_per_parent
	                            ? implementation::checked_multiply(
																		parent_count, *recurrence_per_parent)
	                            : std::expected<std::size_t, Failure>{
																		std::unexpected(Failure::ResourceOverflow)};
	if (!split_work || !action_work || !twice_parents || !recurrence_per_parent ||
	    !four_recurrences) {
		return std::unexpected(SupNormFailure::AccountingOverflow);
	}
	auto prospective = retained;
	auto add = [](std::size_t& value,
	              std::size_t increment) -> std::expected<void, SupNormFailure> {
		if (increment > std::numeric_limits<std::size_t>::max() - value) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		value += increment;
		return {};
	};
	for (auto [field, increment] :
	     std::array<std::pair<std::size_t*, std::size_t>, 9>{
					 {{&prospective.work.total_work_units, *action_work},
	          {&prospective.work.adaptive_work_units, *action_work},
	          {&prospective.work.native_recurrence_steps, *four_recurrences},
	          {&prospective.work.adaptive_native_recurrence_steps,
	           *four_recurrences},
	          {&prospective.work.point_evaluations, *twice_parents},
	          {&prospective.work.adaptive_point_evaluations, *twice_parents},
	          {&prospective.work.arcs_constructed, *twice_parents},
	          {&prospective.work.arcs_evaluated, *twice_parents},
	          {&prospective.work.arc_refinements, parent_count}}}) {
		auto charged = add(*field, increment);
		if (!charged) {
			return std::unexpected(charged.error());
		}
	}
	prospective.work.current_live_arcs = projection->committed_live_arcs();
	prospective.work.peak_live_arcs =
			std::max(prospective.work.peak_live_arcs, projection->staged_live_arcs());
	prospective.current_live_arcs = projection->committed_live_arcs();
	prospective.historical_peak_bytes = projection->required_peak_bytes();
	prospective.arc_pool_capacity = projection->pool_capacity();
	prospective.heap_capacity = projection->heap_capacity();
	prospective.memory.logical_workspace_peak_bytes =
			projection->required_peak_bytes();
	prospective.memory.arc_pool_bytes =
			std::max(prospective.memory.arc_pool_bytes, projection->pool_bytes());
	prospective.memory.heap_id_bytes =
			std::max(prospective.memory.heap_id_bytes, projection->heap_bytes());
	prospective.memory.pending_child_bytes =
			std::max(prospective.memory.pending_child_bytes,
	             projection->pending_child_bytes());
	prospective.memory.transition_index_bytes =
			std::max(prospective.memory.transition_index_bytes,
	             projection->transition_index_bytes());

	auto const requirements = DiscNormResourceSelector::Requirements{
			.workspace_peak_bytes =
					SupNormResourceRequirement::exact(projection->required_peak_bytes()),
			.live_arcs =
					SupNormResourceRequirement::exact(projection->staged_live_arcs()),
			.grid_size = std::nullopt,
			.refinement_count =
					SupNormResourceRequirement::exact(prospective.work.arc_refinements),
			.adaptive_work = SupNormResourceRequirement::exact(
					prospective.work.adaptive_work_units)};
	auto selected = DiscNormResourceSelector::select(
			requirements,
			DiscNormResourceSelector::Current{
					retained.memory.logical_workspace_peak_bytes,
					retained.work.current_live_arcs, retained.work.final_grid_size,
					retained.work.arc_refinements, retained.work.adaptive_work_units},
			config);
	if (!selected) {
		return std::unexpected(selected.error());
	}
	if (!std::holds_alternative<SupNormResourceEvidence>(*selected)) {
		return std::unexpected(SupNormFailure::InvalidEnclosure);
	}
	auto resource = std::get<SupNormResourceEvidence>(std::move(*selected));
	return RejectedDirectEvidence<Real>{
			SupNormWork{retained.work},
			initial.memory(),
			SupNormWork{prospective.work},
			SupNormMemoryEvidence{prospective.memory},
			std::move(resource),
			AdaptiveEvidenceCertificate::rejected_transition(
					AdaptiveTransitionAction::DirectBatch, report_base, retained,
					prospective)};
}

}  // namespace adaptive

[[nodiscard]] inline auto charge_interval_operations(DiscNormWorkLedger* ledger,
                                                     std::size_t count = 1)
		-> std::expected<void, SupNormFailure> {
	return ledger ? ledger->add_interval_operations(count)
	              : std::expected<void, SupNormFailure>{};
}

[[nodiscard]] inline auto charge_exact_geometry_proofs(
		DiscNormWorkLedger* ledger,
		std::size_t count = 1) -> std::expected<void, SupNormFailure> {
	return ledger ? ledger->add_exact_geometry_proofs(count)
	              : std::expected<void, SupNormFailure>{};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto closed_disc_contains_zero_exact(
		std::complex<Real> center,
		Real radius,
		DiscNormWorkLedger* ledger = nullptr)
		-> std::expected<bool, SupNormFailure>;

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto finite_complex_magnitude_enclosure(
		std::complex<Real> value,
		DiscNormWorkLedger* ledger = nullptr)
		-> std::expected<quest_qsvt::intervals::interval<Real>, SupNormFailure>;

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto validate_disc_norm_floating_environment()
		-> std::expected<void, SupNormFailure> {
	if constexpr (!(std::numeric_limits<Real>::denorm_min() > Real{} &&
	                std::numeric_limits<Real>::denorm_min() <
	                    std::numeric_limits<Real>::min())) {
		// The interval kernels and exact-gap-to-endpoint bridge require gradual
		// underflow. Unsupported endpoint models fail as a typed environment
		// precondition rather than silently weakening an outward bound.
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	} else {
		// Volatile loads force a runtime arithmetic probe without relying on a
		// vendor control register. There is no standard mechanism for tests to
		// toggle FTZ/DAZ, so only the compatible success path is portable.
		Real volatile minimum_normal = std::numeric_limits<Real>::min();
		Real volatile two = Real{2};
		Real volatile half = minimum_normal / two;
		Real volatile smallest_denormal = std::numeric_limits<Real>::denorm_min();
		Real volatile normal_plus_denormal = minimum_normal + smallest_denormal;
		if (!(half > Real{} && half < std::numeric_limits<Real>::min()) ||
		    !(normal_plus_denormal > minimum_normal)) {
			return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
		}
	}
	return {};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
struct GeneralCandidateReplayMetadata {
	std::size_t source_coefficient_capacity{};
	std::size_t working_coefficient_capacity{};
	std::size_t working_active_span{};
	general_disc::GeneralPreparationScope preparation_scope{};
	std::size_t source_coefficient_payload_bytes{};
	std::size_t working_coefficient_payload_bytes{};
	std::size_t prepared_coefficient_peak_bytes{};
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
struct SupNormEnclosureCandidate {
	Real lower_bound;
	Real upper_bound;
	std::complex<Real> center;
	Real radius;
	SupNormRigor rigor;
	SupNormTermination termination;
	std::optional<SupNormAnalyticMethod> analytic_method;
	SupNormSupportEvidence<Real> support;
	SupNormTailEvidence<Real> tail;
	std::optional<SupNormWitness<Real>> witness;
	SupNormWork work;
	SupNormMemoryEvidence memory;
	std::optional<SupNormResourceEvidence> resource_evidence;
	std::optional<SupNormGapCertificate<Real>> gap_certificate;
	std::optional<adaptive::AdaptiveEvidenceCertificate> adaptive_certificate;
	std::optional<general_disc::GeneralEvidenceCertificate<Real>>
			general_certificate;
	std::optional<GeneralCandidateReplayMetadata<Real>> general_replay;
	SupNormConfig<Real> config;
};

enum class RadialDirection : std::uint8_t { Outward, Inward };

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto radial_boundary_point_enclosure(
		std::complex<Real> center,
		Real radius,
		RadialDirection direction,
		DiscNormWorkLedger* ledger = nullptr)
		-> std::expected<ComplexRectangle<Real>, SupNormFailure> {
	if (!std::isfinite(center.real()) || !std::isfinite(center.imag())) {
		return std::unexpected(SupNormFailure::NonFiniteCenter);
	}
	if (!std::isfinite(radius) || radius < Real{}) {
		return std::unexpected(SupNormFailure::InvalidRadius);
	}
	if (center == std::complex<Real>{}) {
		return std::unexpected(SupNormFailure::InvalidEnclosure);
	}
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(SupNormFailure::DirectedRoundingFailure);
	}
	using Interval = quest_qsvt::intervals::interval<Real>;
	auto const real = Interval::point(center.real());
	auto const imaginary = Interval::point(center.imag());
	auto const radial_sign =
			direction == RadialDirection::Outward ? Real{1} : Real{-1};
	auto const signed_radius = Interval::point(radial_sign * radius);
	auto result = [&]() -> ComplexRectangle<Real> {
		if (center.imag() == Real{}) {
			auto const unit = std::signbit(center.real()) ? Real{-1} : Real{1};
			return {real + (signed_radius * Interval::point(unit)), imaginary};
		}
		if (center.real() == Real{}) {
			auto const unit = std::signbit(center.imag()) ? Real{-1} : Real{1};
			return {real, imaginary + (signed_radius * Interval::point(unit))};
		}
		auto magnitude = finite_complex_magnitude_enclosure(center, ledger);
		if (!magnitude) {
			return {Interval::empty(), Interval::empty()};
		}
		auto const norm = *magnitude;
		auto const factor = signed_radius / norm;
		return {real + (real * factor), imaginary + (imaginary * factor)};
	}();
	auto const valid_component = [](auto const& value) {
		return !value.is_empty() && std::isfinite(value.lower_unchecked()) &&
		       std::isfinite(value.upper_unchecked());
	};
	if (!valid_component(result.real()) || !valid_component(result.imaginary())) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	auto charged = charge_interval_operations(
			ledger, center.real() == Real{} || center.imag() == Real{} ? 2 : 5);
	if (!charged) {
		return std::unexpected(charged.error());
	}
	return result;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto theta_zero_boundary_point_enclosure(
		std::complex<Real> center,
		Real radius,
		DiscNormWorkLedger* ledger = nullptr)
		-> std::expected<ComplexRectangle<Real>, SupNormFailure> {
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(SupNormFailure::DirectedRoundingFailure);
	}
	using Interval = quest_qsvt::intervals::interval<Real>;
	auto const real = Interval::point(center.real()) + Interval::point(radius);
	auto const imaginary = Interval::point(center.imag());
	if (real.is_empty() || !std::isfinite(real.lower_unchecked()) ||
	    !std::isfinite(real.upper_unchecked())) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	auto charged = charge_interval_operations(ledger);
	if (!charged) {
		return std::unexpected(charged.error());
	}
	return ComplexRectangle<Real>{real, imaginary};
}

namespace report_validation {
[[nodiscard]] constexpr auto valid_basis(Basis basis) -> bool {
	switch (basis) {
		case Basis::Monomial:
		case Basis::Chebyshev:
		case Basis::Hermite:
		case Basis::Laguerre:
		case Basis::Jacobi:
		case Basis::Laurent:
			return true;
	}
	return false;
}

[[nodiscard]] constexpr auto valid_rigor(SupNormRigor rigor) -> bool {
	switch (rigor) {
		case SupNormRigor::Exact:
		case SupNormRigor::OutwardRounded:
			return true;
	}
	return false;
}

[[nodiscard]] constexpr auto valid_termination(SupNormTermination termination)
		-> bool {
	switch (termination) {
		case SupNormTermination::LaurentPole:
		case SupNormTermination::AnalyticCompletion:
		case SupNormTermination::CertifiedTolerance:
		case SupNormTermination::PrecisionStall:
		case SupNormTermination::MemoryLimit:
		case SupNormTermination::GridLimit:
		case SupNormTermination::RefinementLimit:
		case SupNormTermination::WorkLimit:
			return true;
	}
	return false;
}

[[nodiscard]] constexpr auto valid_analytic_method(SupNormAnalyticMethod method)
		-> bool {
	switch (method) {
		case SupNormAnalyticMethod::Zero:
		case SupNormAnalyticMethod::Constant:
		case SupNormAnalyticMethod::PointDisc:
		case SupNormAnalyticMethod::SingleMonomial:
			return true;
	}
	return false;
}

[[nodiscard]] constexpr auto valid_policy(CoefficientTailPolicy policy)
		-> bool {
	switch (policy) {
		case CoefficientTailPolicy::ExactZero:
		case CoefficientTailPolicy::Threshold:
			return true;
	}
	return false;
}

template <typename OptionalRange>
[[nodiscard]] constexpr auto valid_range(OptionalRange const& range) -> bool {
	return !range || range->first_exponent() <= range->last_exponent();
}

[[nodiscard]] constexpr auto support_size(CoefficientSupport const& support)
		-> std::uint64_t {
	return static_cast<std::uint64_t>(
			static_cast<std::int64_t>(support.last_exponent()) -
			static_cast<std::int64_t>(support.first_exponent()) + 1);
}

[[nodiscard]] constexpr auto range_contains(ExponentRange const& outer,
                                            CoefficientSupport const& inner)
		-> bool {
	return outer.first_exponent() <= inner.first_exponent() &&
	       inner.last_exponent() <= outer.last_exponent();
}

[[nodiscard]] constexpr auto support_contains(CoefficientSupport const& outer,
                                              CoefficientSupport const& inner)
		-> bool {
	return outer.first_exponent() <= inner.first_exponent() &&
	       inner.last_exponent() <= outer.last_exponent() &&
	       inner.nonzero_count() <= outer.nonzero_count();
}

[[nodiscard]] constexpr auto same_support(CoefficientSupport const& left,
                                          CoefficientSupport const& right)
		-> bool {
	return left.first_exponent() == right.first_exponent() &&
	       left.last_exponent() == right.last_exponent() &&
	       left.nonzero_count() == right.nonzero_count();
}

[[nodiscard]] constexpr auto valid_support(CoefficientSupport const& support)
		-> bool {
	return support.first_exponent() <= support.last_exponent() &&
	       support.nonzero_count() > 0 &&
	       support.nonzero_count() <= support_size(support) &&
	       ((support.first_exponent() == support.last_exponent()) ==
	        (support.nonzero_count() == 1));
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto valid_parameters(Basis basis,
                                    BasisParams<Real> const& parameters)
		-> bool {
	switch (basis) {
		case Basis::Hermite:
			switch (parameters.hermite_convention()) {
				case HermiteConvention::Probabilists:
				case HermiteConvention::Physicists:
					return true;
			}
			return false;
		case Basis::Laguerre:
			return std::isfinite(parameters.laguerre_alpha()) &&
			       parameters.laguerre_alpha() > Real{-1};
		case Basis::Jacobi:
			return std::isfinite(parameters.jacobi_alpha()) &&
			       std::isfinite(parameters.jacobi_beta()) &&
			       parameters.jacobi_alpha() > Real{-1} &&
			       parameters.jacobi_beta() > Real{-1};
		default:
			return true;
	}
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto valid_support_evidence(
		SupNormSupportEvidence<Real> const& evidence,
		bool sealed_general_engine = false,
		bool rejected_general_preparation = false) -> bool {
	if (!valid_basis(evidence.source_basis()) ||
	    !valid_basis(evidence.working_basis()) ||
	    !valid_parameters(evidence.source_basis(),
	                      evidence.source_parameters()) ||
	    (evidence.source_basis() == Basis::Laurent
	         ? evidence.working_basis() != Basis::Laurent
	         : evidence.working_basis() != evidence.source_basis() &&
	               evidence.working_basis() != Basis::Monomial) ||
	    !valid_range(evidence.source_allocated_range())) {
		return false;
	}
	auto const& allocated = evidence.source_allocated_range();
	auto const& source = evidence.source_nonzero_support();
	auto const& converted = evidence.converted_nonzero_support();
	auto const& retained = evidence.retained_nonzero_support();
	auto const ordinary_source = evidence.source_basis() != Basis::Laurent;
	auto const ordinary_working = evidence.working_basis() != Basis::Laurent;
	if ((source && (!valid_support(*source) || !allocated ||
	                !range_contains(*allocated, *source))) ||
	    (converted && !valid_support(*converted)) ||
	    (retained && !valid_support(*retained)) || (!source && converted) ||
	    (!source && retained) ||
	    (evidence.working_basis() == evidence.source_basis() && converted &&
	     !sealed_general_engine) ||
	    (evidence.working_basis() != evidence.source_basis() && !converted &&
	     !rejected_general_preparation) ||
	    (ordinary_source && allocated && allocated->first_exponent() < 0) ||
	    (ordinary_source && source && source->first_exponent() < 0) ||
	    (ordinary_working && converted && converted->first_exponent() < 0) ||
	    (ordinary_working && retained && retained->first_exponent() < 0) ||
	    (converted && allocated && !range_contains(*allocated, *converted)) ||
	    (evidence.source_basis() != Basis::Monomial &&
	     evidence.source_basis() != Basis::Laurent && allocated &&
	     allocated->first_exponent() != 0) ||
	    (retained && !(converted ? support_contains(*converted, *retained)
	                             : support_contains(*source, *retained)))) {
		return false;
	}
	return true;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto valid_tail(SupNormTailEvidence<Real> const& tail,
                              SupNormSupportEvidence<Real> const& support,
                              SupNormConfig<Real> const& config,
                              bool pole,
                              bool rejected_general_preparation = false,
                              bool native_general_completion = false) -> bool {
	if (!valid_policy(tail.policy()) || tail.policy() != config.tail_policy() ||
	    tail.requested_threshold() != config.coefficient_threshold() ||
	    !std::isfinite(tail.requested_threshold()) ||
	    tail.requested_threshold() < Real{} ||
	    !std::isfinite(tail.discarded_l1_upper_bound()) ||
	    !std::isfinite(tail.disc_weighted_upper_bound()) ||
	    tail.discarded_l1_upper_bound() < Real{} ||
	    tail.disc_weighted_upper_bound() < Real{}) {
		return false;
	}
	if (!tail.applied()) {
		return (pole || rejected_general_preparation ||
		        native_general_completion) &&
		       tail.discarded_coefficient_count() == 0 &&
		       tail.discarded_l1_upper_bound() == Real{} &&
		       tail.disc_weighted_upper_bound() == Real{};
	}
	if (pole ||
	    (tail.discarded_coefficient_count() == 0 &&
	     (tail.discarded_l1_upper_bound() != Real{} ||
	      tail.disc_weighted_upper_bound() != Real{})) ||
	    (tail.policy() == CoefficientTailPolicy::ExactZero &&
	     (tail.requested_threshold() != Real{} ||
	      tail.discarded_l1_upper_bound() != Real{} ||
	      tail.disc_weighted_upper_bound() != Real{}))) {
		return false;
	}
	if (auto const& allocated = support.source_allocated_range(); allocated) {
		auto const allocated_size = static_cast<std::uint64_t>(
				static_cast<std::int64_t>(allocated->last_exponent()) -
				static_cast<std::int64_t>(allocated->first_exponent()) + 1);
		if (tail.discarded_coefficient_count() > allocated_size) {
			return false;
		}
		{
			auto const& working_support = support.converted_nonzero_support()
			                                  ? support.converted_nonzero_support()
			                                  : support.source_nonzero_support();
			auto const working_count =
					working_support ? working_support->nonzero_count() : std::size_t{};
			auto const retained_count =
					support.retained_nonzero_support()
							? support.retained_nonzero_support()->nonzero_count()
							: std::size_t{};
			if (retained_count > allocated_size ||
			    tail.discarded_coefficient_count() !=
			        allocated_size - retained_count) {
				return false;
			}
			if (tail.policy() == CoefficientTailPolicy::ExactZero) {
				if (static_cast<bool>(working_support) !=
				    static_cast<bool>(support.retained_nonzero_support())) {
					return false;
				}
				if (working_support &&
				    !same_support(*working_support,
				                  *support.retained_nonzero_support())) {
					return false;
				}
			} else if (retained_count < working_count &&
			           tail.discarded_l1_upper_bound() == Real{}) {
				return false;
			} else if (retained_count == working_count && working_support &&
			           !same_support(*working_support,
			                         *support.retained_nonzero_support())) {
				return false;
			}
		}
		return true;
	}
	return tail.discarded_coefficient_count() == 0;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto valid_witness(SupNormWitness<Real> const& witness,
                                 Real lower_bound,
                                 std::complex<Real> center,
                                 Real radius) -> bool {
	auto const& real = witness.point().real();
	auto const& imaginary = witness.point().imaginary();
	if (real.is_empty() || imaginary.is_empty() ||
	    !std::isfinite(real.lower_unchecked()) ||
	    !std::isfinite(real.upper_unchecked()) ||
	    !std::isfinite(imaginary.lower_unchecked()) ||
	    !std::isfinite(imaginary.upper_unchecked()) ||
	    !std::isfinite(witness.display_point().real()) ||
	    !std::isfinite(witness.display_point().imag()) ||
	    !real.contains(witness.display_point().real()) ||
	    !imaginary.contains(witness.display_point().imag()) ||
	    !std::isfinite(witness.magnitude_lower_bound()) ||
	    witness.magnitude_lower_bound() < Real{} ||
	    witness.magnitude_lower_bound() != lower_bound) {
		return false;
	}
	auto const angle = witness.angle();
	auto const rectangle_contains = [](ComplexRectangle<Real> const& outer,
	                                   ComplexRectangle<Real> const& inner) {
		return outer.real().lower_unchecked() <= inner.real().lower_unchecked() &&
		       inner.real().upper_unchecked() <= outer.real().upper_unchecked() &&
		       outer.imaginary().lower_unchecked() <=
		           inner.imaginary().lower_unchecked() &&
		       inner.imaginary().upper_unchecked() <=
		           outer.imaginary().upper_unchecked();
	};
	auto const display_in = [&](ComplexRectangle<Real> const& expected) {
		return expected.real().contains(witness.display_point().real()) &&
		       expected.imaginary().contains(witness.display_point().imag());
	};
	switch (witness.kind()) {
		case SupNormWitnessKind::CenterPoint:
			return !angle && real.contains(center.real()) &&
			       imaginary.contains(center.imag()) &&
			       witness.display_point() == center;
		case SupNormWitnessKind::AnalyticRadialOutward: {
			auto expected = radial_boundary_point_enclosure(center, radius,
			                                                RadialDirection::Outward);
			return !angle && expected &&
			       rectangle_contains(witness.point(), *expected) &&
			       display_in(*expected);
		}
		case SupNormWitnessKind::AnalyticRadialInward: {
			auto expected = radial_boundary_point_enclosure(center, radius,
			                                                RadialDirection::Inward);
			return !angle && expected &&
			       rectangle_contains(witness.point(), *expected) &&
			       display_in(*expected);
		}
		case SupNormWitnessKind::DyadicBoundaryPoint: {
			if (!angle) {
				return false;
			}
			auto root = spectral::dyadic_root_of_unity<Real>(
					angle->numerator(), angle->denominator_power());
			if (!root) {
				return false;
			}
			auto rounding = quest_qsvt::intervals::scoped_rounding::create();
			if (!rounding) {
				return false;
			}
			using Interval = quest_qsvt::intervals::interval<Real>;
			auto const radius_interval = Interval::point(radius);
			auto const expected = ComplexRectangle<Real>{
					Interval::point(center.real()) + (radius_interval * root->real()),
					Interval::point(center.imag()) +
							(radius_interval * root->imaginary())};
			return rectangle_contains(witness.point(), expected) &&
			       display_in(expected);
		}
	}
	return false;
}

[[nodiscard]] constexpr auto same_work(SupNormWork const& work,
                                       SupNormWorkCounters const& counters)
		-> bool {
	return work.total_work_units() == counters.total_work_units &&
	       work.adaptive_work_units() == counters.adaptive_work_units &&
	       work.coefficient_scans() == counters.coefficient_scans &&
	       work.adaptive_coefficient_scans() ==
	           counters.adaptive_coefficient_scans &&
	       work.native_recurrence_steps() == counters.native_recurrence_steps &&
	       work.adaptive_native_recurrence_steps() ==
	           counters.adaptive_native_recurrence_steps &&
	       work.point_evaluations() == counters.point_evaluations &&
	       work.adaptive_point_evaluations() ==
	           counters.adaptive_point_evaluations &&
	       work.interval_operations() == counters.interval_operations &&
	       work.adaptive_interval_operations() ==
	           counters.adaptive_interval_operations &&
	       work.exact_geometry_proofs() == counters.exact_geometry_proofs &&
	       work.fft_twiddles() == counters.fft_twiddles &&
	       work.fft_butterflies() == counters.fft_butterflies &&
	       work.arcs_constructed() == counters.arcs_constructed &&
	       work.arcs_evaluated() == counters.arcs_evaluated &&
	       work.arc_refinements() == counters.arc_refinements &&
	       work.uniform_rebuilds() == counters.uniform_rebuilds &&
	       work.initial_grid_size() == counters.initial_grid_size &&
	       work.final_grid_size() == counters.final_grid_size &&
	       work.largest_grid_size() == counters.largest_grid_size &&
	       work.current_live_arcs() == counters.current_live_arcs &&
	       work.peak_live_arcs() == counters.peak_live_arcs;
}

[[nodiscard]] constexpr auto same_memory(SupNormMemoryEvidence const& memory,
                                         SupNormMemoryCounters const& counters)
		-> bool {
	return memory.source_coefficient_payload_bytes() ==
	           counters.source_coefficient_payload_bytes &&
	       memory.logical_workspace_peak_bytes() ==
	           counters.logical_workspace_peak_bytes &&
	       memory.prepared_coefficient_bytes() ==
	           counters.prepared_coefficient_bytes &&
	       memory.fft_buffer_bytes() == counters.fft_buffer_bytes &&
	       memory.fft_scratch_bytes() == counters.fft_scratch_bytes &&
	       memory.twiddle_table_bytes() == counters.twiddle_table_bytes &&
	       memory.arc_pool_bytes() == counters.arc_pool_bytes &&
	       memory.heap_id_bytes() == counters.heap_id_bytes &&
	       memory.pending_child_bytes() == counters.pending_child_bytes &&
	       memory.transition_index_bytes() == counters.transition_index_bytes;
}

[[nodiscard]] inline auto initial_grid_requirement(
		std::optional<CoefficientSupport> const& retained_support,
		std::size_t minimum_grid_size)
		-> std::expected<std::size_t, SupNormFailure>;

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto valid_general_evidence(
		SupNormEnclosureCandidate<Real> const& candidate) -> bool {
	if (candidate.general_certificate.has_value() !=
	    candidate.general_replay.has_value()) {
		return false;
	}
	if (!candidate.general_certificate) {
		return true;
	}
	if (candidate.adaptive_certificate || !candidate.general_replay) {
		return false;
	}
	auto const& replay = *candidate.general_replay;
	auto const report = general_disc::GeneralReportView<Real>{
			.lower_bound = candidate.lower_bound,
			.upper_bound = candidate.upper_bound,
			.rigor = candidate.rigor,
			.termination = candidate.termination,
			.witness = candidate.witness ? &*candidate.witness : nullptr,
			.gap_certificate =
					candidate.gap_certificate ? &*candidate.gap_certificate : nullptr};
	return general_disc::valid_general_evidence(
			*candidate.general_certificate,
			general_disc::GeneralReplayView<Real>{
					.center = candidate.center,
					.radius = candidate.radius,
					.report = report,
					.analytic_method = candidate.analytic_method,
					.config = candidate.config,
					.support = candidate.support,
					.tail = candidate.tail,
					.work = candidate.work,
					.memory = candidate.memory,
					.source_coefficient_capacity = replay.source_coefficient_capacity,
					.working_coefficient_capacity = replay.working_coefficient_capacity,
					.working_active_span = replay.working_active_span,
					.preparation_scope = replay.preparation_scope,
					.source_coefficient_payload_bytes =
							replay.source_coefficient_payload_bytes,
					.working_coefficient_payload_bytes =
							replay.working_coefficient_payload_bytes,
					.prepared_coefficient_peak_bytes =
							replay.prepared_coefficient_peak_bytes,
					.resource_evidence = candidate.resource_evidence
	                                 ? &*candidate.resource_evidence
	                                 : nullptr});
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto valid_adaptive_evidence(
		SupNormEnclosureCandidate<Real> const& candidate) -> bool {
	if (candidate.general_certificate) {
		return !candidate.adaptive_certificate;
	}
	auto const adaptive_topology = candidate.work.adaptive_work_units() != 0 ||
	                               candidate.work.fft_twiddles() != 0 ||
	                               candidate.work.fft_butterflies() != 0 ||
	                               candidate.work.arcs_constructed() != 0 ||
	                               candidate.work.arcs_evaluated() != 0 ||
	                               candidate.work.initial_grid_size() != 0 ||
	                               candidate.work.final_grid_size() != 0 ||
	                               candidate.work.largest_grid_size() != 0 ||
	                               candidate.work.current_live_arcs() != 0 ||
	                               candidate.work.peak_live_arcs() != 0;
	if (adaptive_topology != candidate.adaptive_certificate.has_value()) {
		return false;
	}
	if (!candidate.adaptive_certificate) {
		return true;
	}
	if (candidate.center != std::complex<Real>{} || candidate.radius != Real{1} ||
	    candidate.support.source_basis() != candidate.support.working_basis() ||
	    (candidate.support.source_basis() != Basis::Monomial &&
	     candidate.support.source_basis() != Basis::Laurent)) {
		return false;
	}
	auto const& retained_support = candidate.support.retained_nonzero_support();
	if (!retained_support) {
		return false;
	}
	auto const retained_difference =
			static_cast<std::int64_t>(retained_support->last_exponent()) -
			static_cast<std::int64_t>(retained_support->first_exponent());
	if (retained_difference < 0 ||
	    static_cast<std::uint64_t>(retained_difference) >=
	        std::numeric_limits<std::size_t>::max()) {
		return false;
	}
	auto const retained = static_cast<std::size_t>(retained_difference) + 1;
	auto const& current_snapshot = candidate.adaptive_certificate->snapshot();
	if (current_snapshot.retained_coefficient_count != retained ||
	    current_snapshot.current_live_arcs !=
	        candidate.work.current_live_arcs() ||
	    current_snapshot.historical_peak_bytes !=
	        candidate.memory.logical_workspace_peak_bytes() ||
	    !same_work(candidate.work, current_snapshot.work) ||
	    !same_memory(candidate.memory, current_snapshot.memory)) {
		return false;
	}
	auto valid_snapshot_shape =
			[retained](adaptive::AdaptiveLedgerSnapshot const& snapshot) {
				if (snapshot.retained_coefficient_count != retained ||
		        snapshot.current_live_arcs != snapshot.work.current_live_arcs ||
		        snapshot.historical_peak_bytes !=
		            snapshot.memory.logical_workspace_peak_bytes ||
		        snapshot.arc_pool_capacity != snapshot.heap_capacity ||
		        snapshot.arc_pool_capacity < snapshot.current_live_arcs) {
					return false;
				}
				auto prepared = adaptive::implementation::checked_multiply(
						retained, sizeof(ComplexRectangle<Real>));
				auto pool = adaptive::implementation::checked_multiply(
						snapshot.arc_pool_capacity, sizeof(adaptive::Arc<Real>));
				auto heap = adaptive::implementation::checked_multiply(
						snapshot.heap_capacity, sizeof(std::size_t));
				return prepared && pool && heap &&
		           snapshot.memory.prepared_coefficient_bytes == *prepared &&
		           snapshot.memory.arc_pool_bytes >= *pool &&
		           snapshot.memory.heap_id_bytes >= *heap;
			};
	if (!valid_snapshot_shape(current_snapshot) ||
	    !valid_snapshot_shape(
					candidate.adaptive_certificate->report_base_snapshot()) ||
	    (candidate.adaptive_certificate->retained_snapshot() &&
	     !valid_snapshot_shape(
					 *candidate.adaptive_certificate->retained_snapshot())) ||
	    (candidate.adaptive_certificate->prospective_snapshot() &&
	     !valid_snapshot_shape(
					 *candidate.adaptive_certificate->prospective_snapshot())) ||
	    (candidate.adaptive_certificate->committed_snapshot() &&
	     !valid_snapshot_shape(
					 *candidate.adaptive_certificate->committed_snapshot()))) {
		return false;
	}
	auto required_initial_grid =
			initial_grid_requirement(candidate.support.retained_nonzero_support(),
	                             candidate.config.minimum_grid_size());
	if (!required_initial_grid ||
	    current_snapshot.work.initial_grid_size != *required_initial_grid) {
		return false;
	}
	auto const rejected =
			candidate.adaptive_certificate->prospective_snapshot().has_value();
	auto const committed =
			candidate.adaptive_certificate->committed_snapshot().has_value();
	auto const has_retained =
			candidate.adaptive_certificate->retained_snapshot().has_value();
	auto const transition_action = candidate.adaptive_certificate->action();
	if (transition_action == adaptive::AdaptiveTransitionAction::InitialBuild) {
		if (rejected || has_retained || !committed ||
		    current_snapshot.work.arc_refinements != 0 ||
		    current_snapshot.work.uniform_rebuilds != 0) {
			return false;
		}
	} else if (!has_retained || rejected == committed) {
		return false;
	}
	if (rejected != candidate.resource_evidence.has_value()) {
		return false;
	}
	if (rejected && !(current_snapshot ==
	                  *candidate.adaptive_certificate->retained_snapshot())) {
		return false;
	}
	if (transition_action == adaptive::AdaptiveTransitionAction::InitialBuild) {
		auto planned = adaptive::make_initial_evidence<Real>(
				retained, *required_initial_grid,
				current_snapshot.memory.source_coefficient_payload_bytes);
		if (!planned) {
			return false;
		}
		auto const& expected = planned->ledger_snapshot();
		auto const& initial = *candidate.adaptive_certificate->committed_snapshot();
		auto const& actual_work = initial.work;
		auto const& expected_work = expected.work;
		if (!same_memory(SupNormMemoryEvidence{initial.memory}, expected.memory) ||
		    initial.retained_coefficient_count !=
		        expected.retained_coefficient_count ||
		    initial.current_live_arcs != expected.current_live_arcs ||
		    initial.historical_peak_bytes != expected.historical_peak_bytes ||
		    initial.arc_pool_capacity != expected.arc_pool_capacity ||
		    initial.heap_capacity != expected.heap_capacity ||
		    actual_work.adaptive_work_units != expected_work.adaptive_work_units ||
		    actual_work.adaptive_coefficient_scans !=
		        expected_work.adaptive_coefficient_scans ||
		    actual_work.adaptive_native_recurrence_steps !=
		        expected_work.adaptive_native_recurrence_steps ||
		    actual_work.adaptive_point_evaluations !=
		        expected_work.adaptive_point_evaluations ||
		    actual_work.adaptive_interval_operations !=
		        expected_work.adaptive_interval_operations ||
		    actual_work.fft_twiddles != expected_work.fft_twiddles ||
		    actual_work.fft_butterflies != expected_work.fft_butterflies ||
		    actual_work.arcs_constructed != expected_work.arcs_constructed ||
		    actual_work.arcs_evaluated != expected_work.arcs_evaluated ||
		    actual_work.arc_refinements != expected_work.arc_refinements ||
		    actual_work.uniform_rebuilds != expected_work.uniform_rebuilds ||
		    actual_work.initial_grid_size != expected_work.initial_grid_size ||
		    actual_work.final_grid_size != expected_work.final_grid_size ||
		    actual_work.largest_grid_size != expected_work.largest_grid_size ||
		    actual_work.current_live_arcs != expected_work.current_live_arcs ||
		    actual_work.peak_live_arcs != expected_work.peak_live_arcs) {
			return false;
		}
	} else {
		auto const& retained_snapshot =
				*candidate.adaptive_certificate->retained_snapshot();
		auto const& prospective =
				rejected ? *candidate.adaptive_certificate->prospective_snapshot()
								 : *candidate.adaptive_certificate->committed_snapshot();
		if (prospective.retained_coefficient_count != retained ||
		    prospective.current_live_arcs != prospective.work.current_live_arcs ||
		    prospective.historical_peak_bytes !=
		        prospective.memory.logical_workspace_peak_bytes ||
		    prospective.historical_peak_bytes <
		        retained_snapshot.historical_peak_bytes) {
			return false;
		}

		auto exact_requirement =
				[](std::optional<SupNormResourceRequirement> const& requirement,
		       std::size_t expected) {
					return requirement && requirement->upper_bound() &&
			           requirement->lower_bound() == expected &&
			           *requirement->upper_bound() == expected;
				};
		auto const* resource = rejected ? &*candidate.resource_evidence : nullptr;
		if (rejected &&
		    (!exact_requirement(resource->workspace_peak_bytes_requirement(),
		                        prospective.historical_peak_bytes) ||
		     !exact_requirement(resource->adaptive_work_requirement(),
		                        prospective.work.adaptive_work_units))) {
			return false;
		}

		auto expected = retained_snapshot;
		auto add = [](std::size_t& value, std::size_t increment) {
			if (increment > std::numeric_limits<std::size_t>::max() - value) {
				return false;
			}
			value += increment;
			return true;
		};
		auto timeline = adaptive::MemoryTimeline<Real>{
				retained, retained_snapshot.current_live_arcs,
				retained_snapshot.historical_peak_bytes,
				retained_snapshot.arc_pool_capacity, retained_snapshot.heap_capacity};
		auto const direct = prospective.work.final_grid_size ==
		                        retained_snapshot.work.final_grid_size &&
		                    prospective.work.uniform_rebuilds ==
		                        retained_snapshot.work.uniform_rebuilds &&
		                    prospective.work.arc_refinements >
		                        retained_snapshot.work.arc_refinements;
		auto const rebuild = prospective.work.arc_refinements ==
		                         retained_snapshot.work.arc_refinements &&
		                     prospective.work.uniform_rebuilds ==
		                         retained_snapshot.work.uniform_rebuilds + 1;
		if (direct == rebuild) {
			return false;
		}
		if ((direct && transition_action !=
		                   adaptive::AdaptiveTransitionAction::DirectBatch) ||
		    (rebuild && transition_action !=
		                    adaptive::AdaptiveTransitionAction::UniformRebuild)) {
			return false;
		}

		if (direct) {
			auto const parent_count = prospective.work.arc_refinements -
			                          retained_snapshot.work.arc_refinements;
			auto projection = adaptive::project_direct_memory(timeline, parent_count);
			auto twice = adaptive::implementation::checked_multiply(parent_count,
			                                                        std::size_t{2});
			auto recurrence_per_parent = adaptive::implementation::checked_multiply(
					retained - 1, std::size_t{4});
			auto recurrence =
					recurrence_per_parent
							? adaptive::implementation::checked_multiply(
										parent_count, *recurrence_per_parent)
							: std::expected<std::size_t, adaptive::Failure>{
										std::unexpected(adaptive::Failure::ResourceOverflow)};
			auto action_per_parent =
					adaptive::implementation::checked_multiply(retained, std::size_t{4});
			if (action_per_parent) {
				action_per_parent = adaptive::implementation::checked_add(
						*action_per_parent, std::size_t{3});
			}
			auto action =
					action_per_parent
							? adaptive::implementation::checked_multiply(parent_count,
			                                                     *action_per_parent)
							: std::expected<std::size_t, adaptive::Failure>{
										std::unexpected(adaptive::Failure::ResourceOverflow)};
			auto const first_exponent =
					static_cast<std::int64_t>(retained_support->first_exponent());
			auto const exponent_magnitude =
					first_exponent >= 0
							? static_cast<std::uint64_t>(first_exponent)
							: static_cast<std::uint64_t>(-(first_exponent + 1)) +
										std::uint64_t{1};
			auto origin_work =
					twice
							? adaptive::implementation::checked_multiply(
										adaptive::implementation::binary_power_multiplication_work(
												exponent_magnitude),
										*twice)
							: std::expected<std::size_t, adaptive::Failure>{
										std::unexpected(adaptive::Failure::ResourceOverflow)};
			if (action && origin_work) {
				action = adaptive::implementation::checked_add(*action, *origin_work);
			}
			if (!projection || !twice || !recurrence || !action || !origin_work ||
			    (rejected &&
			     (!exact_requirement(resource->live_arcs_requirement(),
			                         projection->staged_live_arcs()) ||
			      resource->grid_size_requirement() ||
			      !exact_requirement(resource->refinement_count_requirement(),
			                         prospective.work.arc_refinements)))) {
				return false;
			}
			for (auto [field, increment] :
			     std::array<std::pair<std::size_t*, std::size_t>, 11>{
							 {{&expected.work.total_work_units, *action},
			          {&expected.work.adaptive_work_units, *action},
			          {&expected.work.native_recurrence_steps, *recurrence},
			          {&expected.work.adaptive_native_recurrence_steps, *recurrence},
			          {&expected.work.point_evaluations, *twice},
			          {&expected.work.adaptive_point_evaluations, *twice},
			          {&expected.work.interval_operations, *origin_work},
			          {&expected.work.adaptive_interval_operations, *origin_work},
			          {&expected.work.arcs_constructed, *twice},
			          {&expected.work.arcs_evaluated, *twice},
			          {&expected.work.arc_refinements, parent_count}}}) {
				if (!add(*field, increment)) {
					return false;
				}
			}
			expected.work.current_live_arcs = projection->committed_live_arcs();
			expected.work.peak_live_arcs = std::max(expected.work.peak_live_arcs,
			                                        projection->staged_live_arcs());
			expected.current_live_arcs = projection->committed_live_arcs();
			expected.historical_peak_bytes = projection->required_peak_bytes();
			expected.arc_pool_capacity = projection->pool_capacity();
			expected.heap_capacity = projection->heap_capacity();
			expected.memory.logical_workspace_peak_bytes =
					projection->required_peak_bytes();
			expected.memory.arc_pool_bytes =
					std::max(expected.memory.arc_pool_bytes, projection->pool_bytes());
			expected.memory.heap_id_bytes =
					std::max(expected.memory.heap_id_bytes, projection->heap_bytes());
			expected.memory.pending_child_bytes =
					std::max(expected.memory.pending_child_bytes,
			             projection->pending_child_bytes());
			expected.memory.transition_index_bytes =
					std::max(expected.memory.transition_index_bytes,
			             projection->transition_index_bytes());
		} else {
			if (retained_snapshot.work.final_grid_size == 0 ||
			    retained_snapshot.work.final_grid_size >
			        std::numeric_limits<std::size_t>::max() / 2) {
				return false;
			}
			auto const next_grid = retained_snapshot.work.final_grid_size * 2;
			if (prospective.work.final_grid_size != next_grid) {
				return false;
			}
			auto projection =
					adaptive::project_uniform_rebuild_memory(timeline, next_grid);
			auto const levels =
					static_cast<std::size_t>(std::bit_width(next_grid)) - 1;
			auto butterflies =
					adaptive::implementation::checked_multiply(next_grid, levels);
			auto three_grids =
					adaptive::implementation::checked_multiply(next_grid, std::size_t{3});
			auto action =
					butterflies
							? adaptive::implementation::checked_add(retained, *butterflies)
							: std::expected<std::size_t, adaptive::Failure>{
										std::unexpected(adaptive::Failure::ResourceOverflow)};
			if (action) {
				action = adaptive::implementation::checked_add(*action, next_grid / 2);
			}
			if (action && three_grids) {
				action = adaptive::implementation::checked_add(*action, *three_grids);
			}
			if (action) {
				action = adaptive::implementation::checked_add(*action, std::size_t{1});
			}
			if (!projection || !butterflies || !three_grids || !action ||
			    (rejected &&
			     (!exact_requirement(resource->live_arcs_requirement(),
			                         projection->staged_live_arcs()) ||
			      !exact_requirement(resource->grid_size_requirement(), next_grid) ||
			      resource->refinement_count_requirement()))) {
				return false;
			}
			for (auto [field, increment] :
			     std::array<std::pair<std::size_t*, std::size_t>, 11>{
							 {{&expected.work.total_work_units, *action},
			          {&expected.work.adaptive_work_units, *action},
			          {&expected.work.coefficient_scans, retained},
			          {&expected.work.adaptive_coefficient_scans, retained},
			          {&expected.work.point_evaluations, next_grid},
			          {&expected.work.adaptive_point_evaluations, next_grid},
			          {&expected.work.fft_twiddles, next_grid / 2},
			          {&expected.work.fft_butterflies, *butterflies},
			          {&expected.work.arcs_constructed, next_grid},
			          {&expected.work.arcs_evaluated, next_grid},
			          {&expected.work.uniform_rebuilds, 1}}}) {
				if (!add(*field, increment)) {
					return false;
				}
			}
			expected.work.final_grid_size = next_grid;
			expected.work.largest_grid_size =
					std::max(expected.work.largest_grid_size, next_grid);
			expected.work.current_live_arcs = next_grid;
			expected.work.peak_live_arcs = std::max(expected.work.peak_live_arcs,
			                                        projection->staged_live_arcs());
			expected.current_live_arcs = next_grid;
			expected.historical_peak_bytes = projection->required_peak_bytes();
			expected.arc_pool_capacity = projection->pool_capacity();
			expected.heap_capacity = projection->heap_capacity();
			expected.memory.logical_workspace_peak_bytes =
					projection->required_peak_bytes();
			auto fft = adaptive::implementation::checked_multiply(
					next_grid, 2 * sizeof(ComplexRectangle<Real>));
			auto twiddles = adaptive::implementation::checked_multiply(
					next_grid / 2, sizeof(ComplexRectangle<Real>));
			auto pool = adaptive::implementation::checked_multiply(
					next_grid, sizeof(adaptive::Arc<Real>));
			auto heap = adaptive::implementation::checked_multiply(
					next_grid, sizeof(std::size_t));
			if (!fft || !twiddles || !pool || !heap) {
				return false;
			}
			expected.memory.fft_buffer_bytes =
					std::max(expected.memory.fft_buffer_bytes, *fft);
			expected.memory.twiddle_table_bytes =
					std::max(expected.memory.twiddle_table_bytes, *twiddles);
			expected.memory.arc_pool_bytes =
					std::max(expected.memory.arc_pool_bytes, *pool);
			expected.memory.heap_id_bytes =
					std::max(expected.memory.heap_id_bytes, *heap);
		}
		if (!(expected == prospective)) {
			return false;
		}
	}
	auto expected_report = candidate.adaptive_certificate->report_base_snapshot();
	if (expected_report.work.total_work_units >
	        std::numeric_limits<std::size_t>::max() - 3 ||
	    expected_report.work.interval_operations >
	        std::numeric_limits<std::size_t>::max() - 3) {
		return false;
	}
	expected_report.work.total_work_units += 3;
	expected_report.work.interval_operations += 3;
	if (!(expected_report == current_snapshot)) {
		return false;
	}
	if (candidate.witness && candidate.witness->angle() &&
	    candidate.witness->angle()->lineage() >=
	        candidate.work.arcs_constructed()) {
		return false;
	}
	return true;
}

[[nodiscard]] inline auto checked_sum(std::span<std::size_t const> values)
		-> std::expected<std::size_t, SupNormFailure> {
	auto total = std::size_t{};
	for (auto value : values) {
		if (value > std::numeric_limits<std::size_t>::max() - total) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		total += value;
	}
	return total;
}

[[nodiscard]] inline auto retained_coefficient_count(
		std::optional<CoefficientSupport> const& support)
		-> std::expected<std::size_t, SupNormFailure> {
	if (!support) {
		return std::size_t{};
	}
	auto const difference = static_cast<std::int64_t>(support->last_exponent()) -
	                        static_cast<std::int64_t>(support->first_exponent());
	if (difference < 0 || static_cast<std::uint64_t>(difference) >=
	                          std::numeric_limits<std::size_t>::max()) {
		return std::unexpected(SupNormFailure::InvalidSupport);
	}
	return static_cast<std::size_t>(difference) + 1;
}

[[nodiscard]] inline auto initial_grid_requirement(
		std::optional<CoefficientSupport> const& retained_support,
		std::size_t minimum_grid_size)
		-> std::expected<std::size_t, SupNormFailure> {
	auto retained_count = retained_coefficient_count(retained_support);
	if (!retained_count) {
		return std::unexpected(retained_count.error());
	}
	if (*retained_count > std::numeric_limits<std::size_t>::max() / 4) {
		return std::unexpected(SupNormFailure::ResourceOverflow);
	}
	auto const requested = std::max(minimum_grid_size, *retained_count * 4);
	auto const largest_power_of_two =
			std::bit_floor(std::numeric_limits<std::size_t>::max());
	if (requested == 0 || requested > largest_power_of_two) {
		return std::unexpected(SupNormFailure::ResourceOverflow);
	}
	return std::bit_ceil(requested);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] inline auto valid_work(
		SupNormWork const& work,
		SupNormConfig<Real> const& config,
		SupNormSupportEvidence<Real> const& support)
		-> std::expected<bool, SupNormFailure> {
	auto const categories =
			std::array{work.coefficient_scans(),     work.native_recurrence_steps(),
	               work.point_evaluations(),     work.interval_operations(),
	               work.exact_geometry_proofs(), work.fft_twiddles(),
	               work.fft_butterflies(),       work.arcs_constructed(),
	               work.arcs_evaluated(),        work.arc_refinements(),
	               work.uniform_rebuilds()};
	auto total = checked_sum(categories);
	if (!total) {
		return std::unexpected(total.error());
	}
	auto const adaptive_categories =
			std::array{work.adaptive_coefficient_scans(),
	               work.adaptive_native_recurrence_steps(),
	               work.adaptive_point_evaluations(),
	               work.adaptive_interval_operations(),
	               work.fft_twiddles(),
	               work.fft_butterflies(),
	               work.arcs_constructed(),
	               work.arcs_evaluated(),
	               work.arc_refinements(),
	               work.uniform_rebuilds()};
	auto adaptive = checked_sum(adaptive_categories);
	if (!adaptive) {
		return std::unexpected(adaptive.error());
	}
	auto required_initial_grid = initial_grid_requirement(
			support.retained_nonzero_support(), config.minimum_grid_size());
	if (!required_initial_grid) {
		return std::unexpected(required_initial_grid.error());
	}
	return [&] {
		auto const valid_grid = [](std::size_t size) {
			return size == 0 || std::has_single_bit(size);
		};
		auto const grids_all_zero = work.initial_grid_size() == 0 &&
		                            work.final_grid_size() == 0 &&
		                            work.largest_grid_size() == 0;
		auto const grids_all_nonzero = work.initial_grid_size() != 0 &&
		                               work.final_grid_size() != 0 &&
		                               work.largest_grid_size() != 0;
		return *total == work.total_work_units() &&
		       *adaptive == work.adaptive_work_units() &&
		       work.adaptive_coefficient_scans() <= work.coefficient_scans() &&
		       work.adaptive_native_recurrence_steps() <=
		           work.native_recurrence_steps() &&
		       work.adaptive_point_evaluations() <= work.point_evaluations() &&
		       work.adaptive_interval_operations() <= work.interval_operations() &&
		       work.adaptive_work_units() <= *total &&
		       work.adaptive_work_units() <= config.maximum_adaptive_work() &&
		       work.initial_grid_size() <= work.final_grid_size() &&
		       work.final_grid_size() <= work.largest_grid_size() &&
		       (grids_all_zero || grids_all_nonzero) &&
		       (grids_all_zero ||
		        work.initial_grid_size() >= *required_initial_grid) &&
		       valid_grid(work.initial_grid_size()) &&
		       valid_grid(work.final_grid_size()) &&
		       valid_grid(work.largest_grid_size()) &&
		       work.largest_grid_size() <= config.maximum_grid_size() &&
		       work.arc_refinements() <= config.maximum_refinements() &&
		       work.current_live_arcs() <= work.peak_live_arcs() &&
		       work.peak_live_arcs() <= config.maximum_arc_count();
	}();
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] inline auto valid_memory(
		SupNormMemoryEvidence const& memory,
		SupNormSupportEvidence<Real> const& support,
		bool sealed_adaptive_lifetime) -> std::expected<bool, SupNormFailure> {
	auto expected_payload_bytes = std::size_t{};
	if (auto const& allocated = support.source_allocated_range(); allocated) {
		auto const count = static_cast<std::uint64_t>(
				static_cast<std::int64_t>(allocated->last_exponent()) -
				static_cast<std::int64_t>(allocated->first_exponent()) + 1);
		if (count >
		    std::numeric_limits<std::size_t>::max() / sizeof(std::complex<Real>)) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		expected_payload_bytes =
				static_cast<std::size_t>(count) * sizeof(std::complex<Real>);
	}
	auto const components = std::array{memory.prepared_coefficient_bytes(),
	                                   memory.fft_buffer_bytes(),
	                                   memory.fft_scratch_bytes(),
	                                   memory.twiddle_table_bytes(),
	                                   memory.arc_pool_bytes(),
	                                   memory.heap_id_bytes(),
	                                   memory.pending_child_bytes(),
	                                   memory.transition_index_bytes()};
	auto const largest_component = *std::ranges::max_element(components);
	auto const peak = memory.logical_workspace_peak_bytes();
	if (sealed_adaptive_lifetime) {
		return memory.source_coefficient_payload_bytes() ==
		           expected_payload_bytes &&
		       largest_component <= peak;
	}
	return checked_sum(components).transform([&](auto total) {
		return memory.source_coefficient_payload_bytes() ==
		           expected_payload_bytes &&
		       (total == 0 ? peak == 0
		                   : largest_component <= peak && peak <= total);
	});
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto valid_resource_evidence(
		SupNormEnclosureCandidate<Real> const& candidate) -> bool {
	auto const resource_termination = [&] {
		switch (candidate.termination) {
			case SupNormTermination::MemoryLimit:
			case SupNormTermination::GridLimit:
			case SupNormTermination::RefinementLimit:
			case SupNormTermination::WorkLimit:
				return true;
			case SupNormTermination::LaurentPole:
			case SupNormTermination::AnalyticCompletion:
			case SupNormTermination::CertifiedTolerance:
			case SupNormTermination::PrecisionStall:
				return false;
		}
		return false;
	}();
	if (resource_termination != candidate.resource_evidence.has_value()) {
		return false;
	}
	if (candidate.general_certificate &&
	    candidate.general_certificate->prospective_snapshot()) {
		return candidate.resource_evidence &&
		       candidate.termination == general_disc::general_resource_termination(
																				candidate.resource_evidence->kind());
	}
	if (!candidate.resource_evidence) {
		return true;
	}
	auto const& evidence = *candidate.resource_evidence;
	auto const requirements = DiscNormResourceSelector::Requirements{
			.workspace_peak_bytes = evidence.workspace_peak_bytes_requirement(),
			.live_arcs = evidence.live_arcs_requirement(),
			.grid_size = evidence.grid_size_requirement(),
			.refinement_count = evidence.refinement_count_requirement(),
			.adaptive_work = evidence.adaptive_work_requirement()};
	auto const current = DiscNormResourceSelector::Current{
			.workspace_peak_bytes = candidate.memory.logical_workspace_peak_bytes(),
			.live_arcs = candidate.work.current_live_arcs(),
			.grid_size = candidate.work.final_grid_size(),
			.refinement_count = candidate.work.arc_refinements(),
			.adaptive_work_units = candidate.work.adaptive_work_units()};
	if (!requirements.workspace_peak_bytes ||
	    (requirements.grid_size && requirements.refinement_count)) {
		return false;
	}
	if (requirements.grid_size) {
		auto const required_grid = *requirements.grid_size;
		if (!required_grid.upper_bound() ||
		    required_grid.lower_bound() != *required_grid.upper_bound() ||
		    !std::has_single_bit(required_grid.lower_bound())) {
			return false;
		}
		if (current.grid_size == 0) {
			auto initial_grid =
					initial_grid_requirement(candidate.support.retained_nonzero_support(),
			                             candidate.config.minimum_grid_size());
			auto retained_count = retained_coefficient_count(
					candidate.support.retained_nonzero_support());
			auto const exact_adaptive_required =
					candidate.center == std::complex<Real>{} &&
					candidate.radius == Real{1} &&
					candidate.support.source_basis() ==
							candidate.support.working_basis() &&
					(candidate.support.source_basis() == Basis::Monomial ||
			     candidate.support.source_basis() == Basis::Laurent) &&
					candidate.support.retained_nonzero_support() &&
					candidate.support.retained_nonzero_support()->first_exponent() >= 0;
			if (!initial_grid || !retained_count ||
			    *retained_count > std::numeric_limits<std::size_t>::max() /
			                          sizeof(ComplexRectangle<Real>)) {
				return false;
			}
			auto const required_workspace =
					*retained_count * sizeof(ComplexRectangle<Real>);
			auto exact = [](SupNormResourceRequirement const& requirement,
			                std::size_t expected) {
				return requirement.upper_bound() &&
				       requirement.lower_bound() == expected &&
				       *requirement.upper_bound() == expected;
			};
			auto const common_initial =
					required_grid.lower_bound() == *initial_grid &&
					requirements.live_arcs &&
					exact(*requirements.live_arcs, *initial_grid) &&
					requirements.adaptive_work;
			auto exact_adaptive_plan = false;
			if (exact_adaptive_required) {
				auto planned = adaptive::make_initial_evidence<Real>(
						*retained_count, *initial_grid,
						candidate.memory.source_coefficient_payload_bytes());
				if (!planned) {
					return false;
				}
				exact_adaptive_plan =
						common_initial &&
						exact(*requirements.workspace_peak_bytes,
				          planned->memory().logical_workspace_peak_bytes()) &&
						exact(*requirements.adaptive_work,
				          planned->work().adaptive_work_units());
			}
			auto const baseline_lower_plan =
					common_initial &&
					requirements.workspace_peak_bytes->lower_bound() ==
							required_workspace &&
					!requirements.workspace_peak_bytes->upper_bound() &&
					requirements.adaptive_work->lower_bound() == *initial_grid &&
					!requirements.adaptive_work->upper_bound();
			if (exact_adaptive_required ? !exact_adaptive_plan
			                            : !baseline_lower_plan) {
				return false;
			}
		} else if (current.grid_size >
		               std::numeric_limits<std::size_t>::max() / 2 ||
		           required_grid.lower_bound() != current.grid_size * 2) {
			return false;
		}
	}
	if (requirements.refinement_count) {
		auto const required_refinement =
				requirements.refinement_count->lower_bound();
		auto const valid_step =
				candidate.adaptive_certificate
						? required_refinement > current.refinement_count
						: current.refinement_count !=
											std::numeric_limits<std::size_t>::max() &&
									required_refinement == current.refinement_count + 1;
		if (current.grid_size == 0 || !valid_step ||
		    !requirements.refinement_count->upper_bound() ||
		    *requirements.refinement_count->upper_bound() != required_refinement) {
			return false;
		}
	}
	auto selected =
			DiscNormResourceSelector::select(requirements, current, candidate.config);
	if (!selected ||
	    !std::holds_alternative<SupNormResourceEvidence>(*selected)) {
		return false;
	}
	auto const& selected_evidence = std::get<SupNormResourceEvidence>(*selected);
	auto const expected_termination = [&] {
		switch (selected_evidence.kind()) {
			case SupNormResourceKind::WorkspacePeakBytes:
			case SupNormResourceKind::LiveArcs:
				return SupNormTermination::MemoryLimit;
			case SupNormResourceKind::GridSize:
				return SupNormTermination::GridLimit;
			case SupNormResourceKind::RefinementCount:
				return SupNormTermination::RefinementLimit;
			case SupNormResourceKind::AdaptiveWork:
				return SupNormTermination::WorkLimit;
		}
		return SupNormTermination::PrecisionStall;
	}();
	return candidate.termination == expected_termination &&
	       evidence.kind() == selected_evidence.kind() &&
	       evidence.current() == selected_evidence.current() &&
	       evidence.required_next_lower_bound() ==
	           selected_evidence.required_next_lower_bound() &&
	       evidence.required_next_upper_bound() ==
	           selected_evidence.required_next_upper_bound();
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto valid_analytic_evidence(
		SupNormEnclosureCandidate<Real> const& candidate) -> bool {
	auto const analytic = candidate.analytic_method;
	auto const& source = candidate.support.source_nonzero_support();
	auto const applicable = [&]() -> std::optional<SupNormAnalyticMethod> {
		if (!source) {
			return SupNormAnalyticMethod::Zero;
		}
		if (source->nonzero_count() == 1 && source->first_exponent() == 0 &&
		    source->last_exponent() == 0) {
			return SupNormAnalyticMethod::Constant;
		}
		if (candidate.radius == Real{}) {
			return SupNormAnalyticMethod::PointDisc;
		}
		if (source->nonzero_count() == 1 &&
		    source->first_exponent() == source->last_exponent() &&
		    source->first_exponent() != 0 &&
		    (candidate.support.source_basis() == Basis::Monomial ||
		     candidate.support.source_basis() == Basis::Laurent)) {
			return SupNormAnalyticMethod::SingleMonomial;
		}
		return std::nullopt;
	}();
	if (candidate.termination == SupNormTermination::LaurentPole) {
		return !analytic;
	}
	if (candidate.termination == SupNormTermination::AnalyticCompletion) {
		if (!analytic || !applicable || *analytic != *applicable ||
		    !valid_analytic_method(*analytic)) {
			return false;
		}
	} else {
		return !analytic && !applicable;
	}
	auto const witness_kind = candidate.witness
	                              ? std::optional{candidate.witness->kind()}
	                              : std::nullopt;
	switch (*analytic) {
		case SupNormAnalyticMethod::Zero:
			return !source && candidate.lower_bound == Real{} &&
			       candidate.upper_bound == Real{} &&
			       candidate.rigor == SupNormRigor::Exact &&
			       witness_kind == SupNormWitnessKind::CenterPoint;
		case SupNormAnalyticMethod::Constant:
			return source && source->nonzero_count() == 1 &&
			       source->first_exponent() == 0 && source->last_exponent() == 0 &&
			       witness_kind == SupNormWitnessKind::CenterPoint;
		case SupNormAnalyticMethod::PointDisc:
			return source &&
			       !(source->nonzero_count() == 1 && source->first_exponent() == 0 &&
			         source->last_exponent() == 0) &&
			       candidate.radius == Real{} &&
			       witness_kind == SupNormWitnessKind::CenterPoint;
		case SupNormAnalyticMethod::SingleMonomial: {
			if (candidate.radius == Real{} || !source ||
			    source->nonzero_count() != 1 ||
			    source->first_exponent() != source->last_exponent() ||
			    (candidate.support.source_basis() != Basis::Monomial &&
			     candidate.support.source_basis() != Basis::Laurent)) {
				return false;
			}
			auto const exponent = source->first_exponent();
			if (exponent > 0) {
				return candidate.center == std::complex<Real>{}
				           ? witness_kind == SupNormWitnessKind::DyadicBoundaryPoint
				           : witness_kind == SupNormWitnessKind::AnalyticRadialOutward;
			}
			return exponent < 0 &&
			       witness_kind == SupNormWitnessKind::AnalyticRadialInward;
		}
	}
	return false;
}
}  // namespace report_validation

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto make_validated_enclosure_state(
		SupNormEnclosureCandidate<Real> candidate)
		-> std::expected<std::shared_ptr<SupNormEnclosureState<Real> const>,
                     SupNormFailure> {
	auto const pole = candidate.termination == SupNormTermination::LaurentPole;
	auto const positive_infinity = [](Real value) {
		return std::isinf(value) && value > Real{};
	};
	auto const sealed_general_engine = candidate.general_certificate.has_value();
	auto const rejected_general_preparation =
			sealed_general_engine &&
			candidate.general_certificate->action() ==
					general_disc::GeneralAction::PrepareWorking &&
			candidate.general_certificate->prospective_snapshot().has_value();
	auto const native_general_completion =
			sealed_general_engine &&
			candidate.general_certificate->action() ==
					general_disc::GeneralAction::NativeCompletion;
	if (!std::isfinite(candidate.center.real()) ||
	    !std::isfinite(candidate.center.imag()) ||
	    !std::isfinite(candidate.radius) || candidate.radius < Real{} ||
	    !report_validation::valid_rigor(candidate.rigor) ||
	    !report_validation::valid_termination(candidate.termination) ||
	    !report_validation::valid_support_evidence(
					candidate.support, sealed_general_engine,
					rejected_general_preparation) ||
	    !report_validation::valid_tail(
					candidate.tail, candidate.support, candidate.config, pole,
					rejected_general_preparation, native_general_completion) ||
	    !report_validation::valid_resource_evidence(candidate) ||
	    !report_validation::valid_general_evidence(candidate) ||
	    !report_validation::valid_adaptive_evidence(candidate) ||
	    !report_validation::valid_analytic_evidence(candidate) ||
	    (pole
	         ? (!positive_infinity(candidate.lower_bound) ||
	            !positive_infinity(candidate.upper_bound) ||
	            candidate.rigor != SupNormRigor::Exact || candidate.witness ||
	            candidate.gap_certificate ||
	            candidate.support.source_basis() != Basis::Laurent ||
	            !candidate.support.source_nonzero_support() ||
	            candidate.support.source_nonzero_support()->first_exponent() >= 0)
	         : (!std::isfinite(candidate.lower_bound) ||
	            !std::isfinite(candidate.upper_bound) ||
	            candidate.lower_bound < Real{} ||
	            candidate.lower_bound > candidate.upper_bound ||
	            (candidate.rigor == SupNormRigor::Exact &&
	             candidate.lower_bound != candidate.upper_bound) ||
	            !candidate.witness || !candidate.gap_certificate ||
	            !report_validation::valid_witness(
									*candidate.witness, candidate.lower_bound, candidate.center,
									candidate.radius)))) {
		return std::unexpected(SupNormFailure::InvalidEnclosure);
	}
	auto const negative_laurent_support =
			candidate.support.source_basis() == Basis::Laurent &&
			candidate.support.source_nonzero_support() &&
			candidate.support.source_nonzero_support()->first_exponent() < 0;
	if (negative_laurent_support) {
		auto contains_zero =
				closed_disc_contains_zero_exact(candidate.center, candidate.radius);
		if (!contains_zero) {
			return std::unexpected(contains_zero.error());
		}
		if (*contains_zero != pole) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
	} else if (pole) {
		return std::unexpected(SupNormFailure::InvalidEnclosure);
	}
	if (!pole) {
		auto expected_gap = SupNormGapCertificate<Real>::create(
				candidate.lower_bound, candidate.upper_bound, candidate.config);
		if (!expected_gap) {
			return std::unexpected(expected_gap.error());
		}
		if (candidate.gap_certificate->gap_upper_bound() !=
		        expected_gap->gap_upper_bound() ||
		    candidate.gap_certificate->tolerance_lower_bound() !=
		        expected_gap->tolerance_lower_bound() ||
		    (candidate.termination == SupNormTermination::CertifiedTolerance &&
		     !candidate.gap_certificate->certified()) ||
		    (candidate.termination != SupNormTermination::CertifiedTolerance &&
		     candidate.termination != SupNormTermination::AnalyticCompletion &&
		     candidate.gap_certificate->certified()) ||
		    (candidate.rigor == SupNormRigor::Exact &&
		     candidate.gap_certificate->certified() &&
		     candidate.termination != SupNormTermination::AnalyticCompletion)) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
	}
	auto work_valid = report_validation::valid_work(
			candidate.work, candidate.config, candidate.support);
	if (!work_valid) {
		return std::unexpected(work_valid.error());
	}
	auto memory_valid = report_validation::valid_memory(
			candidate.memory, candidate.support,
			candidate.adaptive_certificate.has_value() || sealed_general_engine);
	if (!memory_valid) {
		return std::unexpected(memory_valid.error());
	}
	if (!*work_valid || !*memory_valid ||
	    candidate.memory.logical_workspace_peak_bytes() >
	        candidate.config.maximum_workspace_bytes()) {
		return std::unexpected(SupNormFailure::InvalidEnclosure);
	}
	try {
		auto state = std::make_shared<SupNormEnclosureState<Real> const>(
				SupNormEnclosureState<Real>{
						.lower_bound = candidate.lower_bound,
						.upper_bound = candidate.upper_bound,
						.center = candidate.center,
						.radius = candidate.radius,
						.rigor = candidate.rigor,
						.termination = candidate.termination,
						.analytic_method = candidate.analytic_method,
						.support = std::move(candidate.support),
						.tail = std::move(candidate.tail),
						.witness = std::move(candidate.witness),
						.work = std::move(candidate.work),
						.memory = std::move(candidate.memory),
						.resource_evidence = std::move(candidate.resource_evidence),
						.gap_certificate = std::move(candidate.gap_certificate),
						.config = std::move(candidate.config)});
		return state;
	} catch (std::bad_alloc const&) {
		return std::unexpected(SupNormFailure::AllocationFailure);
	}
}

namespace exact_geometry {
using boost::multiprecision::cpp_int;

struct BinaryRational {
	cpp_int significand{};
	int exponent{};
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
consteval void verify_binary_endpoint_bounds() {
	static_assert(std::numeric_limits<Real>::radix == 2,
	              "Exact disc geometry requires a binary endpoint");
	static_assert(std::numeric_limits<Real>::digits > 0);
	constexpr auto digits =
			static_cast<std::int64_t>(std::numeric_limits<Real>::digits);
	constexpr auto conservative_minimum =
			static_cast<std::int64_t>(std::numeric_limits<Real>::min_exponent) -
			(2 * digits);
	constexpr auto conservative_maximum =
			static_cast<std::int64_t>(std::numeric_limits<Real>::max_exponent);
	static_assert(conservative_minimum >=
	              static_cast<std::int64_t>(std::numeric_limits<int>::min()) / 2);
	static_assert(conservative_maximum <=
	              static_cast<std::int64_t>(std::numeric_limits<int>::max()) / 2);
	constexpr auto squared_span =
			2 * (conservative_maximum - conservative_minimum);
	static_assert(squared_span <= static_cast<std::int64_t>(
																		std::numeric_limits<unsigned>::max()));
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto decompose(Real value)
		-> std::expected<BinaryRational, SupNormFailure> {
	verify_binary_endpoint_bounds<Real>();
	if (value == Real{}) {
		return BinaryRational{};
	}
	auto exponent = 0;
	auto fraction = std::frexp(std::fabs(value), &exponent);
	auto significand = cpp_int{};
	// A finite binary Real is a dyadic. Scaling by two and subtracting one are
	// exact for this normalized fraction, including when intermediates use
	// excess binary precision; assignment never depends on object layout.
	for (auto bit = 0; bit < std::numeric_limits<Real>::digits; ++bit) {
		fraction = std::ldexp(fraction, 1);
		significand <<= 1U;
		if (fraction >= Real{1}) {
			++significand;
			fraction -= Real{1};
		}
	}
	exponent -= std::numeric_limits<Real>::digits;
	if (fraction != Real{} || significand == 0) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	while ((significand & 1) == 0) {
		significand >>= 1U;
		++exponent;
	}
	return BinaryRational{std::move(significand), exponent};
}

[[nodiscard]] inline auto square(BinaryRational const& value)
		-> std::expected<BinaryRational, SupNormFailure> {
	if (value.significand == 0) {
		return BinaryRational{};
	}
	if (value.exponent < std::numeric_limits<int>::min() / 2 ||
	    value.exponent > std::numeric_limits<int>::max() / 2) {
		return std::unexpected(SupNormFailure::ResourceOverflow);
	}
	return BinaryRational{value.significand * value.significand,
	                      value.exponent * 2};
}

[[nodiscard]] inline auto add(BinaryRational const& left,
                              BinaryRational const& right)
		-> std::expected<BinaryRational, SupNormFailure> {
	if (left.significand == 0) {
		return right;
	}
	if (right.significand == 0) {
		return left;
	}
	auto const exponent = std::min(left.exponent, right.exponent);
	auto const left_difference =
			static_cast<std::int64_t>(left.exponent) - exponent;
	auto const right_difference =
			static_cast<std::int64_t>(right.exponent) - exponent;
	if (left_difference < 0 || right_difference < 0 ||
	    left_difference > std::numeric_limits<unsigned>::max() ||
	    right_difference > std::numeric_limits<unsigned>::max()) {
		return std::unexpected(SupNormFailure::ResourceOverflow);
	}
	auto const left_shift = static_cast<unsigned>(left_difference);
	auto const right_shift = static_cast<unsigned>(right_difference);
	return BinaryRational{
			(left.significand << left_shift) + (right.significand << right_shift),
			exponent};
}

[[nodiscard]] inline auto less_equal(BinaryRational const& left,
                                     BinaryRational const& right)
		-> std::expected<bool, SupNormFailure> {
	if (left.significand == 0) {
		return true;
	}
	if (right.significand == 0) {
		return false;
	}
	auto const exponent = std::min(left.exponent, right.exponent);
	auto const left_difference =
			static_cast<std::int64_t>(left.exponent) - exponent;
	auto const right_difference =
			static_cast<std::int64_t>(right.exponent) - exponent;
	if (left_difference < 0 || right_difference < 0 ||
	    left_difference > std::numeric_limits<unsigned>::max() ||
	    right_difference > std::numeric_limits<unsigned>::max()) {
		return std::unexpected(SupNormFailure::ResourceOverflow);
	}
	auto const left_shift = static_cast<unsigned>(left_difference);
	auto const right_shift = static_cast<unsigned>(right_difference);
	return (left.significand << left_shift) <= (right.significand << right_shift);
}

[[nodiscard]] inline auto subtract_positive(BinaryRational const& left,
                                            BinaryRational const& right)
		-> std::expected<BinaryRational, SupNormFailure> {
	if (left.significand == 0) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	auto const exponent = std::min(left.exponent, right.exponent);
	auto const left_difference =
			static_cast<std::int64_t>(left.exponent) - exponent;
	auto const right_difference =
			static_cast<std::int64_t>(right.exponent) - exponent;
	if (left_difference < 0 || right_difference < 0 ||
	    left_difference > std::numeric_limits<unsigned>::max() ||
	    right_difference > std::numeric_limits<unsigned>::max()) {
		return std::unexpected(SupNormFailure::ResourceOverflow);
	}
	cpp_int const left_aligned = left.significand
	                             << static_cast<unsigned>(left_difference);
	cpp_int const right_aligned = right.significand
	                              << static_cast<unsigned>(right_difference);
	if (left_aligned <= right_aligned) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	cpp_int difference = left_aligned - right_aligned;
	auto normalized_exponent = exponent;
	while ((difference & 1) == 0) {
		difference >>= 1U;
		if (normalized_exponent == std::numeric_limits<int>::max()) {
			return std::unexpected(SupNormFailure::ResourceOverflow);
		}
		++normalized_exponent;
	}
	return BinaryRational{std::move(difference), normalized_exponent};
}
}  // namespace exact_geometry

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto closed_disc_contains_zero_exact(std::complex<Real> center,
                                                   Real radius,
                                                   DiscNormWorkLedger* ledger)
		-> std::expected<bool, SupNormFailure> {
	if (!std::isfinite(center.real()) || !std::isfinite(center.imag())) {
		return std::unexpected(SupNormFailure::NonFiniteCenter);
	}
	if (!std::isfinite(radius) || radius < Real{}) {
		return std::unexpected(SupNormFailure::InvalidRadius);
	}
	try {
		auto const squared = [](Real value) {
			return exact_geometry::decompose(value).and_then(
					[](auto const& binary) { return exact_geometry::square(binary); });
		};
		auto real_square = squared(center.real());
		if (!real_square) {
			return std::unexpected(real_square.error());
		}
		auto imaginary_square = squared(center.imag());
		if (!imaginary_square) {
			return std::unexpected(imaginary_square.error());
		}
		auto center_square = exact_geometry::add(*real_square, *imaginary_square);
		if (!center_square) {
			return std::unexpected(center_square.error());
		}
		auto radius_square = squared(radius);
		if (!radius_square) {
			return std::unexpected(radius_square.error());
		}
		auto comparison =
				exact_geometry::less_equal(*center_square, *radius_square);
		if (!comparison) {
			return std::unexpected(comparison.error());
		}
		auto charged = charge_exact_geometry_proofs(ledger);
		if (!charged) {
			return std::unexpected(charged.error());
		}
		return *comparison;
	} catch (std::bad_alloc const&) {
		return std::unexpected(SupNormFailure::AllocationFailure);
	}
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto finite_complex_magnitude_enclosure(
		std::complex<Real> value,
		DiscNormWorkLedger* ledger)
		-> std::expected<quest_qsvt::intervals::interval<Real>, SupNormFailure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	if (!std::isfinite(value.real()) || !std::isfinite(value.imag())) {
		return std::unexpected(SupNormFailure::NonFiniteCoefficient);
	}
	auto finish =
			[&](Interval result,
	        bool exact_dyadic_proof) -> std::expected<Interval, SupNormFailure> {
		auto interval_charged = charge_interval_operations(ledger);
		if (!interval_charged) {
			return std::unexpected(interval_charged.error());
		}
		if (exact_dyadic_proof) {
			auto proof_charged = charge_exact_geometry_proofs(ledger);
			if (!proof_charged) {
				return std::unexpected(proof_charged.error());
			}
		}
		return result;
	};
	if (value.imag() == Real{}) {
		return finish(Interval::point(std::fabs(value.real())), false);
	}
	if (value.real() == Real{}) {
		return finish(Interval::point(std::fabs(value.imag())), false);
	}
	try {
		auto const squared = [](Real component) {
			return exact_geometry::decompose(component).and_then(
					[](auto const& binary) { return exact_geometry::square(binary); });
		};
		auto real_square = squared(value.real());
		if (!real_square) {
			return std::unexpected(real_square.error());
		}
		auto imaginary_square = squared(value.imag());
		if (!imaginary_square) {
			return std::unexpected(imaginary_square.error());
		}
		auto sum = exact_geometry::add(*real_square, *imaginary_square);
		if (!sum) {
			return std::unexpected(sum.error());
		}
		auto compare_square = [&](Real candidate)
				-> std::expected<std::pair<bool, bool>, SupNormFailure> {
			auto candidate_square = squared(candidate);
			if (!candidate_square) {
				return std::unexpected(candidate_square.error());
			}
			auto candidate_le_sum =
					exact_geometry::less_equal(*candidate_square, *sum);
			if (!candidate_le_sum) {
				return std::unexpected(candidate_le_sum.error());
			}
			auto sum_le_candidate =
					exact_geometry::less_equal(*sum, *candidate_square);
			if (!sum_le_candidate) {
				return std::unexpected(sum_le_candidate.error());
			}
			return std::pair{*candidate_le_sum, *sum_le_candidate};
		};

		auto candidate = std::hypot(value.real(), value.imag());
		if (!std::isfinite(candidate)) {
			return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
		}
		auto ordering = compare_square(candidate);
		if (!ordering) {
			return std::unexpected(ordering.error());
		}
		if (ordering->first && ordering->second) {
			return finish(Interval::point(candidate), true);
		}
		// The libm value is only a starting point. Every accepted endpoint is
		// proved by exact dyadic square comparison; failure to find an adjacent
		// bracket is a typed arithmetic failure, never an unverified estimate.
		for (auto step = 0; step < (std::numeric_limits<Real>::digits + 4);
		     ++step) {
			if (ordering->first) {
				auto const upper =
						std::nextafter(candidate, std::numeric_limits<Real>::infinity());
				if (!std::isfinite(upper)) {
					return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
				}
				auto upper_ordering = compare_square(upper);
				if (!upper_ordering) {
					return std::unexpected(upper_ordering.error());
				}
				if (upper_ordering->second) {
					return finish(Interval{candidate, upper}, true);
				}
				candidate = upper;
				ordering = upper_ordering;
			} else {
				auto const lower = std::nextafter(candidate, Real{});
				auto lower_ordering = compare_square(lower);
				if (!lower_ordering) {
					return std::unexpected(lower_ordering.error());
				}
				if (lower_ordering->first) {
					return finish(Interval{lower, candidate}, true);
				}
				candidate = lower;
				ordering = lower_ordering;
			}
		}
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	} catch (std::bad_alloc const&) {
		return std::unexpected(SupNormFailure::AllocationFailure);
	}
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto positive_distance_from_origin_to_disc_enclosure(
		std::complex<Real> center,
		Real radius,
		DiscNormWorkLedger* ledger = nullptr)
		-> std::expected<quest_qsvt::intervals::interval<Real>, SupNormFailure> {
	if (!std::isfinite(center.real()) || !std::isfinite(center.imag())) {
		return std::unexpected(SupNormFailure::NonFiniteCenter);
	}
	if (!std::isfinite(radius) || radius < Real{}) {
		return std::unexpected(SupNormFailure::InvalidRadius);
	}
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(SupNormFailure::DirectedRoundingFailure);
	}
	using Interval = quest_qsvt::intervals::interval<Real>;
	auto magnitude = finite_complex_magnitude_enclosure(center, ledger);
	if (!magnitude) {
		return std::unexpected(magnitude.error());
	}
	auto const coarse = *magnitude - Interval::point(radius);
	if (coarse.is_empty() || !std::isfinite(coarse.upper_unchecked()) ||
	    coarse.upper_unchecked() <= Real{}) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	auto coarse_charged = charge_interval_operations(ledger);
	if (!coarse_charged) {
		return std::unexpected(coarse_charged.error());
	}
	if (coarse.lower_unchecked() > Real{}) {
		return coarse;
	}
	try {
		auto const squared = [](Real value) {
			return exact_geometry::decompose(value).and_then(
					[](auto const& binary) { return exact_geometry::square(binary); });
		};
		auto real_square = squared(center.real());
		if (!real_square) {
			return std::unexpected(real_square.error());
		}
		auto imaginary_square = squared(center.imag());
		if (!imaginary_square) {
			return std::unexpected(imaginary_square.error());
		}
		auto center_square = exact_geometry::add(*real_square, *imaginary_square);
		if (!center_square) {
			return std::unexpected(center_square.error());
		}
		auto radius_square = squared(radius);
		if (!radius_square) {
			return std::unexpected(radius_square.error());
		}
		auto squared_gap =
				exact_geometry::subtract_positive(*center_square, *radius_square);
		if (!squared_gap) {
			return std::unexpected(squared_gap.error());
		}
		auto proof_charged = charge_exact_geometry_proofs(ledger);
		if (!proof_charged) {
			return std::unexpected(proof_charged.error());
		}
		auto const denominator = *magnitude + Interval::point(radius);
		if (denominator.is_empty() ||
		    !std::isfinite(denominator.upper_unchecked()) ||
		    denominator.upper_unchecked() <= Real{}) {
			return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
		}
		auto denominator_charged = charge_interval_operations(ledger);
		if (!denominator_charged) {
			return std::unexpected(denominator_charged.error());
		}
		// For S=|c|^2-R^2>0, delta=S/(|c|+R).  If
		// 2^a <= S and |c|+R < 2^b, then 2^(a-b) is a strict,
		// representable lower bound whenever that power is supported by Real.
		// This avoids overflowing S near the largest finite endpoint.
		auto const significand_msb =
				boost::multiprecision::msb(squared_gap->significand);
		auto const numerator_floor_exponent =
				static_cast<std::int64_t>(squared_gap->exponent) +
				static_cast<std::int64_t>(significand_msb);
		auto denominator_ceiling_exponent = 0;
		(void)std::frexp(denominator.upper_unchecked(),
		                 &denominator_ceiling_exponent);
		auto const lower_exponent =
				numerator_floor_exponent - denominator_ceiling_exponent;
		constexpr auto minimum_subnormal_exponent =
				static_cast<std::int64_t>(std::numeric_limits<Real>::min_exponent) -
				static_cast<std::int64_t>(std::numeric_limits<Real>::digits);
		if (lower_exponent < minimum_subnormal_exponent) {
			return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
		}
		if (lower_exponent < std::numeric_limits<int>::min() ||
		    lower_exponent > std::numeric_limits<int>::max()) {
			return std::unexpected(SupNormFailure::ResourceOverflow);
		}
		auto const positive_lower =
				std::ldexp(Real{1}, static_cast<int>(lower_exponent));
		if (!std::isfinite(positive_lower) || positive_lower <= Real{} ||
		    positive_lower > coarse.upper_unchecked()) {
			return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
		}
		return Interval{positive_lower, coarse.upper_unchecked()};
	} catch (std::bad_alloc const&) {
		return std::unexpected(SupNormFailure::AllocationFailure);
	}
}

namespace rectangular {
template <quest_qsvt::intervals::production_interval_endpoint Real>
using Interval = quest_qsvt::intervals::interval<Real>;

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto point(std::complex<Real> value) -> ComplexRectangle<Real> {
	return {Interval<Real>::point(value.real()),
	        Interval<Real>::point(value.imag())};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto real(Interval<Real> value) -> ComplexRectangle<Real> {
	return {value, Interval<Real>::point(Real{})};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto add(ComplexRectangle<Real> const& left,
                       ComplexRectangle<Real> const& right)
		-> ComplexRectangle<Real> {
	return {left.real() + right.real(), left.imaginary() + right.imaginary()};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto subtract(ComplexRectangle<Real> const& left,
                            ComplexRectangle<Real> const& right)
		-> ComplexRectangle<Real> {
	return {left.real() - right.real(), left.imaginary() - right.imaginary()};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto multiply(ComplexRectangle<Real> const& left,
                            ComplexRectangle<Real> const& right)
		-> ComplexRectangle<Real> {
	return {
			(left.real() * right.real()) - (left.imaginary() * right.imaginary()),
			(left.real() * right.imaginary()) + (left.imaginary() * right.real())};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto scale(ComplexRectangle<Real> const& value,
                         Interval<Real> const& factor)
		-> ComplexRectangle<Real> {
	return {value.real() * factor, value.imaginary() * factor};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto divide(ComplexRectangle<Real> const& value,
                          Interval<Real> const& divisor)
		-> ComplexRectangle<Real> {
	return {value.real() / divisor, value.imaginary() / divisor};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto finite(ComplexRectangle<Real> const& value) -> bool {
	return !value.real().is_empty() && !value.imaginary().is_empty() &&
	       std::isfinite(value.real().lower_unchecked()) &&
	       std::isfinite(value.real().upper_unchecked()) &&
	       std::isfinite(value.imaginary().lower_unchecked()) &&
	       std::isfinite(value.imaginary().upper_unchecked());
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto reciprocal(ComplexRectangle<Real> const& value)
		-> std::expected<ComplexRectangle<Real>, SupNormFailure> {
	auto const denominator =
			(value.real() * value.real()) + (value.imaginary() * value.imaginary());
	if (denominator.is_empty() || denominator.lower_unchecked() <= Real{} ||
	    !std::isfinite(denominator.upper_unchecked())) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	auto result = ComplexRectangle<Real>{
			value.real() / denominator,
			(Interval<Real>::point(Real{}) - value.imaginary()) / denominator};
	if (!finite(result)) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	return result;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto power_nonnegative(ComplexRectangle<Real> base,
                                     std::uint64_t exponent)
		-> std::expected<ComplexRectangle<Real>, SupNormFailure> {
	auto result = point(std::complex<Real>{Real{1}, Real{}});
	while (exponent != 0) {
		if ((exponent & 1U) != 0U) {
			result = multiply(result, base);
			if (!finite(result)) {
				return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
			}
		}
		exponent >>= 1U;
		if (exponent != 0) {
			base = multiply(base, base);
			if (!finite(base)) {
				return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
			}
		}
	}
	return result;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto magnitude(ComplexRectangle<Real> const& value)
		-> std::expected<Interval<Real>, SupNormFailure> {
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(SupNormFailure::DirectedRoundingFailure);
	}
	if (!finite(value)) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	auto const component_magnitude = [](Interval<Real> const& component) {
		auto const lower = component.contains(Real{})
		                       ? Real{}
		                       : std::min(std::fabs(component.lower_unchecked()),
		                                  std::fabs(component.upper_unchecked()));
		auto const upper = std::max(std::fabs(component.lower_unchecked()),
		                            std::fabs(component.upper_unchecked()));
		return Interval<Real>{lower, upper};
	};
	auto const real_magnitude = component_magnitude(value.real());
	auto const imaginary_magnitude = component_magnitude(value.imaginary());
	auto result =
			quest_qsvt::intervals::sqrt((real_magnitude * real_magnitude) +
	                                (imaginary_magnitude * imaginary_magnitude));
	if (result.is_empty() || !std::isfinite(result.lower_unchecked()) ||
	    !std::isfinite(result.upper_unchecked())) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	return result;
}
}  // namespace rectangular

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto nonnegative_index_interval(std::uint64_t value)
		-> std::expected<quest_qsvt::intervals::interval<Real>, SupNormFailure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	if (value > static_cast<std::uint64_t>(std::numeric_limits<int>::max())) {
		return std::unexpected(SupNormFailure::InvalidSupport);
	}
	auto const candidate = static_cast<Real>(value);
	if (!std::isfinite(candidate) || candidate < Real{}) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	auto const candidate_integer = static_cast<std::uint64_t>(candidate);
	if (candidate_integer == value) {
		return Interval::point(candidate);
	}
	if (candidate_integer < value) {
		auto const upper =
				std::nextafter(candidate, std::numeric_limits<Real>::infinity());
		if (!std::isfinite(upper) || static_cast<std::uint64_t>(upper) < value) {
			return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
		}
		return Interval{candidate, upper};
	}
	auto const lower = std::nextafter(candidate, Real{});
	if (lower < Real{} || static_cast<std::uint64_t>(lower) > value) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	return Interval{lower, candidate};
}

template <quest_qsvt::intervals::production_interval_endpoint Real, Basis B>
[[nodiscard]] auto evaluate_native_at_rectangle(
		Polynomial<std::complex<Real>, B> const& polynomial,
		ComplexRectangle<Real> const& z,
		std::optional<CoefficientSupport> const& active_support)
		-> std::expected<ComplexRectangle<Real>, SupNormFailure> {
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(SupNormFailure::DirectedRoundingFailure);
	}
	using Interval = rectangular::Interval<Real>;
	auto const zero = rectangular::point(std::complex<Real>{});
	auto const one = rectangular::point(std::complex<Real>{Real{1}, Real{}});
	if (!rectangular::finite(z)) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	auto const coefficient = [&](std::size_t index) {
		return rectangular::point(
				polynomial.coeffs_dense()[static_cast<Eigen::Index>(index)]);
	};
	auto const count = static_cast<std::size_t>(polynomial.coeffs_dense().size());
	auto result = zero;
	if (!active_support) {
		return result;
	}
	if constexpr (B == Basis::Monomial || B == Basis::Laurent) {
		auto const offset = static_cast<std::int64_t>(polynomial.offset());
		auto const first_exponent =
				static_cast<std::int64_t>(active_support->first_exponent());
		auto const last_exponent =
				static_cast<std::int64_t>(active_support->last_exponent());
		if (first_exponent < offset || last_exponent < first_exponent ||
		    last_exponent - offset >= static_cast<std::int64_t>(count)) {
			return std::unexpected(SupNormFailure::InvalidSupport);
		}
		auto const first_index = static_cast<std::size_t>(first_exponent - offset);
		auto const last_index = static_cast<std::size_t>(last_exponent - offset);
		result = coefficient(last_index);
		for (auto index = last_index; index != first_index; --index) {
			result = rectangular::add(coefficient(index - 1),
			                          rectangular::multiply(z, result));
		}
		if (first_exponent != 0) {
			auto factor = rectangular::power_nonnegative(
					z, static_cast<std::uint64_t>(first_exponent > 0 ? first_exponent
			                                                     : -first_exponent));
			if (!factor) {
				return std::unexpected(factor.error());
			}
			if (first_exponent < 0) {
				factor = rectangular::reciprocal(*factor);
				if (!factor) {
					return std::unexpected(factor.error());
				}
			}
			result = rectangular::multiply(result, *factor);
		}
	} else {
		auto accumulate = [&](std::size_t index,
		                      ComplexRectangle<Real> const& basis_value) {
			result = rectangular::add(
					result, rectangular::multiply(coefficient(index), basis_value));
		};
		auto const first_exponent = active_support->first_exponent();
		auto const last_exponent = active_support->last_exponent();
		if (first_exponent < 0 || last_exponent < first_exponent ||
		    static_cast<std::uint64_t>(last_exponent) >= count) {
			return std::unexpected(SupNormFailure::InvalidSupport);
		}
		auto const active_count = static_cast<std::size_t>(last_exponent) + 1;
		if (active_count != 0) {
			auto previous_previous = one;
			accumulate(0, previous_previous);
			if (active_count > 1) {
				auto previous = [&] {
					if constexpr (B == Basis::Chebyshev) {
						return z;
					} else if constexpr (B == Basis::Hermite) {
						auto const multiplier = polynomial.params().hermite_convention() ==
						                                HermiteConvention::Physicists
						                            ? Real{2}
						                            : Real{1};
						return rectangular::scale(z, Interval::point(multiplier));
					} else if constexpr (B == Basis::Laguerre) {
						return rectangular::subtract(
								rectangular::real(
										Interval::point(Real{1}) +
										Interval::point(polynomial.params().laguerre_alpha())),
								z);
					} else {
						auto const alpha =
								Interval::point(polynomial.params().jacobi_alpha());
						auto const beta =
								Interval::point(polynomial.params().jacobi_beta());
						auto const two = Interval::point(Real{2});
						return rectangular::add(
								rectangular::real((alpha - beta) / two),
								rectangular::scale(z, (alpha + beta + two) / two));
					}
				}();
				accumulate(1, previous);
				for (auto index = std::size_t{2}; index < active_count; ++index) {
					auto index_interval = nonnegative_index_interval<Real>(index);
					if (!index_interval) {
						return std::unexpected(index_interval.error());
					}
					auto const one_interval = Interval::point(Real{1});
					auto const two_interval = Interval::point(Real{2});
					auto const n = *index_interval;
					auto const k = n - one_interval;
					auto current = [&] {
						if constexpr (B == Basis::Chebyshev) {
							return rectangular::subtract(
									rectangular::scale(rectangular::multiply(z, previous),
							                       Interval::point(Real{2})),
									previous_previous);
						} else if constexpr (B == Basis::Hermite) {
							auto const physicists =
									polynomial.params().hermite_convention() ==
									HermiteConvention::Physicists;
							return rectangular::subtract(
									rectangular::scale(
											rectangular::multiply(z, previous),
											Interval::point(physicists ? Real{2} : Real{1})),
									rectangular::scale(previous_previous,
							                       physicists ? two_interval * k : k));
						} else if constexpr (B == Basis::Laguerre) {
							auto const alpha =
									Interval::point(polynomial.params().laguerre_alpha());
							// Form the recurrence coefficient as an interval expression;
							// source parameters and integer degrees are not point-rounded.
							auto const leading = (two_interval * k) + one_interval + alpha;
							auto numerator = rectangular::subtract(
									rectangular::multiply(
											rectangular::subtract(rectangular::real(leading), z),
											previous),
									rectangular::scale(previous_previous, k + alpha));
							return rectangular::divide(numerator, k + one_interval);
						} else {
							auto const alpha =
									Interval::point(polynomial.params().jacobi_alpha());
							auto const beta =
									Interval::point(polynomial.params().jacobi_beta());
							auto const two = two_interval;
							auto const two_n_ab = (two * n) + alpha + beta;
							auto const denominator =
									two * n * (n + alpha + beta) * (two_n_ab - two);
							auto const x_coefficient =
									((two_n_ab - one_interval) * two_n_ab * (two_n_ab - two)) /
									denominator;
							auto const constant_coefficient =
									((two_n_ab - one_interval) *
							     ((alpha * alpha) - (beta * beta))) /
									denominator;
							auto const previous_coefficient =
									(two * (n + alpha - one_interval) *
							     (n + beta - one_interval) * two_n_ab) /
									denominator;
							return rectangular::subtract(
									rectangular::multiply(
											rectangular::add(rectangular::scale(z, x_coefficient),
							                         rectangular::real(constant_coefficient)),
											previous),
									rectangular::scale(previous_previous, previous_coefficient));
						}
					}();
					if (!rectangular::finite(current)) {
						return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
					}
					accumulate(index, current);
					previous_previous = previous;
					previous = current;
				}
			}
		}
	}
	if (!rectangular::finite(result)) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	return result;
}

template <quest_qsvt::intervals::production_interval_endpoint Real, Basis B>
[[nodiscard]] auto evaluate_native_at_point(
		Polynomial<std::complex<Real>, B> const& polynomial,
		std::complex<Real> point,
		std::optional<CoefficientSupport> const& active_support)
		-> std::expected<ComplexRectangle<Real>, SupNormFailure> {
	return evaluate_native_at_rectangle(polynomial, rectangular::point(point),
	                                    active_support);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
struct DiscNormSourceMetadata {
	Basis basis;
	BasisParams<Real> parameters;
	std::optional<ExponentRange> allocated_range;
	std::optional<CoefficientSupport> nonzero_support;
	std::optional<std::complex<Real>> sole_nonzero_coefficient;
	std::size_t coefficient_payload_bytes;
	std::size_t coefficient_count;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto native_point_recurrence_steps(
		DiscNormSourceMetadata<Real> const& source)
		-> std::expected<std::size_t, SupNormFailure> {
	if (!source.nonzero_support) {
		return std::size_t{};
	}
	auto const first = source.nonzero_support->first_exponent();
	auto const last = source.nonzero_support->last_exponent();
	if (last < first) {
		return std::unexpected(SupNormFailure::InvalidSupport);
	}
	if (source.basis == Basis::Monomial || source.basis == Basis::Laurent) {
		return static_cast<std::size_t>(static_cast<std::int64_t>(last) -
		                                static_cast<std::int64_t>(first));
	}
	if (first < 0) {
		return std::unexpected(SupNormFailure::InvalidSupport);
	}
	return static_cast<std::size_t>(last);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto rescan_disc_norm_source(
		DiscNormPolynomialVariant<Real> const& polynomial)
		-> std::expected<DiscNormSourceMetadata<Real>, SupNormFailure> {
	return std::visit(
			[](auto const& value)
					-> std::expected<DiscNormSourceMetadata<Real>, SupNormFailure> {
				using PolynomialType = std::remove_cvref_t<decltype(value)>;
				if constexpr (PolynomialType::basis_v == Basis::Hermite) {
					switch (value.params().hermite_convention()) {
						case HermiteConvention::Probabilists:
						case HermiteConvention::Physicists:
							break;
						default:
							return std::unexpected(SupNormFailure::InvalidBasisParameters);
					}
				} else if constexpr (PolynomialType::basis_v == Basis::Laguerre) {
					auto const alpha = value.params().laguerre_alpha();
					if (!std::isfinite(alpha) || alpha <= Real{-1}) {
						return std::unexpected(SupNormFailure::InvalidBasisParameters);
					}
				} else if constexpr (PolynomialType::basis_v == Basis::Jacobi) {
					auto const alpha = value.params().jacobi_alpha();
					auto const beta = value.params().jacobi_beta();
					if (!std::isfinite(alpha) || !std::isfinite(beta) ||
			        alpha <= Real{-1} || beta <= Real{-1}) {
						return std::unexpected(SupNormFailure::InvalidBasisParameters);
					}
				}
				auto const dense_size = value.coeffs_dense().size();
				if (dense_size < 0 ||
		        dense_size > static_cast<decltype(dense_size)>(
														 std::numeric_limits<int>::max())) {
					return std::unexpected(SupNormFailure::InvalidSupport);
				}
				auto const count = static_cast<std::size_t>(dense_size);
				if (count > std::numeric_limits<std::size_t>::max() /
		                    sizeof(std::complex<Real>)) {
					return std::unexpected(SupNormFailure::ResourceOverflow);
				}
				auto const first = static_cast<std::int64_t>(value.offset());
				auto const size = static_cast<std::int64_t>(dense_size);
				if (size > 0 && (first + size - 1 < std::numeric_limits<int>::min() ||
		                     first + size - 1 > std::numeric_limits<int>::max())) {
					return std::unexpected(SupNormFailure::InvalidSupport);
				}
				auto nonzero_count = std::size_t{};
				auto first_nonzero = int{};
				auto last_nonzero = int{};
				auto sole_coefficient = std::optional<std::complex<Real>>{};
				for (auto index = std::size_t{}; index < count; ++index) {
					auto const coefficient =
							value.coeffs_dense()[static_cast<Eigen::Index>(index)];
					if (!std::isfinite(coefficient.real()) ||
			        !std::isfinite(coefficient.imag())) {
						return std::unexpected(SupNormFailure::NonFiniteCoefficient);
					}
					if (coefficient != std::complex<Real>{}) {
						auto const exponent =
								static_cast<int>(first + static_cast<std::int64_t>(index));
						if (nonzero_count == 0) {
							first_nonzero = exponent;
							sole_coefficient = coefficient;
						} else {
							sole_coefficient.reset();
						}
						last_nonzero = exponent;
						++nonzero_count;
					}
				}
				auto const allocated = count == 0
		                               ? std::optional<ExponentRange>{}
		                               : std::optional<ExponentRange>{ExponentRange{
																				 static_cast<int>(first),
																				 static_cast<int>(first + size - 1)}};
				auto const support =
						nonzero_count == 0
								? std::optional<CoefficientSupport>{}
								: std::optional<CoefficientSupport>{CoefficientSupport{
											first_nonzero, last_nonzero, nonzero_count}};
				return DiscNormSourceMetadata<Real>{PolynomialType::basis_v,
		                                        value.params(),
		                                        allocated,
		                                        support,
		                                        sole_coefficient,
		                                        count * sizeof(std::complex<Real>),
		                                        count};
			},
			polynomial);
}

[[nodiscard]] constexpr auto same_range(ExponentRange const& left,
                                        ExponentRange const& right) -> bool {
	return left.first_exponent() == right.first_exponent() &&
	       left.last_exponent() == right.last_exponent();
}

template <typename T, typename Equal>
[[nodiscard]] auto same_optional(std::optional<T> const& left,
                                 std::optional<T> const& right,
                                 Equal equal) -> bool {
	return left.has_value() == right.has_value() &&
	       (!left || equal(*left, *right));
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
struct PreparedTail {
	std::optional<CoefficientSupport> retained_support;
	std::size_t discarded_count;
	Real discarded_l1_upper;
	Real weighted_upper;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto discard_centered_coefficient(
		Real magnitude_upper,
		CoefficientTailPolicy policy,
		Real threshold) noexcept -> bool {
	return policy == CoefficientTailPolicy::ExactZero
	           ? magnitude_upper == Real{}
	           : magnitude_upper <= threshold;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
struct NativeDiscUpperBound {
	Real upper_bound;
	std::size_t coefficient_scans;
	std::size_t recurrence_steps;
};

enum class NativeDiscCoefficientSelection : std::uint8_t {
	prepared_tail,
	retain_full_source
};

[[nodiscard]] inline auto power_multiplication_work(std::uint64_t exponent)
		-> std::expected<std::size_t, SupNormFailure> {
	if (exponent == 0) {
		return std::size_t{};
	}
	auto const ones = static_cast<std::size_t>(std::popcount(exponent));
	auto const width = static_cast<std::size_t>(std::bit_width(exponent));
	auto const squares = width - 1;
	if (ones > std::numeric_limits<std::size_t>::max() - squares) {
		return std::unexpected(SupNormFailure::AccountingOverflow);
	}
	return ones + squares;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto interval_power_nonnegative(
		quest_qsvt::intervals::interval<Real> base,
		std::uint64_t exponent,
		DiscNormWorkLedger* ledger = nullptr)
		-> std::expected<quest_qsvt::intervals::interval<Real>, SupNormFailure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	auto multiplication_work = power_multiplication_work(exponent);
	if (!multiplication_work) {
		return std::unexpected(multiplication_work.error());
	}
	auto result = Interval::point(Real{1});
	while (exponent != 0) {
		if ((exponent & 1U) != 0U) {
			result = result * base;
		}
		exponent >>= 1U;
		if (exponent != 0) {
			base = base * base;
		}
		if (result.is_empty() || base.is_empty() ||
		    !std::isfinite(result.upper_unchecked()) ||
		    !std::isfinite(base.upper_unchecked())) {
			return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
		}
	}
	auto charged = charge_interval_operations(ledger, *multiplication_work);
	if (!charged) {
		return std::unexpected(charged.error());
	}
	return result;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto prepare_tail(
		DiscNormPolynomialVariant<Real> const& polynomial,
		DiscNormSourceMetadata<Real> const& source,
		std::complex<Real> center,
		Real radius,
		SupNormConfig<Real> const& config,
		DiscNormWorkLedger* ledger)
		-> std::expected<PreparedTail<Real>, SupNormFailure> {
	auto const allocated_count =
			source.allocated_range
					? static_cast<std::size_t>(
								static_cast<std::int64_t>(
										source.allocated_range->last_exponent()) -
								static_cast<std::int64_t>(
										source.allocated_range->first_exponent()) +
								1)
					: std::size_t{};
	if (config.tail_policy() == CoefficientTailPolicy::ExactZero) {
		auto const retained_count = source.nonzero_support
		                                ? source.nonzero_support->nonzero_count()
		                                : std::size_t{};
		return PreparedTail<Real>{source.nonzero_support,
		                          allocated_count - retained_count, Real{}, Real{}};
	}
	auto const native_constant = source.nonzero_support &&
	                             source.nonzero_support->nonzero_count() == 1 &&
	                             source.nonzero_support->first_exponent() == 0 &&
	                             source.nonzero_support->last_exponent() == 0;
	if (source.basis != Basis::Monomial && source.basis != Basis::Laurent &&
	    source.nonzero_support && !native_constant) {
		return std::unexpected(SupNormFailure::UnsupportedCertifiedBasis);
	}
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(SupNormFailure::DirectedRoundingFailure);
	}
	using Interval = quest_qsvt::intervals::interval<Real>;
	auto rho = std::optional<Interval>{};
	auto delta = std::optional<Interval>{};
	auto discarded_count = std::size_t{};
	auto retained_count = std::size_t{};
	auto first_retained = int{};
	auto last_retained = int{};
	auto discarded_l1 = Interval::point(Real{});
	auto weighted_tail = Interval::point(Real{});
	auto scanned = std::visit(
			[&](auto const& value) -> std::expected<void, SupNormFailure> {
				auto const count =
						static_cast<std::size_t>(value.coeffs_dense().size());
				for (auto index = std::size_t{}; index < count; ++index) {
					auto const exponent =
							static_cast<int>(static_cast<std::int64_t>(value.offset()) +
			                         static_cast<std::int64_t>(index));
					auto magnitude = finite_complex_magnitude_enclosure(
							value.coeffs_dense()[static_cast<Eigen::Index>(index)], ledger);
					if (!magnitude) {
						return std::unexpected(magnitude.error());
					}
					if (discard_centered_coefficient(magnitude->upper_unchecked(),
			                                     config.tail_policy(),
			                                     config.coefficient_threshold())) {
						++discarded_count;
						discarded_l1 = discarded_l1 + *magnitude;
						auto l1_charged = charge_interval_operations(ledger);
						if (!l1_charged) {
							return std::unexpected(l1_charged.error());
						}
						if (magnitude->upper_unchecked() == Real{}) {
							continue;
						}
						auto weight = [&]() -> std::expected<Interval, SupNormFailure> {
							if (exponent == 0) {
								return Interval::point(Real{1});
							}
							if (exponent > 0) {
								if (!rho) {
									auto center_magnitude =
											finite_complex_magnitude_enclosure(center, ledger);
									if (!center_magnitude) {
										return std::unexpected(center_magnitude.error());
									}
									rho = *center_magnitude + Interval::point(radius);
									if (rho->is_empty() ||
							        !std::isfinite(rho->upper_unchecked())) {
										return std::unexpected(
												SupNormFailure::OutwardArithmeticFailure);
									}
									auto rho_charged = charge_interval_operations(ledger);
									if (!rho_charged) {
										return std::unexpected(rho_charged.error());
									}
								}
								return interval_power_nonnegative(
										*rho, static_cast<std::uint64_t>(exponent), ledger);
							}
							if (!delta) {
								auto distance = positive_distance_from_origin_to_disc_enclosure(
										center, radius, ledger);
								if (!distance) {
									return std::unexpected(distance.error());
								}
								delta = *distance;
							}
							auto positive_power = interval_power_nonnegative(
									*delta,
									static_cast<std::uint64_t>(
											-static_cast<std::int64_t>(exponent)),
									ledger);
							if (!positive_power) {
								return std::unexpected(positive_power.error());
							}
							auto reciprocal = Interval::point(Real{1}) / *positive_power;
							auto reciprocal_charged = charge_interval_operations(ledger);
							if (!reciprocal_charged) {
								return std::unexpected(reciprocal_charged.error());
							}
							return reciprocal;
						}();
						if (!weight) {
							return std::unexpected(weight.error());
						}
						weighted_tail = weighted_tail + (*magnitude * *weight);
						auto weighted_charged = charge_interval_operations(ledger, 2);
						if (!weighted_charged) {
							return std::unexpected(weighted_charged.error());
						}
					} else {
						if (retained_count == 0) {
							first_retained = exponent;
						}
						last_retained = exponent;
						++retained_count;
					}
				}
				return {};
			},
			polynomial);
	if (!scanned) {
		return std::unexpected(scanned.error());
	}
	if (discarded_l1.is_empty() || weighted_tail.is_empty() ||
	    !std::isfinite(discarded_l1.upper_unchecked()) ||
	    !std::isfinite(weighted_tail.upper_unchecked())) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	auto retained = retained_count == 0
	                    ? std::optional<CoefficientSupport>{}
	                    : std::optional<CoefficientSupport>{CoefficientSupport{
														first_retained, last_retained, retained_count}};
	return PreparedTail<Real>{retained, discarded_count,
	                          discarded_l1.upper_unchecked(),
	                          weighted_tail.upper_unchecked()};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto nonnegative_absolute_enclosure(
		quest_qsvt::intervals::interval<Real> const& value)
		-> std::expected<quest_qsvt::intervals::interval<Real>, SupNormFailure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	if (value.is_empty() || !std::isfinite(value.lower_unchecked()) ||
	    !std::isfinite(value.upper_unchecked())) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	auto const upper = std::max(std::fabs(value.lower_unchecked()),
	                            std::fabs(value.upper_unchecked()));
	if (!std::isfinite(upper)) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	return Interval{Real{}, upper};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto disc_radius_upper_enclosure(std::complex<Real> center,
                                               Real radius,
                                               DiscNormWorkLedger* ledger)
		-> std::expected<quest_qsvt::intervals::interval<Real>, SupNormFailure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	auto magnitude = finite_complex_magnitude_enclosure(center, ledger);
	if (!magnitude) {
		return std::unexpected(magnitude.error());
	}
	auto result = *magnitude + Interval::point(radius);
	auto charged = charge_interval_operations(ledger);
	if (!charged) {
		return std::unexpected(charged.error());
	}
	if (result.is_empty() || !std::isfinite(result.upper_unchecked()) ||
	    result.lower_unchecked() < Real{}) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	return result;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto native_disc_upper_bound(
		DiscNormPolynomialVariant<Real> const& polynomial,
		PreparedTail<Real> const& tail,
		std::complex<Real> center,
		Real radius,
		SupNormConfig<Real> const& config,
		DiscNormWorkLedger* ledger,
		NativeDiscCoefficientSelection coefficient_selection =
				NativeDiscCoefficientSelection::prepared_tail)
		-> std::expected<NativeDiscUpperBound<Real>, SupNormFailure> {
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(SupNormFailure::DirectedRoundingFailure);
	}
	using Interval = quest_qsvt::intervals::interval<Real>;
	auto sum = Interval::point(Real{});
	auto coefficient_scans = std::size_t{};
	auto recurrence_steps = std::size_t{};

	auto accumulate =
			[&](std::complex<Real> coefficient,
	        Interval const& basis_bound) -> std::expected<void, SupNormFailure> {
		if (coefficient_scans == std::numeric_limits<std::size_t>::max()) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		++coefficient_scans;
		auto magnitude = finite_complex_magnitude_enclosure(coefficient, ledger);
		if (!magnitude) {
			return std::unexpected(magnitude.error());
		}
		auto const retained =
				coefficient_selection ==
								NativeDiscCoefficientSelection::retain_full_source
						? true
						: !discard_centered_coefficient(magnitude->upper_unchecked(),
		                                        config.tail_policy(),
		                                        config.coefficient_threshold());
		if (!retained) {
			return {};
		}
		auto contribution = *magnitude * basis_bound;
		sum = sum + contribution;
		auto charged = charge_interval_operations(ledger, 2);
		if (!charged) {
			return std::unexpected(charged.error());
		}
		if (sum.is_empty() || !std::isfinite(sum.upper_unchecked())) {
			return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
		}
		return {};
	};

	auto evaluated = std::visit(
			[&](auto const& value) -> std::expected<void, SupNormFailure> {
				using PolynomialType = std::remove_cvref_t<decltype(value)>;
				constexpr auto basis = PolynomialType::basis_v;
				auto const count =
						static_cast<std::size_t>(value.coeffs_dense().size());
				if constexpr (basis == Basis::Monomial || basis == Basis::Laurent) {
					if (!tail.retained_support) {
						return {};
					}
					auto const first = tail.retained_support->first_exponent();
					auto const last = tail.retained_support->last_exponent();
					auto const offset = value.offset();
					if (first < offset || last < first ||
			        static_cast<std::int64_t>(last) - offset >=
			            static_cast<std::int64_t>(count)) {
						return std::unexpected(SupNormFailure::InvalidSupport);
					}
					auto rho = std::optional<Interval>{};
					auto delta = std::optional<Interval>{};
					auto radial_weight =
							[&](int exponent) -> std::expected<Interval, SupNormFailure> {
						if (exponent == 0) {
							return Interval::point(Real{1});
						}
						if (exponent > 0) {
							if (!rho) {
								auto enclosure =
										disc_radius_upper_enclosure(center, radius, ledger);
								if (!enclosure) {
									return std::unexpected(enclosure.error());
								}
								rho = *enclosure;
							}
							return interval_power_nonnegative(
									*rho, static_cast<std::uint64_t>(exponent), ledger);
						}
						if (!delta) {
							auto enclosure = positive_distance_from_origin_to_disc_enclosure(
									center, radius, ledger);
							if (!enclosure) {
								return std::unexpected(enclosure.error());
							}
							delta = *enclosure;
						}
						auto power = interval_power_nonnegative(
								*delta,
								static_cast<std::uint64_t>(
										-static_cast<std::int64_t>(exponent)),
								ledger);
						if (!power) {
							return std::unexpected(power.error());
						}
						auto reciprocal = Interval::point(Real{1}) / *power;
						auto charged = charge_interval_operations(ledger);
						if (!charged) {
							return std::unexpected(charged.error());
						}
						if (reciprocal.is_empty() ||
				        !std::isfinite(reciprocal.upper_unchecked())) {
							return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
						}
						return reciprocal;
					};
					auto weight = radial_weight(first);
					if (!weight) {
						return std::unexpected(weight.error());
					}
					for (auto exponent = first;; ++exponent) {
						auto const index = static_cast<std::size_t>(
								static_cast<std::int64_t>(exponent) - offset);
						auto accumulated = accumulate(
								value.coeffs_dense()[static_cast<Eigen::Index>(index)],
								*weight);
						if (!accumulated) {
							return std::unexpected(accumulated.error());
						}
						if (exponent == last) {
							break;
						}
						auto const next = exponent + 1;
						if (next == 0) {
							weight = Interval::point(Real{1});
						} else if (next > 0) {
							if (!rho) {
								auto next_rho =
										disc_radius_upper_enclosure(center, radius, ledger);
								if (!next_rho) {
									return std::unexpected(next_rho.error());
								}
								rho = *next_rho;
							}
							weight = *weight * *rho;
						} else {
							if (!delta) {
								auto next_delta =
										positive_distance_from_origin_to_disc_enclosure(
												center, radius, ledger);
								if (!next_delta) {
									return std::unexpected(next_delta.error());
								}
								delta = *next_delta;
							}
							weight = *weight * *delta;
						}
						if (!weight || weight->is_empty() ||
				        !std::isfinite(weight->upper_unchecked())) {
							return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
						}
						if (recurrence_steps == std::numeric_limits<std::size_t>::max()) {
							return std::unexpected(SupNormFailure::AccountingOverflow);
						}
						++recurrence_steps;
					}
					return {};
				} else {
					if (!tail.retained_support) {
						return {};
					}
					auto const first = tail.retained_support->first_exponent();
					auto const last = tail.retained_support->last_exponent();
					if (first < 0 || last < first ||
			        static_cast<std::uint64_t>(last) >= count) {
						return std::unexpected(SupNormFailure::InvalidSupport);
					}
					auto const active_count = static_cast<std::size_t>(last) + 1;
					auto rho = disc_radius_upper_enclosure(center, radius, ledger);
					if (!rho) {
						return std::unexpected(rho.error());
					}
					auto const one = Interval::point(Real{1});
					auto const two = Interval::point(Real{2});
					auto previous_previous = one;
					auto accumulated = accumulate(value.coeffs_dense()[0], one);
					if (!accumulated) {
						return std::unexpected(accumulated.error());
					}
					if (active_count == 1) {
						return {};
					}
					auto previous = [&]() -> std::expected<Interval, SupNormFailure> {
						if constexpr (basis == Basis::Chebyshev) {
							return *rho;
						} else if constexpr (basis == Basis::Hermite) {
							return (value.params().hermite_convention() ==
					                    HermiteConvention::Physicists
					                ? two
					                : one) *
					           *rho;
						} else if constexpr (basis == Basis::Laguerre) {
							auto absolute = nonnegative_absolute_enclosure(
									one + Interval::point(value.params().laguerre_alpha()));
							if (!absolute) {
								return std::unexpected(absolute.error());
							}
							return *absolute + *rho;
						} else {
							auto const alpha = Interval::point(value.params().jacobi_alpha());
							auto const beta = Interval::point(value.params().jacobi_beta());
							auto constant =
									nonnegative_absolute_enclosure((alpha - beta) / two);
							auto slope =
									nonnegative_absolute_enclosure((alpha + beta + two) / two);
							if (!constant || !slope) {
								return std::unexpected(!constant ? constant.error()
						                                     : slope.error());
							}
							return *constant + (*slope * *rho);
						}
					}();
					if (!previous || previous->is_empty() ||
			        !std::isfinite(previous->upper_unchecked())) {
						return std::unexpected(
								previous ? SupNormFailure::OutwardArithmeticFailure
												 : previous.error());
					}
					++recurrence_steps;
					accumulated = accumulate(value.coeffs_dense()[1], *previous);
					if (!accumulated) {
						return std::unexpected(accumulated.error());
					}
					for (auto index = std::size_t{2}; index < active_count; ++index) {
						auto n = nonnegative_index_interval<Real>(index);
						if (!n) {
							return std::unexpected(n.error());
						}
						auto const k = *n - one;
						auto current = [&]() -> std::expected<Interval, SupNormFailure> {
							if constexpr (basis == Basis::Chebyshev) {
								return (two * *rho * *previous) + previous_previous;
							} else if constexpr (basis == Basis::Hermite) {
								auto const physicists = value.params().hermite_convention() ==
						                            HermiteConvention::Physicists;
								return ((physicists ? two : one) * *rho * *previous) +
						           ((physicists ? two : one) * k * previous_previous);
							} else if constexpr (basis == Basis::Laguerre) {
								auto const alpha =
										Interval::point(value.params().laguerre_alpha());
								auto leading =
										nonnegative_absolute_enclosure((two * k) + one + alpha);
								auto trailing = nonnegative_absolute_enclosure(k + alpha);
								if (!leading || !trailing || n->lower_unchecked() <= Real{}) {
									return std::unexpected(
											!leading    ? leading.error()
											: !trailing ? trailing.error()
																	: SupNormFailure::OutwardArithmeticFailure);
								}
								return (((*leading + *rho) * *previous) +
						            (*trailing * previous_previous)) /
						           *n;
							} else {
								auto const alpha =
										Interval::point(value.params().jacobi_alpha());
								auto const beta = Interval::point(value.params().jacobi_beta());
								auto const two_n_ab = (two * *n) + alpha + beta;
								auto const denominator =
										two * *n * (*n + alpha + beta) * (two_n_ab - two);
								if (denominator.is_empty() ||
						        denominator.lower_unchecked() <= Real{}) {
									return std::unexpected(
											SupNormFailure::OutwardArithmeticFailure);
								}
								auto a = nonnegative_absolute_enclosure(
										((two_n_ab - one) * two_n_ab * (two_n_ab - two)) /
										denominator);
								auto c = nonnegative_absolute_enclosure(
										((two_n_ab - one) * ((alpha * alpha) - (beta * beta))) /
										denominator);
								auto d = nonnegative_absolute_enclosure(
										(two * (*n + alpha - one) * (*n + beta - one) * two_n_ab) /
										denominator);
								if (!a || !c || !d) {
									return std::unexpected(!a   ? a.error()
							                           : !c ? c.error()
							                                : d.error());
								}
								return (((*a * *rho) + *c) * *previous) +
						           (*d * previous_previous);
							}
						}();
						if (!current || current->is_empty() ||
				        !std::isfinite(current->upper_unchecked())) {
							return std::unexpected(
									current ? SupNormFailure::OutwardArithmeticFailure
													: current.error());
						}
						if (recurrence_steps == std::numeric_limits<std::size_t>::max()) {
							return std::unexpected(SupNormFailure::AccountingOverflow);
						}
						++recurrence_steps;
						accumulated = accumulate(
								value.coeffs_dense()[static_cast<Eigen::Index>(index)],
								*current);
						if (!accumulated) {
							return std::unexpected(accumulated.error());
						}
						previous_previous = *previous;
						previous = *current;
					}
					return {};
				}
			},
			polynomial);
	if (!evaluated) {
		return std::unexpected(evaluated.error());
	}
	sum = sum + Interval::point(tail.weighted_upper);
	auto tail_charged = charge_interval_operations(ledger);
	if (!tail_charged) {
		return std::unexpected(tail_charged.error());
	}
	if (sum.is_empty() || !std::isfinite(sum.upper_unchecked())) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	return NativeDiscUpperBound<Real>{sum.upper_unchecked(), coefficient_scans,
	                                  recurrence_steps};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto analytic_monomial_norm(std::complex<Real> coefficient,
                                          int exponent,
                                          std::complex<Real> center,
                                          Real radius,
                                          DiscNormWorkLedger* ledger)
		-> std::expected<quest_qsvt::intervals::interval<Real>, SupNormFailure> {
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(SupNormFailure::DirectedRoundingFailure);
	}
	auto coefficient_magnitude =
			finite_complex_magnitude_enclosure(coefficient, ledger);
	if (!coefficient_magnitude) {
		return std::unexpected(coefficient_magnitude.error());
	}
	using Interval = quest_qsvt::intervals::interval<Real>;
	if (exponent > 0) {
		auto center_magnitude = finite_complex_magnitude_enclosure(center, ledger);
		if (!center_magnitude) {
			return std::unexpected(center_magnitude.error());
		}
		auto radius_enclosure = *center_magnitude + Interval::point(radius);
		auto radius_charged = charge_interval_operations(ledger);
		if (!radius_charged) {
			return std::unexpected(radius_charged.error());
		}
		auto power = interval_power_nonnegative(
				radius_enclosure, static_cast<std::uint64_t>(exponent), ledger);
		if (!power) {
			return std::unexpected(power.error());
		}
		auto result = *coefficient_magnitude * *power;
		if (result.is_empty() || !std::isfinite(result.upper_unchecked())) {
			return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
		}
		auto result_charged = charge_interval_operations(ledger);
		if (!result_charged) {
			return std::unexpected(result_charged.error());
		}
		return result;
	}
	auto radius_enclosure =
			positive_distance_from_origin_to_disc_enclosure(center, radius, ledger);
	if (!radius_enclosure) {
		return std::unexpected(radius_enclosure.error());
	}
	auto power = interval_power_nonnegative(
			*radius_enclosure,
			static_cast<std::uint64_t>(-static_cast<std::int64_t>(exponent)), ledger);
	if (!power) {
		return std::unexpected(power.error());
	}
	auto result = *coefficient_magnitude / *power;
	if (result.is_empty() || !std::isfinite(result.upper_unchecked())) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	auto result_charged = charge_interval_operations(ledger);
	if (!result_charged) {
		return std::unexpected(result_charged.error());
	}
	return result;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto rectangle_display_point(
		ComplexRectangle<Real> const& rectangle) -> std::complex<Real> {
	return {std::midpoint(rectangle.real().lower_unchecked(),
	                      rectangle.real().upper_unchecked()),
	        std::midpoint(rectangle.imaginary().lower_unchecked(),
	                      rectangle.imaginary().upper_unchecked())};
}

/** Deterministic source-private launcher for independent indexed work. */
class IndexedTaskScheduler final {
 public:
	[[nodiscard]] static constexpr auto openmp_enabled() noexcept -> bool {
#ifdef _OPENMP
		return true;
#else
		return false;
#endif
	}

	template <typename Function>
		requires std::is_nothrow_invocable_v<Function&, std::size_t>
	static auto run(std::size_t count, Function& function) noexcept -> void {
#ifdef _OPENMP
		if (count > 1) {
			if (omp_in_parallel() != 0) {
#pragma omp taskgroup
				{
					for (auto index = std::size_t{}; index < count; ++index) {
#pragma omp task default(none) firstprivate(index) shared(function)
						{
							function(index);
						}
					}
				}
				return;
			}
#pragma omp parallel default(none) shared(count, function)
			{
#pragma omp single
				{
#pragma omp taskgroup
					{
						for (auto index = std::size_t{}; index < count; ++index) {
#pragma omp task default(none) firstprivate(index) shared(function)
							{
								function(index);
							}
						}
					}
				}
			}
			return;
		}
#endif
		for (auto index = std::size_t{}; index < count; ++index) {
			function(index);
		}
	}

	IndexedTaskScheduler() = delete;
};

/** Exact flattened result owner for a deterministic indexed task batch. */
template <typename Value, typename Error>
class IndexedTaskResultBatch final {
 public:
	using result_type = std::expected<Value, Error>;
	using storage_type = spectral::implementation::ExactBuffer<result_type>;

	IndexedTaskResultBatch(IndexedTaskResultBatch const&) = delete;
	auto operator=(IndexedTaskResultBatch const&)
			-> IndexedTaskResultBatch& = delete;
	IndexedTaskResultBatch(IndexedTaskResultBatch&&) noexcept = default;
	auto operator=(IndexedTaskResultBatch&&) noexcept
			-> IndexedTaskResultBatch& = default;

	template <typename Function>
		requires std::is_nothrow_invocable_r_v<result_type,
	                                         Function&,
	                                         std::size_t> &&
	           std::is_nothrow_move_constructible_v<result_type>
	[[nodiscard]] static auto run(std::size_t count, Function& function)
			-> std::expected<IndexedTaskResultBatch, spectral::Failure> {
		if (count == 0) {
			return std::unexpected(spectral::Failure::InvalidSupport);
		}
		auto slots = storage_type::create(count);
		if (!slots) {
			return std::unexpected(slots.error());
		}
		auto& storage = *slots;
		auto evaluate = [&](std::size_t index) noexcept {
			storage.construct_at_index_unchecked(index, function(index));
		};
		IndexedTaskScheduler::run(count, evaluate);
		storage.assume_fully_constructed_unchecked();
		return IndexedTaskResultBatch{std::move(storage)};
	}

	[[nodiscard]] auto first_failure() const noexcept -> std::optional<Error> {
		for (auto const& slot : slots_) {
			if (!slot) {
				return slot.error();
			}
		}
		return std::nullopt;
	}
	[[nodiscard]] auto results() noexcept -> std::span<result_type> {
		return slots_.span();
	}
	[[nodiscard]] auto results() const noexcept -> std::span<result_type const> {
		return slots_.span();
	}

 private:
	explicit IndexedTaskResultBatch(storage_type slots)
			: slots_{std::move(slots)} {}
	storage_type slots_;
};

namespace adaptive_engine {

[[nodiscard]] inline auto map_failure(adaptive::Failure failure)
		-> SupNormFailure {
	switch (failure) {
		case adaptive::Failure::InvalidGridSize:
		case adaptive::Failure::InvalidSupport:
			return SupNormFailure::InvalidSupport;
		case adaptive::Failure::DirectedRoundingFailure:
			return SupNormFailure::DirectedRoundingFailure;
		case adaptive::Failure::OutwardArithmeticFailure:
			return SupNormFailure::OutwardArithmeticFailure;
		case adaptive::Failure::ResourceOverflow:
			return SupNormFailure::AccountingOverflow;
		case adaptive::Failure::AllocationFailure:
			return SupNormFailure::AllocationFailure;
		case adaptive::Failure::PrecisionStall:
			return SupNormFailure::InvalidEnclosure;
	}
	return SupNormFailure::InvalidEnclosure;
}

[[nodiscard]] inline auto map_failure(spectral::Failure failure)
		-> SupNormFailure {
	switch (failure) {
		case spectral::Failure::InvalidGridSize:
		case spectral::Failure::InvalidSupport:
			return SupNormFailure::InvalidSupport;
		case spectral::Failure::NonFiniteCoefficient:
			return SupNormFailure::NonFiniteCoefficient;
		case spectral::Failure::DirectedRoundingFailure:
			return SupNormFailure::DirectedRoundingFailure;
		case spectral::Failure::OutwardArithmeticFailure:
			return SupNormFailure::OutwardArithmeticFailure;
		case spectral::Failure::ResourceOverflow:
			return SupNormFailure::AccountingOverflow;
		case spectral::Failure::AllocationFailure:
			return SupNormFailure::AllocationFailure;
		case spectral::Failure::MemoryLimit:
		case spectral::Failure::GridLimit:
		case spectral::Failure::WorkLimit:
			return SupNormFailure::InvalidEnclosure;
	}
	return SupNormFailure::InvalidEnclosure;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto arc_has_higher_priority(
		adaptive::Arc<Real> const& left,
		adaptive::Arc<Real> const& right) noexcept -> bool {
	auto const left_upper = left.upper.upper_unchecked();
	auto const right_upper = right.upper.upper_unchecked();
	return left_upper > right_upper ||
	       (left_upper == right_upper &&
	        left.cell.lineage() < right.cell.lineage());
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
class PendingIndexedGrowth;

template <quest_qsvt::intervals::production_interval_endpoint Real>
class IndexedCover final {
 public:
	using ArcBuffer = spectral::implementation::ExactBuffer<adaptive::Arc<Real>>;
	using IdBuffer = spectral::implementation::ExactBuffer<std::size_t>;

	IndexedCover(IndexedCover const&) = delete;
	auto operator=(IndexedCover const&) -> IndexedCover& = delete;
	IndexedCover(IndexedCover&&) noexcept = default;
	auto operator=(IndexedCover&&) noexcept -> IndexedCover& = default;

	[[nodiscard]] static auto create(ArcBuffer arcs, IdBuffer heap_order)
			-> std::expected<IndexedCover, SupNormFailure> {
		auto const size = arcs.size();
		if (size == 0 || heap_order.size() != size || arcs.capacity() != size ||
		    heap_order.capacity() != size) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}

		// Use the backlink field as allocation-free scratch while proving that
		// the supplied IDs are a permutation. No ID is dereferenced before its
		// range check, which keeps malformed source-private states fail-closed.
		for (auto& arc : arcs) {
			arc.heap_position = size;
		}
		for (auto position = std::size_t{}; position < size; ++position) {
			auto const id = heap_order[position];
			if (id >= size || arcs[id].heap_position != size) {
				return std::unexpected(SupNormFailure::InvalidEnclosure);
			}
			arcs[id].heap_position = position;
		}

		auto result = IndexedCover{std::move(arcs), std::move(heap_order)};
		result.build_heap();
		if (!result.valid_heap()) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		return result;
	}

	[[nodiscard]] auto arcs() const noexcept
			-> std::span<adaptive::Arc<Real> const> {
		return arcs_.span();
	}
	[[nodiscard]] auto heap_order() const noexcept
			-> std::span<std::size_t const> {
		return heap_order_.span();
	}
	[[nodiscard]] auto size() const noexcept -> std::size_t {
		return arcs_.size();
	}
	[[nodiscard]] auto arc_capacity() const noexcept -> std::size_t {
		return arcs_.capacity();
	}
	[[nodiscard]] auto heap_capacity() const noexcept -> std::size_t {
		return heap_order_.capacity();
	}
	[[nodiscard]] auto empty() const noexcept -> bool {
		return heap_order_.empty();
	}
	[[nodiscard]] auto top_id() const noexcept -> std::size_t {
		return heap_order_.front();
	}

	[[nodiscard]] auto valid_direct_batch(
			std::span<std::size_t const> parent_ids,
			std::span<adaptive::PendingChild<Real> const> staged,
			adaptive::AdaptiveLedgerSnapshot const& retained,
			adaptive::AdaptiveLedgerSnapshot const& committed) const noexcept
			-> bool {
		return valid_direct_batch_impl(parent_ids, staged, retained, committed);
	}

	[[nodiscard]] auto valid_direct_batch(
			std::span<std::size_t const> parent_ids,
			std::span<adaptive::DirectTaskResult<Real> const> staged,
			adaptive::AdaptiveLedgerSnapshot const& retained,
			adaptive::AdaptiveLedgerSnapshot const& committed) const noexcept
			-> bool {
		if (std::ranges::any_of(staged, [](auto const& slot) { return !slot; })) {
			return false;
		}
		return valid_direct_batch_impl(parent_ids, staged, retained, committed);
	}

 private:
	template <typename Slot>
	[[nodiscard]] auto valid_direct_batch_impl(
			std::span<std::size_t const> parent_ids,
			std::span<Slot const> staged,
			adaptive::AdaptiveLedgerSnapshot const& retained,
			adaptive::AdaptiveLedgerSnapshot const& committed) const noexcept
			-> bool {
		auto const pending =
				[](Slot const& slot) -> adaptive::PendingChild<Real> const& {
			if constexpr (std::same_as<Slot, adaptive::PendingChild<Real>>) {
				return slot;
			} else {
				return slot.value();
			}
		};
		auto const parent_count = parent_ids.size();
		if (parent_count == 0 || parent_count > size() ||
		    parent_count > std::numeric_limits<std::size_t>::max() / 2 ||
		    parent_count > std::numeric_limits<std::size_t>::max() - size() ||
		    staged.size() != 2 * parent_count ||
		    retained.current_live_arcs != size() ||
		    retained.work.current_live_arcs != size() ||
		    retained.arc_pool_capacity != arc_capacity() ||
		    retained.heap_capacity != heap_capacity() ||
		    committed.current_live_arcs != size() + parent_count ||
		    committed.work.current_live_arcs != committed.current_live_arcs ||
		    committed.arc_pool_capacity != committed.heap_capacity ||
		    committed.arc_pool_capacity < committed.current_live_arcs ||
		    parent_count > (std::numeric_limits<std::size_t>::max() -
		                    retained.work.arcs_constructed) /
		                       2) {
			return false;
		}

		for (auto ordinal = std::size_t{}; ordinal < parent_count; ++ordinal) {
			auto const id = parent_ids[ordinal];
			if (id >= size()) {
				return false;
			}
			auto const position = arcs_[id].heap_position;
			if (position >= heap_order_.size() || heap_order_[position] != id) {
				return false;
			}
			if (ordinal != 0 && !higher_priority_id(parent_ids[ordinal - 1], id)) {
				return false;
			}

			auto const& left = pending(staged[2 * ordinal]);
			auto const& right = pending(staged[(2 * ordinal) + 1]);
			if (left.parent_id != id || right.parent_id != id || left.ordinal != 0 ||
			    right.ordinal != 1) {
				return false;
			}
			auto const lineage = retained.work.arcs_constructed + (2 * ordinal);
			if (!std::in_range<std::uint64_t>(lineage) ||
			    !std::in_range<std::uint64_t>(lineage + 1)) {
				return false;
			}
			auto expected = adaptive::split_dyadic_cell(
					arcs_[id].cell, std::array<std::uint64_t, 2>{
															static_cast<std::uint64_t>(lineage),
															static_cast<std::uint64_t>(lineage + 1)});
			if (!expected || left.arc.cell != (*expected)[0] ||
			    right.arc.cell != (*expected)[1]) {
				return false;
			}
		}
		return true;
	}

 public:
	[[nodiscard]] auto higher_priority_id(std::size_t left,
	                                      std::size_t right) const noexcept
			-> bool {
		if (arc_has_higher_priority(arcs_[left], arcs_[right])) {
			return true;
		}
		if (arc_has_higher_priority(arcs_[right], arcs_[left])) {
			return false;
		}
		return left < right;
	}

	[[nodiscard]] auto prepare_growth(std::size_t arc_capacity,
	                                  std::size_t heap_capacity) const
			-> std::expected<PendingIndexedGrowth<Real>, SupNormFailure>;

 private:
	IndexedCover(ArcBuffer arcs, IdBuffer heap_order)
			: arcs_{std::move(arcs)}, heap_order_{std::move(heap_order)} {}

	[[nodiscard]] auto valid_heap() const noexcept -> bool {
		if (arcs_.size() == 0 || heap_order_.size() != arcs_.size()) {
			return false;
		}
		for (auto position = std::size_t{}; position < heap_order_.size();
		     ++position) {
			auto const id = heap_order_[position];
			if (id >= arcs_.size() || arcs_[id].heap_position != position) {
				return false;
			}
			if (position != 0) {
				auto const parent = (position - 1) / 2;
				if (higher_priority_id(id, heap_order_[parent])) {
					return false;
				}
			}
		}
		return true;
	}

	auto refresh_positions() noexcept -> void {
		for (auto position = std::size_t{}; position < heap_order_.size();
		     ++position) {
			arcs_[heap_order_[position]].heap_position = position;
		}
	}

	auto build_heap() noexcept -> void {
		auto lower_priority = [&](std::size_t left, std::size_t right) {
			return higher_priority_id(right, left);
		};
		std::ranges::make_heap(heap_order_, lower_priority);
		refresh_positions();
	}

	auto sift_up(std::size_t position) noexcept -> void {
		while (position != 0) {
			auto const parent = (position - 1) / 2;
			auto const child_id = heap_order_[position];
			auto const parent_id = heap_order_[parent];
			if (!higher_priority_id(child_id, parent_id)) {
				break;
			}
			std::swap(heap_order_[position], heap_order_[parent]);
			arcs_[child_id].heap_position = parent;
			arcs_[parent_id].heap_position = position;
			position = parent;
		}
	}

	auto sift_down(std::size_t position) noexcept -> void {
		for (;;) {
			auto const left = (2 * position) + 1;
			if (left >= heap_order_.size()) {
				break;
			}
			auto const right = left + 1;
			auto best = left;
			if (right < heap_order_.size() &&
			    higher_priority_id(heap_order_[right], heap_order_[left])) {
				best = right;
			}
			if (!higher_priority_id(heap_order_[best], heap_order_[position])) {
				break;
			}
			auto const best_id = heap_order_[best];
			auto const current_id = heap_order_[position];
			std::swap(heap_order_[best], heap_order_[position]);
			arcs_[best_id].heap_position = position;
			arcs_[current_id].heap_position = best;
			position = best;
		}
	}

	auto erase_id(std::size_t id) noexcept -> void {
		auto const position = arcs_[id].heap_position;
		auto const moved = heap_order_.back();
		heap_order_[position] = moved;
		heap_order_.pop_back();
		if (position < heap_order_.size()) {
			arcs_[moved].heap_position = position;
			if (position != 0 &&
			    higher_priority_id(moved, heap_order_[(position - 1) / 2])) {
				sift_up(position);
			} else {
				sift_down(position);
			}
		}
	}

	auto insert_id(std::size_t id) noexcept -> void {
		arcs_[id].heap_position = heap_order_.size();
		heap_order_.emplace_back_unchecked(id);
		sift_up(heap_order_.size() - 1);
	}

	ArcBuffer arcs_;
	IdBuffer heap_order_;

	friend class CoverCommitter;
	friend class PendingIndexedGrowth<Real>;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
class PendingIndexedGrowth final {
 public:
	PendingIndexedGrowth(PendingIndexedGrowth const&) = delete;
	auto operator=(PendingIndexedGrowth const&) -> PendingIndexedGrowth& = delete;
	PendingIndexedGrowth(PendingIndexedGrowth&&) noexcept = default;
	auto operator=(PendingIndexedGrowth&&) noexcept
			-> PendingIndexedGrowth& = default;

 private:
	PendingIndexedGrowth(IndexedCover<Real> const* source,
	                     adaptive::Arc<Real> const* source_arcs,
	                     std::size_t const* source_heap,
	                     std::size_t source_size,
	                     typename IndexedCover<Real>::ArcBuffer arcs,
	                     typename IndexedCover<Real>::IdBuffer heap_order)
			: source_{source},
				source_arcs_{source_arcs},
				source_heap_{source_heap},
				source_size_{source_size},
				arcs_{std::move(arcs)},
				heap_order_{std::move(heap_order)} {}

	IndexedCover<Real> const* source_{};
	adaptive::Arc<Real> const* source_arcs_{};
	std::size_t const* source_heap_{};
	std::size_t source_size_{};
	typename IndexedCover<Real>::ArcBuffer arcs_;
	typename IndexedCover<Real>::IdBuffer heap_order_;

	friend class IndexedCover<Real>;
	friend class CoverCommitter;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
auto IndexedCover<Real>::prepare_growth(std::size_t arc_capacity,
                                        std::size_t heap_capacity) const
		-> std::expected<PendingIndexedGrowth<Real>, SupNormFailure> {
	if (arc_capacity < size() || heap_capacity < size()) {
		return std::unexpected(SupNormFailure::InvalidEnclosure);
	}
	auto copied_arcs = ArcBuffer::copy_with_capacity(this->arcs(), arc_capacity);
	auto copied_heap =
			IdBuffer::copy_with_capacity(this->heap_order(), heap_capacity);
	if (!copied_arcs || !copied_heap) {
		return std::unexpected(
				map_failure(!copied_arcs ? copied_arcs.error() : copied_heap.error()));
	}
	return PendingIndexedGrowth<Real>{
			this,   this->arcs().data(),     this->heap_order().data(),
			size(), std::move(*copied_arcs), std::move(*copied_heap)};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
class Cover final {
 public:
	using Interval = quest_qsvt::intervals::interval<Real>;
	using Rectangle = ComplexRectangle<Real>;
	using ArcBuffer = typename IndexedCover<Real>::ArcBuffer;
	using IdBuffer = typename IndexedCover<Real>::IdBuffer;
	using CoefficientBuffer = spectral::implementation::ExactBuffer<Rectangle>;

	Cover(Cover const&) = delete;
	auto operator=(Cover const&) -> Cover& = delete;
	Cover(Cover&&) noexcept = default;
	auto operator=(Cover&&) noexcept -> Cover& = default;

	[[nodiscard]] static auto create(
			CoefficientBuffer prepared_coefficients,
			ArcBuffer arcs,
			IdBuffer heap_order,
			adaptive::Arc<Real> historical_best,
			Real lower_bound,
			Real local_upper_bound,
			std::optional<Interval> bernstein_upper,
			adaptive::UpperEvidenceSource max_upper_source,
			std::size_t competitive_parent_count)
			-> std::expected<Cover, SupNormFailure> {
		auto indexed =
				IndexedCover<Real>::create(std::move(arcs), std::move(heap_order));
		if (!indexed) {
			return std::unexpected(indexed.error());
		}
		return Cover{std::move(prepared_coefficients),
		             std::move(*indexed),
		             std::move(historical_best),
		             lower_bound,
		             local_upper_bound,
		             std::move(bernstein_upper),
		             max_upper_source,
		             competitive_parent_count};
	}

	[[nodiscard]] auto arcs() const noexcept
			-> std::span<adaptive::Arc<Real> const> {
		return indexed_.arcs();
	}
	[[nodiscard]] auto heap_order() const noexcept
			-> std::span<std::size_t const> {
		return indexed_.heap_order();
	}
	[[nodiscard]] auto arc_capacity() const noexcept -> std::size_t {
		return indexed_.arc_capacity();
	}
	[[nodiscard]] auto heap_capacity() const noexcept -> std::size_t {
		return indexed_.heap_capacity();
	}
	[[nodiscard]] auto prepared_coefficients() const noexcept
			-> std::span<Rectangle const> {
		return prepared_coefficients_.span();
	}
	[[nodiscard]] auto higher_priority_id(std::size_t left,
	                                      std::size_t right) const noexcept
			-> bool {
		return indexed_.higher_priority_id(left, right);
	}
	[[nodiscard]] auto prepare_growth(std::size_t arc_capacity,
	                                  std::size_t heap_capacity) const
			-> std::expected<PendingIndexedGrowth<Real>, SupNormFailure> {
		return indexed_.prepare_growth(arc_capacity, heap_capacity);
	}
	[[nodiscard]] auto empty() const noexcept -> bool { return indexed_.empty(); }

	adaptive::Arc<Real> historical_best;
	Real lower_bound{};
	Real local_upper_bound{};
	std::optional<Interval> bernstein_upper;
	adaptive::UpperEvidenceSource max_upper_source{
			adaptive::UpperEvidenceSource::Taylor};
	std::size_t competitive_parent_count{};

 private:
	Cover(CoefficientBuffer prepared_coefficients,
	      IndexedCover<Real> indexed,
	      adaptive::Arc<Real> initial_historical_best,
	      Real initial_lower_bound,
	      Real initial_local_upper_bound,
	      std::optional<Interval> initial_bernstein_upper,
	      adaptive::UpperEvidenceSource initial_max_upper_source,
	      std::size_t initial_competitive_parent_count)
			: historical_best{std::move(initial_historical_best)},
				lower_bound{initial_lower_bound},
				local_upper_bound{initial_local_upper_bound},
				bernstein_upper{std::move(initial_bernstein_upper)},
				max_upper_source{initial_max_upper_source},
				competitive_parent_count{initial_competitive_parent_count},
				prepared_coefficients_{std::move(prepared_coefficients)},
				indexed_{std::move(indexed)} {}

	CoefficientBuffer prepared_coefficients_;
	IndexedCover<Real> indexed_;

	friend class CoverCommitter;
};

/**
 * Source-private authority issued only after a complete cover mutation.
 *
 * The installed report builder remains sealed.  This additional boundary keeps
 * committed adaptive certificates from being fabricated from ledger snapshots
 * alone inside the numerical implementation: the live cover, indexed heap, and
 * committed storage topology must already agree with the prospective ledger.
 */
class CoverCommitter final {
 public:
	template <quest_qsvt::intervals::production_interval_endpoint Real>
	[[nodiscard]] static auto direct_batch(
			Cover<Real>& cover,
			std::span<std::size_t const> parent_ids,
			std::span<adaptive::PendingChild<Real>> staged,
			std::optional<PendingIndexedGrowth<Real>>& pending_growth,
			adaptive::AdaptiveLedgerSnapshot retained,
			adaptive::AdaptiveLedgerSnapshot committed) noexcept
			-> std::expected<adaptive::AdaptiveEvidenceCertificate, SupNormFailure> {
		return direct_batch_impl(cover, parent_ids, staged, pending_growth,
		                         retained, committed);
	}

	template <quest_qsvt::intervals::production_interval_endpoint Real>
	[[nodiscard]] static auto direct_batch(
			Cover<Real>& cover,
			std::span<std::size_t const> parent_ids,
			std::span<adaptive::DirectTaskResult<Real>> staged,
			std::optional<PendingIndexedGrowth<Real>>& pending_growth,
			adaptive::AdaptiveLedgerSnapshot retained,
			adaptive::AdaptiveLedgerSnapshot committed) noexcept
			-> std::expected<adaptive::AdaptiveEvidenceCertificate, SupNormFailure> {
		return direct_batch_impl(cover, parent_ids, staged, pending_growth,
		                         retained, committed);
	}

 private:
	template <quest_qsvt::intervals::production_interval_endpoint Real,
	          typename Slot>
	[[nodiscard]] static auto direct_batch_impl(
			Cover<Real>& cover,
			std::span<std::size_t const> parent_ids,
			std::span<Slot> staged,
			std::optional<PendingIndexedGrowth<Real>>& pending_growth,
			adaptive::AdaptiveLedgerSnapshot retained,
			adaptive::AdaptiveLedgerSnapshot committed) noexcept
			-> std::expected<adaptive::AdaptiveEvidenceCertificate, SupNormFailure> {
		static_assert(std::is_nothrow_move_assignable_v<adaptive::Arc<Real>>);
		static_assert(std::is_nothrow_copy_assignable_v<adaptive::Arc<Real>>);
		auto const pending = [](Slot& slot) -> adaptive::PendingChild<Real>& {
			if constexpr (std::same_as<Slot, adaptive::PendingChild<Real>>) {
				return slot;
			} else {
				return slot.value();
			}
		};
		auto const parent_count = parent_ids.size();
		if (!cover.indexed_.valid_direct_batch(parent_ids, staged, retained,
		                                       committed)) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		if (pending_growth) {
			if (pending_growth->source_ != &cover.indexed_ ||
			    pending_growth->source_arcs_ != cover.indexed_.arcs().data() ||
			    pending_growth->source_heap_ != cover.indexed_.heap_order().data() ||
			    pending_growth->source_size_ != cover.indexed_.size() ||
			    pending_growth->arcs_.size() != cover.indexed_.size() ||
			    pending_growth->heap_order_.size() != cover.indexed_.size() ||
			    pending_growth->arcs_.capacity() != committed.arc_pool_capacity ||
			    pending_growth->heap_order_.capacity() != committed.heap_capacity) {
				return std::unexpected(SupNormFailure::InvalidEnclosure);
			}
			cover.indexed_.arcs_.swap(pending_growth->arcs_);
			cover.indexed_.heap_order_.swap(pending_growth->heap_order_);
		} else if (cover.indexed_.arc_capacity() != committed.arc_pool_capacity ||
		           cover.indexed_.heap_capacity() != committed.heap_capacity ||
		           cover.indexed_.arc_capacity() < committed.current_live_arcs ||
		           cover.indexed_.heap_capacity() < committed.current_live_arcs) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		for (auto parent_id : parent_ids) {
			cover.indexed_.erase_id(parent_id);
		}
		for (auto parent_ordinal = std::size_t{}; parent_ordinal < parent_count;
		     ++parent_ordinal) {
			auto const parent_id = parent_ids[parent_ordinal];
			auto& left = pending(staged[2 * parent_ordinal]).arc;
			auto& right = pending(staged[(2 * parent_ordinal) + 1]).arc;
			if (left.sample_lower > cover.historical_best.sample_lower) {
				cover.historical_best = left;
			}
			if (right.sample_lower > cover.historical_best.sample_lower) {
				cover.historical_best = right;
			}
			cover.indexed_.arcs_[parent_id] = std::move(left);
			auto const right_id = cover.indexed_.arcs_.size();
			cover.indexed_.arcs_.emplace_back_unchecked(std::move(right));
			cover.indexed_.insert_id(parent_id);
			cover.indexed_.insert_id(right_id);
		}
		cover.lower_bound = cover.historical_best.sample_lower;
		return adaptive::AdaptiveEvidenceCertificate::committed_transition(
				adaptive::AdaptiveTransitionAction::DirectBatch, retained, committed);
	}

 public:
	template <quest_qsvt::intervals::production_interval_endpoint Real>
	[[nodiscard]] static auto uniform_rebuild(
			Cover<Real>& cover,
			Cover<Real>&& replacement,
			adaptive::AdaptiveLedgerSnapshot retained,
			adaptive::AdaptiveLedgerSnapshot committed) noexcept
			-> std::expected<adaptive::AdaptiveEvidenceCertificate, SupNormFailure> {
		static_assert(std::is_nothrow_move_assignable_v<Cover<Real>>);
		if (cover.indexed_.size() != retained.current_live_arcs ||
		    cover.indexed_.size() != retained.work.current_live_arcs ||
		    cover.indexed_.arc_capacity() != retained.arc_pool_capacity ||
		    cover.indexed_.heap_capacity() != retained.heap_capacity ||
		    replacement.indexed_.empty() ||
		    replacement.indexed_.size() != committed.current_live_arcs ||
		    replacement.indexed_.arc_capacity() != committed.arc_pool_capacity ||
		    replacement.indexed_.heap_capacity() != committed.heap_capacity ||
		    committed.work.current_live_arcs != committed.current_live_arcs) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		cover = std::move(replacement);
		return adaptive::AdaptiveEvidenceCertificate::committed_transition(
				adaptive::AdaptiveTransitionAction::UniformRebuild, retained,
				committed);
	}

	CoverCommitter() = delete;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto collect_competitive_heap_ids(
		Cover<Real> const& cover,
		Real threshold,
		std::size_t heap_position,
		spectral::implementation::ExactBuffer<std::size_t>& result)
		-> std::expected<void, SupNormFailure> {
	if (heap_position >= cover.heap_order().size()) {
		return {};
	}
	auto const arc_id = cover.heap_order()[heap_position];
	if (cover.arcs()[arc_id].upper.upper_unchecked() < threshold) {
		return {};
	}
	auto inserted = result.emplace_back(arc_id);
	if (!inserted) {
		return std::unexpected(map_failure(inserted.error()));
	}
	if (heap_position <= (cover.heap_order().size() - 1) / 2) {
		auto const left = (2 * heap_position) + 1;
		auto visited = collect_competitive_heap_ids(cover, threshold, left, result);
		if (!visited) {
			return visited;
		}
		if (left < cover.heap_order().size() - 1) {
			visited =
					collect_competitive_heap_ids(cover, threshold, left + 1, result);
			if (!visited) {
				return visited;
			}
		}
	}
	return {};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto count_competitive_heap_ids(Cover<Real> const& cover,
                                              Real threshold,
                                              std::size_t heap_position)
		-> std::size_t {
	if (heap_position >= cover.heap_order().size()) {
		return 0;
	}
	auto const arc_id = cover.heap_order()[heap_position];
	if (cover.arcs()[arc_id].upper.upper_unchecked() < threshold) {
		return 0;
	}
	auto count = std::size_t{1};
	if (heap_position <= (cover.heap_order().size() - 1) / 2) {
		auto const left = (2 * heap_position) + 1;
		count += count_competitive_heap_ids(cover, threshold, left);
		if (left < cover.heap_order().size() - 1) {
			count += count_competitive_heap_ids(cover, threshold, left + 1);
		}
	}
	return count;
}

[[nodiscard]] constexpr auto merged_upper_source(
		adaptive::UpperEvidenceSource left,
		adaptive::UpperEvidenceSource right) -> adaptive::UpperEvidenceSource;

template <quest_qsvt::intervals::production_interval_endpoint Real>
auto fold_tied_upper_sources(Cover<Real> const& cover,
                             Real upper,
                             std::size_t heap_position,
                             adaptive::UpperEvidenceSource& source) -> void {
	if (heap_position >= cover.heap_order().size()) {
		return;
	}
	auto const arc_id = cover.heap_order()[heap_position];
	if (cover.arcs()[arc_id].upper.upper_unchecked() < upper) {
		return;
	}
	source = merged_upper_source(source, cover.arcs()[arc_id].upper_source);
	if (heap_position <= (cover.heap_order().size() - 1) / 2) {
		auto const left = (2 * heap_position) + 1;
		fold_tied_upper_sources(cover, upper, left, source);
		if (left < cover.heap_order().size() - 1) {
			fold_tied_upper_sources(cover, upper, left + 1, source);
		}
	}
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto preflight_competitive_splits(Cover<Real> const& cover,
                                                Real threshold,
                                                std::size_t heap_position,
                                                std::size_t& count)
		-> std::expected<void, adaptive::Failure> {
	if (heap_position >= cover.heap_order().size()) {
		return {};
	}
	auto const arc_id = cover.heap_order()[heap_position];
	if (cover.arcs()[arc_id].upper.upper_unchecked() < threshold) {
		return {};
	}
	auto split = adaptive::split_dyadic_cell(cover.arcs()[arc_id].cell,
	                                         std::array<std::uint64_t, 2>{0, 1});
	if (!split) {
		return std::unexpected(split.error());
	}
	++count;
	if (heap_position <= (cover.heap_order().size() - 1) / 2) {
		auto const left = (2 * heap_position) + 1;
		auto checked = preflight_competitive_splits(cover, threshold, left, count);
		if (!checked) {
			return checked;
		}
		if (left < cover.heap_order().size() - 1) {
			checked = preflight_competitive_splits(cover, threshold, left + 1, count);
			if (!checked) {
				return checked;
			}
		}
	}
	return {};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
auto cap_arc_with_bernstein(
		adaptive::Arc<Real>& arc,
		std::optional<quest_qsvt::intervals::interval<Real>> const& bernstein)
		-> void {
	if (!bernstein) {
		arc.upper_source = adaptive::UpperEvidenceSource::Taylor;
		return;
	}
	auto const taylor_upper = arc.upper.upper_unchecked();
	auto const bernstein_upper = bernstein->upper_unchecked();
	if (bernstein_upper < taylor_upper) {
		arc.upper = *bernstein;
		arc.upper_source = adaptive::UpperEvidenceSource::Bernstein;
	} else if (bernstein_upper == taylor_upper) {
		arc.upper_source = adaptive::UpperEvidenceSource::TaylorBernsteinTie;
	} else {
		arc.upper_source = adaptive::UpperEvidenceSource::Taylor;
	}
}

[[nodiscard]] constexpr auto merged_upper_source(
		adaptive::UpperEvidenceSource left,
		adaptive::UpperEvidenceSource right) -> adaptive::UpperEvidenceSource {
	return left == right ? left
	                     : adaptive::UpperEvidenceSource::TaylorBernsteinTie;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto evaluate_at_dyadic(
		std::span<ComplexRectangle<Real> const> coefficients,
		std::int64_t first_exponent,
		adaptive::DyadicCell const& cell)
		-> std::expected<std::pair<ComplexRectangle<Real>, ComplexRectangle<Real>>,
                     adaptive::Failure> {
	using Rectangle = ComplexRectangle<Real>;
	if (coefficients.empty() || first_exponent < 0) {
		return std::unexpected(adaptive::Failure::InvalidSupport);
	}
	auto root = spectral::dyadic_root_of_unity<Real>(cell.center_numerator(),
	                                                 cell.denominator_power());
	if (!root) {
		return std::unexpected(adaptive::implementation::map_failure(root.error()));
	}
	return adaptive::implementation::with_upward_rounding<Real>(
			[&]()
					-> std::expected<std::pair<Rectangle, Rectangle>, adaptive::Failure> {
				auto reverse = coefficients.size() - 1;
				auto coefficient = coefficients[reverse];
				auto value = coefficient;
				auto exponent = first_exponent + static_cast<std::int64_t>(reverse);
				auto exponent_interval =
						spectral::implementation::integer_interval<Real>(exponent);
				auto derivative =
						Rectangle{-(exponent_interval * coefficient.imaginary()),
		                  exponent_interval * coefficient.real()};
				while (reverse != 0) {
					--reverse;
					value = spectral::implementation::multiply(value, *root);
					derivative = spectral::implementation::multiply(derivative, *root);
					coefficient = coefficients[reverse];
					value = spectral::implementation::add(value, coefficient);
					exponent = first_exponent + static_cast<std::int64_t>(reverse);
					exponent_interval =
							spectral::implementation::integer_interval<Real>(exponent);
					auto const derivative_coefficient =
							Rectangle{-(exponent_interval * coefficient.imaginary()),
			                  exponent_interval * coefficient.real()};
					derivative =
							spectral::implementation::add(derivative, derivative_coefficient);
					if (!spectral::implementation::finite(value) ||
			        !spectral::implementation::finite(derivative)) {
						return std::unexpected(adaptive::Failure::OutwardArithmeticFailure);
					}
				}
				if (first_exponent != 0) {
					auto remaining_exponent = static_cast<std::uint64_t>(first_exponent);
					auto power = spectral::implementation::rectangle_point(
							std::complex<Real>{Real{1}, Real{}});
					auto base = *root;
					while (remaining_exponent != 0) {
						if ((remaining_exponent & 1U) != 0U) {
							power = spectral::implementation::multiply(power, base);
						}
						remaining_exponent >>= 1U;
						if (remaining_exponent != 0) {
							base = spectral::implementation::multiply(base, base);
						}
						if (!spectral::implementation::finite(power) ||
				        !spectral::implementation::finite(base)) {
							return std::unexpected(
									adaptive::Failure::OutwardArithmeticFailure);
						}
					}
					value = spectral::implementation::multiply(value, power);
					derivative = spectral::implementation::multiply(derivative, power);
				}
				return std::pair{value, derivative};
			});
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto make_arc(adaptive::DyadicCell cell,
                            ComplexRectangle<Real> value,
                            ComplexRectangle<Real> derivative,
                            quest_qsvt::intervals::interval<Real> const& b2,
                            quest_qsvt::intervals::interval<Real> const& pi,
                            Real discarded_tail_upper)
		-> std::expected<adaptive::Arc<Real>, adaptive::Failure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	return adaptive::implementation::with_upward_rounding<Real>(
			[&]() -> std::expected<adaptive::Arc<Real>, adaptive::Failure> {
				if (cell.denominator_power() >= 63) {
					return std::unexpected(adaptive::Failure::PrecisionStall);
				}
				auto const denominator = std::uint64_t{1} << cell.denominator_power();
				auto const denominator_interval =
						spectral::implementation::integer_interval<Real>(
								static_cast<std::int64_t>(denominator));
				auto const half_width =
						(Interval::point(Real{2}) * pi) / denominator_interval;
				auto upper =
						adaptive::taylor_arc_upper(value, derivative, b2, half_width);
				auto magnitude = adaptive::implementation::rectangle_magnitude(value);
				if (!upper || !magnitude) {
					return std::unexpected(adaptive::Failure::OutwardArithmeticFailure);
				}
				auto lower = adaptive::tail_corrected_sample_lower(
						*magnitude, discarded_tail_upper);
				if (!lower) {
					return std::unexpected(lower.error());
				}
				*upper = *upper + Interval::point(discarded_tail_upper);
				if (upper->is_empty() || !std::isfinite(upper->upper_unchecked())) {
					return std::unexpected(adaptive::Failure::OutwardArithmeticFailure);
				}
				return adaptive::Arc<Real>{cell,
		                               std::move(value),
		                               std::move(derivative),
		                               *upper,
		                               *lower,
		                               magnitude->upper_unchecked(),
		                               adaptive::UpperEvidenceSource::Taylor};
			});
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto build_cover(
		typename Cover<Real>::CoefficientBuffer coefficients,
		std::int64_t first_exponent,
		std::size_t grid_size,
		quest_qsvt::intervals::interval<Real> const& b2,
		quest_qsvt::intervals::interval<Real> const& pi,
		Real discarded_tail_upper,
		Real global_upper,
		SupNormConfig<Real> const& config,
		std::optional<adaptive::Arc<Real>> previous_best = std::nullopt)
		-> std::expected<Cover<Real>, SupNormFailure> {
	auto const coefficient_count = coefficients.size();
	if (coefficients.empty() ||
	    coefficients.size() >
	        static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max()) ||
	    first_exponent > std::numeric_limits<std::int64_t>::max() -
	                         static_cast<std::int64_t>(coefficients.size() - 1)) {
		return std::unexpected(SupNormFailure::InvalidSupport);
	}
	auto prepared = spectral::prepare_signed_spectrum<Real>(
			std::move(coefficients), first_exponent, grid_size,
			spectral::Limits{
					.maximum_grid_size = std::numeric_limits<std::size_t>::max(),
					.maximum_work_units = std::numeric_limits<std::size_t>::max(),
					.maximum_workspace_bytes = std::numeric_limits<std::size_t>::max()});
	if (!prepared) {
		return std::unexpected(map_failure(prepared.error()));
	}
	auto cells = adaptive::initial_dyadic_cells(grid_size);
	if (!cells) {
		return std::unexpected(map_failure(cells.error()));
	}
	using ArcBuffer = typename Cover<Real>::ArcBuffer;
	using IdBuffer = typename Cover<Real>::IdBuffer;
	auto arcs = ArcBuffer::create(grid_size);
	auto heap = IdBuffer::create(grid_size);
	if (!arcs || !heap) {
		return std::unexpected(map_failure(!arcs ? arcs.error() : heap.error()));
	}
	try {
		auto best_index = std::size_t{};
		auto best_lower = Real{};
		auto sample_upper = Real{};
		auto const values = prepared->bundle().template values<0>();
		auto const derivatives = prepared->bundle().template values<1>();
		for (auto index = std::size_t{}; index < grid_size; ++index) {
			auto arc = make_arc((*cells)[index], values[index], derivatives[index],
			                    b2, pi, discarded_tail_upper);
			if (!arc) {
				return std::unexpected(map_failure(arc.error()));
			}
			if (index == 0 || arc->sample_lower > best_lower) {
				best_index = index;
				best_lower = arc->sample_lower;
			}
			sample_upper = std::max(sample_upper, arc->sample_upper);
			auto inserted = arcs->emplace_back(std::move(*arc));
			if (!inserted) {
				return std::unexpected(map_failure(inserted.error()));
			}
		}
		auto bernstein = adaptive::bernstein_global_upper(
				quest_qsvt::intervals::interval<Real>::point(sample_upper),
				first_exponent,
				first_exponent + static_cast<std::int64_t>(coefficient_count - 1),
				grid_size, pi);
		if (!bernstein) {
			return std::unexpected(map_failure(bernstein.error()));
		}
		if (*bernstein) {
			auto expanded = adaptive::implementation::with_upward_rounding<Real>(
					[&]() -> std::expected<quest_qsvt::intervals::interval<Real>,
			                           adaptive::Failure> {
						auto result =
								**bernstein + quest_qsvt::intervals::interval<Real>::point(
																	discarded_tail_upper);
						if (result.is_empty() || !std::isfinite(result.upper_unchecked())) {
							return std::unexpected(
									adaptive::Failure::OutwardArithmeticFailure);
						}
						return result;
					});
			if (!expanded) {
				return std::unexpected(map_failure(expanded.error()));
			}
			**bernstein = std::move(*expanded);
		}
		auto local_upper = Real{};
		auto max_upper_source = adaptive::UpperEvidenceSource::Taylor;
		for (auto& arc : *arcs) {
			cap_arc_with_bernstein(arc, *bernstein);
			auto const candidate_upper = arc.upper.upper_unchecked();
			if (candidate_upper > local_upper) {
				local_upper = candidate_upper;
				max_upper_source = arc.upper_source;
			} else if (candidate_upper == local_upper) {
				max_upper_source =
						merged_upper_source(max_upper_source, arc.upper_source);
			}
		}
		for (auto index = std::size_t{}; index < grid_size; ++index) {
			auto inserted = heap->emplace_back(index);
			if (!inserted) {
				return std::unexpected(map_failure(inserted.error()));
			}
		}
		auto historical = (*arcs)[best_index];
		auto historical_lower = best_lower;
		if (previous_best &&
		    previous_best->sample_lower > historical.sample_lower) {
			historical_lower = previous_best->sample_lower;
			historical = std::move(*previous_best);
		}
		auto prepared_coefficients = std::move(*prepared).release_coefficients();
		auto result = Cover<Real>::create(
				std::move(prepared_coefficients), std::move(*arcs), std::move(*heap),
				std::move(historical), historical_lower, local_upper,
				std::move(*bernstein), max_upper_source, 1);
		if (!result) {
			return std::unexpected(result.error());
		}
		auto const tolerance = config.absolute_tolerance() +
		                       (config.relative_tolerance() *
		                        std::min(global_upper, result->local_upper_bound));
		result->competitive_parent_count = std::max(
				std::size_t{1}, count_competitive_heap_ids(
														*result, result->lower_bound + tolerance, 0));
		return result;
	} catch (std::bad_alloc const&) {
		return std::unexpected(SupNormFailure::AllocationFailure);
	} catch (std::length_error const&) {
		return std::unexpected(SupNormFailure::AccountingOverflow);
	}
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto triangle_upper(
		std::span<std::complex<Real> const> coefficients,
		Real tail_upper,
		DiscNormWorkLedger* ledger) -> std::expected<Real, SupNormFailure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(SupNormFailure::DirectedRoundingFailure);
	}
	auto sum = Interval::point(tail_upper);
	for (auto coefficient : coefficients) {
		if (ledger) {
			auto scanned = ledger->add_coefficient_scans();
			if (!scanned) {
				return std::unexpected(scanned.error());
			}
		}
		auto magnitude = finite_complex_magnitude_enclosure(coefficient, ledger);
		if (!magnitude) {
			return std::unexpected(magnitude.error());
		}
		sum = sum + *magnitude;
		auto added = charge_interval_operations(ledger);
		if (!added) {
			return std::unexpected(added.error());
		}
	}
	if (sum.is_empty() || !std::isfinite(sum.upper_unchecked())) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	return sum.upper_unchecked();
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto triangle_upper(
		std::span<ComplexRectangle<Real> const> coefficients,
		Real tail_upper,
		DiscNormWorkLedger* ledger) -> std::expected<Real, SupNormFailure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(SupNormFailure::DirectedRoundingFailure);
	}
	auto sum = Interval::point(tail_upper);
	for (auto const& coefficient : coefficients) {
		if (ledger) {
			auto scanned = ledger->add_coefficient_scans();
			if (!scanned) {
				return std::unexpected(scanned.error());
			}
		}
		auto magnitude = adaptive::implementation::rectangle_magnitude(coefficient);
		if (!magnitude) {
			return std::unexpected(map_failure(magnitude.error()));
		}
		sum = sum + *magnitude;
		auto added = charge_interval_operations(ledger, 2);
		if (!added) {
			return std::unexpected(added.error());
		}
	}
	if (sum.is_empty() || !std::isfinite(sum.upper_unchecked())) {
		return std::unexpected(SupNormFailure::OutwardArithmeticFailure);
	}
	return sum.upper_unchecked();
}

[[nodiscard]] inline auto add_counter(std::size_t& counter,
                                      std::size_t increment)
		-> std::expected<void, SupNormFailure> {
	if (increment > std::numeric_limits<std::size_t>::max() - counter) {
		return std::unexpected(SupNormFailure::AccountingOverflow);
	}
	counter += increment;
	return {};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto direct_prospective(
		adaptive::AdaptiveLedgerSnapshot current,
		adaptive::DirectMemoryProjection<Real> const& projection,
		std::size_t parent_count,
		std::int64_t first_exponent)
		-> std::expected<adaptive::AdaptiveLedgerSnapshot, SupNormFailure> {
	if (current.retained_coefficient_count == 0 || parent_count == 0) {
		return std::unexpected(SupNormFailure::InvalidSupport);
	}
	auto recurrence_per_parent = adaptive::implementation::checked_multiply(
			current.retained_coefficient_count - 1, std::size_t{4});
	auto recurrence =
			recurrence_per_parent
					? adaptive::implementation::checked_multiply(parent_count,
	                                                     *recurrence_per_parent)
					: std::expected<std::size_t, adaptive::Failure>{
								std::unexpected(adaptive::Failure::ResourceOverflow)};
	auto action_per_parent = adaptive::implementation::checked_multiply(
			current.retained_coefficient_count, std::size_t{4});
	if (action_per_parent) {
		action_per_parent = adaptive::implementation::checked_add(
				*action_per_parent, std::size_t{3});
	}
	auto action = action_per_parent
	                  ? adaptive::implementation::checked_multiply(
													parent_count, *action_per_parent)
	                  : std::expected<std::size_t, adaptive::Failure>{
													std::unexpected(adaptive::Failure::ResourceOverflow)};
	auto const exponent_magnitude =
			first_exponent >= 0 ? static_cast<std::uint64_t>(first_exponent)
													: static_cast<std::uint64_t>(-(first_exponent + 1)) +
																std::uint64_t{1};
	auto const power_per_child =
			adaptive::implementation::binary_power_multiplication_work(
					exponent_magnitude);
	auto twice_parents =
			adaptive::implementation::checked_multiply(parent_count, std::size_t{2});
	if (!recurrence || !action || !twice_parents) {
		return std::unexpected(SupNormFailure::AccountingOverflow);
	}
	auto origin_work = adaptive::implementation::checked_multiply(power_per_child,
	                                                              *twice_parents);
	if (!origin_work) {
		return std::unexpected(SupNormFailure::AccountingOverflow);
	}
	action = adaptive::implementation::checked_add(*action, *origin_work);
	if (!action) {
		return std::unexpected(SupNormFailure::AccountingOverflow);
	}
	for (auto [field, increment] :
	     std::array<std::pair<std::size_t*, std::size_t>, 11>{
					 {{&current.work.total_work_units, *action},
	          {&current.work.adaptive_work_units, *action},
	          {&current.work.native_recurrence_steps, *recurrence},
	          {&current.work.adaptive_native_recurrence_steps, *recurrence},
	          {&current.work.point_evaluations, *twice_parents},
	          {&current.work.adaptive_point_evaluations, *twice_parents},
	          {&current.work.interval_operations, *origin_work},
	          {&current.work.adaptive_interval_operations, *origin_work},
	          {&current.work.arcs_constructed, *twice_parents},
	          {&current.work.arcs_evaluated, *twice_parents},
	          {&current.work.arc_refinements, parent_count}}}) {
		auto added = add_counter(*field, increment);
		if (!added) {
			return std::unexpected(added.error());
		}
	}
	current.work.current_live_arcs = projection.committed_live_arcs();
	current.work.peak_live_arcs =
			std::max(current.work.peak_live_arcs, projection.staged_live_arcs());
	current.current_live_arcs = projection.committed_live_arcs();
	current.historical_peak_bytes = projection.required_peak_bytes();
	current.arc_pool_capacity = projection.pool_capacity();
	current.heap_capacity = projection.heap_capacity();
	current.memory.logical_workspace_peak_bytes =
			projection.required_peak_bytes();
	current.memory.arc_pool_bytes =
			std::max(current.memory.arc_pool_bytes, projection.pool_bytes());
	current.memory.heap_id_bytes =
			std::max(current.memory.heap_id_bytes, projection.heap_bytes());
	current.memory.pending_child_bytes = std::max(
			current.memory.pending_child_bytes, projection.pending_child_bytes());
	current.memory.transition_index_bytes =
			std::max(current.memory.transition_index_bytes,
	             projection.transition_index_bytes());
	return current;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto rebuild_prospective(
		adaptive::AdaptiveLedgerSnapshot current,
		std::size_t next_grid,
		adaptive::RebuildMemoryProjection<Real> const& projection)
		-> std::expected<adaptive::AdaptiveLedgerSnapshot, SupNormFailure> {
	if (current.retained_coefficient_count == 0 || next_grid == 0 ||
	    !std::has_single_bit(next_grid)) {
		return std::unexpected(SupNormFailure::InvalidSupport);
	}
	auto const levels = static_cast<std::size_t>(std::bit_width(next_grid)) - 1;
	auto butterflies =
			adaptive::implementation::checked_multiply(next_grid, levels);
	auto three_grids =
			adaptive::implementation::checked_multiply(next_grid, std::size_t{3});
	if (!butterflies || !three_grids) {
		return std::unexpected(SupNormFailure::AccountingOverflow);
	}
	auto action = adaptive::implementation::checked_add(
			current.retained_coefficient_count, *butterflies);
	if (action) {
		action = adaptive::implementation::checked_add(*action, next_grid / 2);
	}
	if (action) {
		action = adaptive::implementation::checked_add(*action, *three_grids);
	}
	if (action) {
		action = adaptive::implementation::checked_add(*action, std::size_t{1});
	}
	if (!action) {
		return std::unexpected(SupNormFailure::AccountingOverflow);
	}
	for (auto [field, increment] :
	     std::array<std::pair<std::size_t*, std::size_t>, 11>{
					 {{&current.work.total_work_units, *action},
	          {&current.work.adaptive_work_units, *action},
	          {&current.work.coefficient_scans,
	           current.retained_coefficient_count},
	          {&current.work.adaptive_coefficient_scans,
	           current.retained_coefficient_count},
	          {&current.work.point_evaluations, next_grid},
	          {&current.work.adaptive_point_evaluations, next_grid},
	          {&current.work.fft_twiddles, next_grid / 2},
	          {&current.work.fft_butterflies, *butterflies},
	          {&current.work.arcs_constructed, next_grid},
	          {&current.work.arcs_evaluated, next_grid},
	          {&current.work.uniform_rebuilds, 1}}}) {
		auto added = add_counter(*field, increment);
		if (!added) {
			return std::unexpected(added.error());
		}
	}
	current.work.final_grid_size = next_grid;
	current.work.largest_grid_size =
			std::max(current.work.largest_grid_size, next_grid);
	current.work.current_live_arcs = next_grid;
	current.work.peak_live_arcs =
			std::max(current.work.peak_live_arcs, projection.staged_live_arcs());
	current.current_live_arcs = next_grid;
	current.historical_peak_bytes = projection.required_peak_bytes();
	current.arc_pool_capacity = projection.pool_capacity();
	current.heap_capacity = projection.heap_capacity();
	current.memory.logical_workspace_peak_bytes =
			projection.required_peak_bytes();
	auto rectangle_bytes = sizeof(ComplexRectangle<Real>);
	auto fft = adaptive::implementation::checked_multiply(next_grid,
	                                                      2 * rectangle_bytes);
	auto twiddles = adaptive::implementation::checked_multiply(next_grid / 2,
	                                                           rectangle_bytes);
	auto pool = adaptive::implementation::checked_multiply(
			next_grid, sizeof(adaptive::Arc<Real>));
	auto heap = adaptive::implementation::checked_multiply(next_grid,
	                                                       sizeof(std::size_t));
	if (!fft || !twiddles || !pool || !heap) {
		return std::unexpected(SupNormFailure::AccountingOverflow);
	}
	current.memory.fft_buffer_bytes =
			std::max(current.memory.fft_buffer_bytes, *fft);
	current.memory.twiddle_table_bytes =
			std::max(current.memory.twiddle_table_bytes, *twiddles);
	current.memory.arc_pool_bytes =
			std::max(current.memory.arc_pool_bytes, *pool);
	current.memory.heap_id_bytes = std::max(current.memory.heap_id_bytes, *heap);
	return current;
}

}  // namespace adaptive_engine

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto materialize_centered_working_polynomial(
		std::span<std::complex<Real> const> source,
		PreparedTail<Real> const& tail,
		SupNormConfig<Real> const& config,
		DiscNormWorkLedger* ledger)
		-> std::expected<
				spectral::implementation::ExactBuffer<ComplexRectangle<Real>>,
				SupNormFailure> {
	if (source.empty() || !tail.retained_support) {
		return std::unexpected(SupNormFailure::InvalidSupport);
	}
	using Rectangle = ComplexRectangle<Real>;
	auto result =
			spectral::implementation::ExactBuffer<Rectangle>::create(source.size());
	if (!result) {
		return std::unexpected(adaptive_engine::map_failure(result.error()));
	}
	auto retained_count = std::size_t{};
	if (config.tail_policy() == CoefficientTailPolicy::Threshold) {
		auto charged = ledger->add_coefficient_scans(source.size());
		if (!charged) {
			return std::unexpected(charged.error());
		}
	}
	for (auto const coefficient : source) {
		auto retained = true;
		if (config.tail_policy() == CoefficientTailPolicy::Threshold) {
			auto magnitude = finite_complex_magnitude_enclosure(coefficient, ledger);
			if (!magnitude) {
				return std::unexpected(magnitude.error());
			}
			retained = !discard_centered_coefficient(magnitude->upper_unchecked(),
			                                         config.tail_policy(),
			                                         config.coefficient_threshold());
		} else {
			retained = coefficient != std::complex<Real>{};
		}
		retained_count += retained ? 1U : 0U;
		auto inserted =
				result->emplace_back(spectral::implementation::rectangle_point(
						retained ? coefficient : std::complex<Real>{}));
		if (!inserted) {
			return std::unexpected(adaptive_engine::map_failure(inserted.error()));
		}
	}
	if (retained_count != tail.retained_support->nonzero_count() ||
	    retained_count == 0) {
		return std::unexpected(SupNormFailure::InvalidSupport);
	}
	auto const& first = (*result)[0];
	auto const& last = (*result)[result->size() - 1];
	auto const is_zero = [](Rectangle const& value) {
		return value.real().lower_unchecked() == Real{} &&
		       value.real().upper_unchecked() == Real{} &&
		       value.imaginary().lower_unchecked() == Real{} &&
		       value.imaginary().upper_unchecked() == Real{};
	};
	if (is_zero(first) || is_zero(last)) {
		return std::unexpected(SupNormFailure::InvalidSupport);
	}
	return std::move(*result);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto adaptive_centered_unit_state(
		DiscNormPolynomialVariant<Real> const& polynomial,
		DiscNormSourceMetadata<Real> const& source,
		PreparedTail<Real> const& tail,
		SupNormConfig<Real> const& config,
		DiscNormWorkLedger* baseline_ledger)
		-> std::expected<std::shared_ptr<SupNormEnclosureState<Real> const>,
                     SupNormFailure> {
	if ((source.basis != Basis::Monomial && source.basis != Basis::Laurent) ||
	    !tail.retained_support || tail.retained_support->first_exponent() < 0) {
		return std::unexpected(SupNormFailure::UnsupportedCertifiedBasis);
	}
	return std::visit(
			[&](auto const& value)
					-> std::expected<std::shared_ptr<SupNormEnclosureState<Real> const>,
	                         SupNormFailure> {
				using PolynomialType = std::remove_cvref_t<decltype(value)>;
				if constexpr (PolynomialType::basis_v != Basis::Monomial &&
		                  PolynomialType::basis_v != Basis::Laurent) {
					return std::unexpected(SupNormFailure::UnsupportedCertifiedBasis);
				} else {
					auto const retained_first = tail.retained_support->first_exponent();
					auto const retained_last = tail.retained_support->last_exponent();
					auto const begin_difference =
							static_cast<std::int64_t>(retained_first) -
							static_cast<std::int64_t>(value.offset());
					auto const end_difference = static_cast<std::int64_t>(retained_last) -
			                                static_cast<std::int64_t>(value.offset());
					if (begin_difference < 0 || end_difference < begin_difference ||
			        end_difference >= value.coeffs_dense().size()) {
						return std::unexpected(SupNormFailure::InvalidSupport);
					}
					auto const begin = static_cast<std::size_t>(begin_difference);
					auto const count =
							static_cast<std::size_t>(end_difference - begin_difference) + 1;
					auto coefficients = std::span<std::complex<Real> const>{
							value.coeffs_dense().data() + begin, count};
					auto initial_grid = report_validation::initial_grid_requirement(
							tail.retained_support, config.minimum_grid_size());
					if (!initial_grid) {
						return std::unexpected(initial_grid.error());
					}
					auto initial = adaptive::make_initial_evidence<Real>(
							count, *initial_grid, source.coefficient_payload_bytes);
					if (!initial) {
						return std::unexpected(
								adaptive_engine::map_failure(initial.error()));
					}
					if (*initial_grid > config.maximum_grid_size() ||
			        *initial_grid > config.maximum_arc_count() ||
			        initial->work().adaptive_work_units() >
			            config.maximum_adaptive_work() ||
			        initial->memory().logical_workspace_peak_bytes() >
			            config.maximum_workspace_bytes()) {
						// The native fallback retains this exact rejected initial plan and
				    // turns it into a rigorous resource-limited report.  Stop before
				    // B2, FFT, or cover construction so rejected adaptive work is not
				    // run.
						return std::unexpected(SupNormFailure::UnsupportedCertifiedBasis);
					}
					auto working = materialize_centered_working_polynomial(
							coefficients, tail, config, baseline_ledger);
					if (!working) {
						return std::unexpected(working.error());
					}
					auto b2 = adaptive::second_derivative_bound<Real>(working->span(),
			                                                      retained_first);
					if (!b2) {
						return std::unexpected(adaptive_engine::map_failure(b2.error()));
					}
					auto upper = adaptive_engine::triangle_upper<Real>(
							std::span<ComplexRectangle<Real> const>{working->span()},
							tail.weighted_upper, baseline_ledger);
					if (!upper) {
						return std::unexpected(upper.error());
					}
					auto theta_zero = theta_zero_boundary_point_enclosure(
							std::complex<Real>{}, Real{1}, baseline_ledger);
					if (!theta_zero) {
						return std::unexpected(theta_zero.error());
					}
					auto native_point = std::visit(
							[&](auto const& source_polynomial) {
								return evaluate_native_at_rectangle(
										source_polynomial, *theta_zero, source.nonzero_support);
							},
							polynomial);
					if (!native_point) {
						return std::unexpected(native_point.error());
					}
					auto native_magnitude = rectangular::magnitude(*native_point);
					if (!native_magnitude) {
						return std::unexpected(native_magnitude.error());
					}
					auto native_charged = charge_interval_operations(baseline_ledger);
					if (!native_charged) {
						return std::unexpected(native_charged.error());
					}
					if (source.nonzero_support &&
			        source.nonzero_support->first_exponent() != 0) {
						auto const first_source_exponent =
								source.nonzero_support->first_exponent();
						auto power_work =
								power_multiplication_work(static_cast<std::uint64_t>(
										first_source_exponent > 0
												? static_cast<std::int64_t>(first_source_exponent)
												: -static_cast<std::int64_t>(first_source_exponent)));
						if (!power_work) {
							return std::unexpected(power_work.error());
						}
						native_charged =
								charge_interval_operations(baseline_ledger, *power_work);
						if (!native_charged) {
							return std::unexpected(native_charged.error());
						}
						if (first_source_exponent < 0) {
							native_charged = charge_interval_operations(baseline_ledger);
							if (!native_charged) {
								return std::unexpected(native_charged.error());
							}
						}
					}
					auto native_recurrence = native_point_recurrence_steps(source);
					if (!native_recurrence) {
						return std::unexpected(native_recurrence.error());
					}
					auto const native_lower = native_magnitude->lower_unchecked();
					if (!std::isfinite(native_lower) || native_lower < Real{} ||
			        native_lower > *upper) {
						return std::unexpected(SupNormFailure::InvalidEnclosure);
					}
					auto snapshot = initial->ledger_snapshot();
					auto certificate = initial->certificate();
					auto baseline_scans = report_validation::checked_sum(std::array{
							source.coefficient_count, baseline_ledger->coefficient_scans});
					if (!baseline_scans) {
						return std::unexpected(baseline_scans.error());
					}
					auto baseline_work = report_validation::checked_sum(
							std::array{*baseline_scans, *native_recurrence, std::size_t{1},
			                   baseline_ledger->interval_operations,
			                   baseline_ledger->exact_geometry_proofs});
					if (!baseline_work) {
						return std::unexpected(baseline_work.error());
					}
					for (auto [field, increment] :
			         std::array<std::pair<std::size_t*, std::size_t>, 6>{
									 {{&snapshot.work.total_work_units, *baseline_work},
			              {&snapshot.work.coefficient_scans, *baseline_scans},
			              {&snapshot.work.native_recurrence_steps,
			               *native_recurrence},
			              {&snapshot.work.point_evaluations, std::size_t{1}},
			              {&snapshot.work.interval_operations,
			               baseline_ledger->interval_operations},
			              {&snapshot.work.exact_geometry_proofs,
			               baseline_ledger->exact_geometry_proofs}}}) {
						auto added = adaptive_engine::add_counter(*field, increment);
						if (!added) {
							return std::unexpected(added.error());
						}
					}
					certificate =
							adaptive::AdaptiveEvidenceCertificate::initial(snapshot);
					auto rigorous_pi = spectral::rigorous_pi<Real>();
					if (!rigorous_pi) {
						return std::unexpected(
								adaptive_engine::map_failure(rigorous_pi.error()));
					}
					auto cover = adaptive_engine::build_cover(
							std::move(*working), retained_first, *initial_grid, *b2,
							*rigorous_pi, tail.weighted_upper, *upper, config);
					if (!cover) {
						return std::unexpected(cover.error());
					}
					auto merged_lower = [&]() noexcept {
						return std::max(native_lower, cover->lower_bound);
					};
					auto const initial_tolerance =
							config.absolute_tolerance() +
							(config.relative_tolerance() *
			         std::min(*upper, cover->local_upper_bound));
					cover->competitive_parent_count =
							std::max(std::size_t{1},
			                 adaptive_engine::count_competitive_heap_ids(
													 *cover, merged_lower() + initial_tolerance, 0));

					auto add_gap_work = [&](adaptive::AdaptiveLedgerSnapshot& state)
							-> std::expected<void, SupNormFailure> {
						auto total =
								adaptive_engine::add_counter(state.work.total_work_units, 3);
						auto intervals =
								adaptive_engine::add_counter(state.work.interval_operations, 3);
						return !total       ? std::unexpected(total.error())
				           : !intervals ? std::unexpected(intervals.error())
				                        : std::expected<void, SupNormFailure>{};
					};

					auto make_report =
							[&](adaptive::AdaptiveLedgerSnapshot state,
			            adaptive_engine::Cover<Real> const& current_cover,
			            SupNormGapCertificate<Real> gap,
			            SupNormTermination termination,
			            std::optional<SupNormResourceEvidence> resource,
			            adaptive::AdaptiveEvidenceCertificate report_certificate)
							-> std::expected<
									std::shared_ptr<SupNormEnclosureState<Real> const>,
									SupNormFailure> {
						auto const report_upper =
								std::min(*upper, current_cover.local_upper_bound);
						auto const report_lower =
								std::max(native_lower, current_cover.lower_bound);
						auto witness =
								[&]() -> std::expected<SupNormWitness<Real>, SupNormFailure> {
							if (native_lower > current_cover.lower_bound) {
								return SupNormWitness<Real>::dyadic_boundary(
										DyadicAngleProvenance{0, 0, 0}, *theta_zero,
										rectangle_display_point(*theta_zero), native_lower);
							}
							auto const& best = current_cover.historical_best;
							auto point = spectral::dyadic_root_of_unity<Real>(
									best.cell.center_numerator(), best.cell.denominator_power());
							if (!point) {
								return std::unexpected(
										adaptive_engine::map_failure(point.error()));
							}
							return SupNormWitness<Real>::dyadic_boundary(
									DyadicAngleProvenance{best.cell.center_numerator(),
					                              best.cell.denominator_power(),
					                              best.cell.lineage()},
									*point, rectangle_display_point(*point),
									current_cover.lower_bound);
						}();
						if (!witness) {
							return std::unexpected(witness.error());
						}
						return make_validated_enclosure_state(
								SupNormEnclosureCandidate<Real>{
										.lower_bound = report_lower,
										.upper_bound = report_upper,
										.center = {},
										.radius = Real{1},
										.rigor = SupNormRigor::OutwardRounded,
										.termination = termination,
										.analytic_method = std::nullopt,
										.support =
												SupNormSupportEvidence<Real>{
														source.basis, source.basis, source.parameters,
														source.allocated_range, source.nonzero_support,
														std::nullopt, tail.retained_support},
										.tail =
												SupNormTailEvidence<Real>{
														config.tail_policy(),
														config.coefficient_threshold(), true,
														tail.discarded_count, tail.discarded_l1_upper,
														tail.weighted_upper},
										.witness = std::move(*witness),
										.work = SupNormWork{state.work},
										.memory = SupNormMemoryEvidence{state.memory},
										.resource_evidence = std::move(resource),
										.gap_certificate = std::move(gap),
										.adaptive_certificate =
												report_certificate.with_reported_snapshot(state),
										.general_certificate = std::nullopt,
										.general_replay = std::nullopt,
										.config = config});
					};

					auto current_grid = *initial_grid;
					for (;;) {
						auto const report_upper =
								std::min(*upper, cover->local_upper_bound);
						auto const report_base = snapshot;
						auto gap = SupNormGapCertificate<Real>::create(
								merged_lower(), report_upper, config);
						if (!gap) {
							return std::unexpected(gap.error());
						}
						auto charged = add_gap_work(snapshot);
						if (!charged) {
							return std::unexpected(charged.error());
						}
						if (gap->certified()) {
							return make_report(snapshot, *cover, *gap,
					                       SupNormTermination::CertifiedTolerance,
					                       std::nullopt, certificate);
						}
						auto decision = adaptive::select_transition(
								count, current_grid, cover->competitive_parent_count,
								cover->max_upper_source, retained_first);
						if (!decision) {
							return std::unexpected(
									adaptive_engine::map_failure(decision.error()));
						}
						if (decision->kind() == adaptive::TransitionKind::DirectSplit) {
							auto const tolerance =
									config.absolute_tolerance() +
									(config.relative_tolerance() * report_upper);
							auto const parent_count = cover->competitive_parent_count;
							if (parent_count == 0 || parent_count > cover->arcs().size()) {
								return std::unexpected(SupNormFailure::InvalidEnclosure);
							}
							auto twice_parents = adaptive::implementation::checked_multiply(
									parent_count, std::size_t{2});
							auto lineage_end =
									twice_parents
											? adaptive::implementation::checked_add(
														snapshot.work.arcs_constructed, *twice_parents)
											: std::expected<std::size_t, adaptive::Failure>{
														std::unexpected(
																adaptive::Failure::ResourceOverflow)};
							if (!twice_parents || !lineage_end ||
					        !std::in_range<std::uint64_t>(*lineage_end)) {
								return make_report(snapshot, *cover, *gap,
						                       SupNormTermination::PrecisionStall,
						                       std::nullopt, certificate);
							}
							auto preflight_count = std::size_t{};
							auto representable =
									adaptive_engine::preflight_competitive_splits(
											*cover, merged_lower() + tolerance, 0, preflight_count);
							if (!representable) {
								return make_report(snapshot, *cover, *gap,
						                       SupNormTermination::PrecisionStall,
						                       std::nullopt, certificate);
							}
							if (preflight_count != parent_count) {
								return std::unexpected(SupNormFailure::InvalidEnclosure);
							}
							auto timeline = adaptive::MemoryTimeline<Real>{
									count, snapshot.current_live_arcs,
									snapshot.historical_peak_bytes, snapshot.arc_pool_capacity,
									snapshot.heap_capacity};
							if (cover->arc_capacity() != snapshot.arc_pool_capacity ||
					        cover->heap_capacity() != snapshot.heap_capacity) {
								return std::unexpected(SupNormFailure::InvalidEnclosure);
							}
							auto projection =
									adaptive::project_direct_memory(timeline, parent_count);
							if (!projection) {
								return std::unexpected(
										adaptive_engine::map_failure(projection.error()));
							}
							auto prospective = adaptive_engine::direct_prospective(
									snapshot, *projection, parent_count, retained_first);
							if (!prospective) {
								return std::unexpected(prospective.error());
							}
							auto requirements = DiscNormResourceSelector::Requirements{
									.workspace_peak_bytes = SupNormResourceRequirement::exact(
											projection->required_peak_bytes()),
									.live_arcs = SupNormResourceRequirement::exact(
											projection->staged_live_arcs()),
									.grid_size = std::nullopt,
									.refinement_count = SupNormResourceRequirement::exact(
											prospective->work.arc_refinements),
									.adaptive_work = SupNormResourceRequirement::exact(
											prospective->work.adaptive_work_units)};
							auto selected = DiscNormResourceSelector::select(
									requirements,
									DiscNormResourceSelector::Current{
											snapshot.memory.logical_workspace_peak_bytes,
											snapshot.work.current_live_arcs,
											snapshot.work.final_grid_size,
											snapshot.work.arc_refinements,
											snapshot.work.adaptive_work_units},
									config);
							if (!selected) {
								return std::unexpected(selected.error());
							}
							if (std::holds_alternative<SupNormResourceEvidence>(*selected)) {
								auto resource =
										std::get<SupNormResourceEvidence>(std::move(*selected));
								auto const termination =
										resource.kind() == SupNormResourceKind::LiveArcs ||
														resource.kind() ==
																SupNormResourceKind::WorkspacePeakBytes
												? SupNormTermination::MemoryLimit
										: resource.kind() == SupNormResourceKind::RefinementCount
												? SupNormTermination::RefinementLimit
												: SupNormTermination::WorkLimit;
								return make_report(
										snapshot, *cover, *gap, termination, std::move(resource),
										adaptive::AdaptiveEvidenceCertificate::rejected_transition(
												adaptive::AdaptiveTransitionAction::DirectBatch,
												report_base, snapshot, *prospective));
							}
							if (!std::holds_alternative<
											DiscNormResourceSelector::ResourcesCleared>(*selected)) {
								return std::unexpected(
										SupNormFailure::UnsupportedCertifiedBasis);
							}
							auto parent_ids =
									spectral::implementation::ExactBuffer<std::size_t>::create(
											parent_count);
							if (!parent_ids) {
								return std::unexpected(
										adaptive_engine::map_failure(parent_ids.error()));
							}
							auto collected = adaptive_engine::collect_competitive_heap_ids(
									*cover, merged_lower() + tolerance, 0, *parent_ids);
							if (!collected || parent_ids->size() != parent_count) {
								return std::unexpected(!collected
						                               ? collected.error()
						                               : SupNormFailure::InvalidEnclosure);
							}
							std::ranges::sort(parent_ids->span(),
					                      [&](std::size_t left, std::size_t right) {
																	return cover->higher_priority_id(left, right);
																});

							auto pending_growth =
									std::optional<adaptive_engine::PendingIndexedGrowth<Real>>{};
							if (projection->grows_storage()) {
								auto growth = cover->prepare_growth(
										projection->pool_capacity(), projection->heap_capacity());
								if (!growth) {
									return std::unexpected(growth.error());
								}
								pending_growth.emplace(std::move(*growth));
							}

							auto evaluate = [&](std::size_t flattened) noexcept
									-> adaptive::DirectTaskResult<Real> {
								try {
									auto const parent_ordinal = flattened / 2;
									auto const child_ordinal = flattened % 2;
									auto const parent_id = (*parent_ids)[parent_ordinal];
									auto const lineage =
											snapshot.work.arcs_constructed + (2 * parent_ordinal);
									auto children = adaptive::split_dyadic_cell(
											cover->arcs()[parent_id].cell,
											std::array<std::uint64_t, 2>{
													static_cast<std::uint64_t>(lineage),
													static_cast<std::uint64_t>(lineage + 1)});
									if (!children) {
										return std::unexpected(
												adaptive_engine::map_failure(children.error()));
									}
									auto evaluated = adaptive_engine::evaluate_at_dyadic<Real>(
											cover->prepared_coefficients(), retained_first,
											(*children)[child_ordinal]);
									if (!evaluated) {
										return std::unexpected(
												adaptive_engine::map_failure(evaluated.error()));
									}
									auto arc = adaptive_engine::make_arc(
											(*children)[child_ordinal], std::move(evaluated->first),
											std::move(evaluated->second), *b2, *rigorous_pi,
											tail.weighted_upper);
									if (!arc) {
										return std::unexpected(
												adaptive_engine::map_failure(arc.error()));
									}
									adaptive_engine::cap_arc_with_bernstein(
											*arc, cover->bernstein_upper);
									return adaptive::PendingChild<Real>{std::move(*arc),
							                                        parent_id, child_ordinal};
								} catch (std::bad_array_new_length const&) {
									return std::unexpected(SupNormFailure::ResourceOverflow);
								} catch (std::bad_alloc const&) {
									return std::unexpected(SupNormFailure::AllocationFailure);
								} catch (...) {
									return std::unexpected(SupNormFailure::InvalidEnclosure);
								}
							};
							auto staged =
									IndexedTaskResultBatch<adaptive::PendingChild<Real>,
					                               SupNormFailure>::run(*twice_parents,
					                                                    evaluate);
							if (!staged) {
								return std::unexpected(
										adaptive_engine::map_failure(staged.error()));
							}
							if (auto failure = staged->first_failure()) {
								return std::unexpected(*failure);
							}
							auto sealed_commit =
									adaptive_engine::CoverCommitter::direct_batch(
											*cover, parent_ids->span(), staged->results(),
											pending_growth, snapshot, *prospective);
							if (!sealed_commit) {
								return std::unexpected(sealed_commit.error());
							}
							certificate = std::move(*sealed_commit);
							snapshot = *prospective;
						} else {
							if (current_grid > std::numeric_limits<std::size_t>::max() / 2) {
								return make_report(snapshot, *cover, *gap,
						                       SupNormTermination::PrecisionStall,
						                       std::nullopt, certificate);
							}
							auto const next_grid = current_grid * 2;
							auto timeline = adaptive::MemoryTimeline<Real>{
									count, snapshot.current_live_arcs,
									snapshot.historical_peak_bytes, snapshot.arc_pool_capacity,
									snapshot.heap_capacity};
							if (cover->arc_capacity() != snapshot.arc_pool_capacity ||
					        cover->heap_capacity() != snapshot.heap_capacity) {
								return std::unexpected(SupNormFailure::InvalidEnclosure);
							}
							auto projection =
									adaptive::project_uniform_rebuild_memory(timeline, next_grid);
							if (!projection) {
								return std::unexpected(
										adaptive_engine::map_failure(projection.error()));
							}
							auto prospective = adaptive_engine::rebuild_prospective(
									snapshot, next_grid, *projection);
							if (!prospective) {
								return std::unexpected(prospective.error());
							}
							auto requirements = DiscNormResourceSelector::Requirements{
									.workspace_peak_bytes = SupNormResourceRequirement::exact(
											projection->required_peak_bytes()),
									.live_arcs = SupNormResourceRequirement::exact(
											projection->staged_live_arcs()),
									.grid_size = SupNormResourceRequirement::exact(next_grid),
									.refinement_count = std::nullopt,
									.adaptive_work = SupNormResourceRequirement::exact(
											prospective->work.adaptive_work_units)};
							auto selected = DiscNormResourceSelector::select(
									requirements,
									DiscNormResourceSelector::Current{
											snapshot.memory.logical_workspace_peak_bytes,
											snapshot.work.current_live_arcs,
											snapshot.work.final_grid_size,
											snapshot.work.arc_refinements,
											snapshot.work.adaptive_work_units},
									config);
							if (!selected) {
								return std::unexpected(selected.error());
							}
							if (std::holds_alternative<SupNormResourceEvidence>(*selected)) {
								auto resource =
										std::get<SupNormResourceEvidence>(std::move(*selected));
								auto const termination =
										resource.kind() == SupNormResourceKind::GridSize
												? SupNormTermination::GridLimit
										: resource.kind() == SupNormResourceKind::AdaptiveWork
												? SupNormTermination::WorkLimit
												: SupNormTermination::MemoryLimit;
								return make_report(
										snapshot, *cover, *gap, termination, std::move(resource),
										adaptive::AdaptiveEvidenceCertificate::rejected_transition(
												adaptive::AdaptiveTransitionAction::UniformRebuild,
												report_base, snapshot, *prospective));
							}
							if (!std::holds_alternative<
											DiscNormResourceSelector::ResourcesCleared>(*selected)) {
								return std::unexpected(
										SupNormFailure::UnsupportedCertifiedBasis);
							}
							auto next_coefficients = spectral::implementation::
									ExactBuffer<ComplexRectangle<Real>>::copy_with_capacity(
											cover->prepared_coefficients(), count);
							if (!next_coefficients) {
								return std::unexpected(
										adaptive_engine::map_failure(next_coefficients.error()));
							}
							auto next_cover = adaptive_engine::build_cover(
									std::move(*next_coefficients), retained_first, next_grid, *b2,
									*rigorous_pi, tail.weighted_upper, *upper, config,
									std::optional<adaptive::Arc<Real>>{cover->historical_best});
							if (!next_cover) {
								return std::unexpected(next_cover.error());
							}
							auto sealed_commit =
									adaptive_engine::CoverCommitter::uniform_rebuild(
											*cover, std::move(*next_cover), snapshot, *prospective);
							if (!sealed_commit) {
								return std::unexpected(sealed_commit.error());
							}
							certificate = std::move(*sealed_commit);
							current_grid = next_grid;
							snapshot = *prospective;
						}
						if (cover->empty()) {
							return std::unexpected(SupNormFailure::InvalidEnclosure);
						}
						cover->lower_bound = cover->historical_best.sample_lower;
						auto const top_id = cover->heap_order().front();
						cover->local_upper_bound =
								cover->arcs()[top_id].upper.upper_unchecked();
						cover->max_upper_source = cover->arcs()[top_id].upper_source;
						adaptive_engine::fold_tied_upper_sources(
								*cover, cover->local_upper_bound, 0, cover->max_upper_source);
						auto const tolerance = config.absolute_tolerance() +
				                           (config.relative_tolerance() *
				                            std::min(*upper, cover->local_upper_bound));
						cover->competitive_parent_count = std::max(
								std::size_t{1}, adaptive_engine::count_competitive_heap_ids(
																		*cover, merged_lower() + tolerance, 0));
					}
				}
			},
			polynomial);
}

namespace general_disc_engine {

template <quest_qsvt::intervals::production_interval_endpoint Real>
class GeneralCoverTestAccess;

template <quest_qsvt::intervals::production_interval_endpoint Real>
class GeneralInitialCoverBuilder;

template <quest_qsvt::intervals::production_interval_endpoint Real>
class GeneralDirectCoverBuilder;

template <quest_qsvt::intervals::production_interval_endpoint Real>
class GeneralArcEvaluator;

[[nodiscard]] inline auto map_failure(general_disc::Failure failure)
		-> SupNormFailure;

/**
 * Source-private deterministic task launcher for independent indexed work.
 *
 * Each task owns one caller-provided index. The caller must preallocate every
 * destination and keep queue reduction/commit serial. Nested calls reuse the
 * current OpenMP team instead of creating another parallel region.
 */
template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto valid_taylor_context(
		general_disc::TrimmedWorkingPolynomial<Real> const& working) noexcept
		-> bool {
	auto const& context = working.taylor_context();
	auto const& b2 = context.second_derivative_bound();
	if (b2.is_empty() || !std::isfinite(b2.lower_unchecked()) ||
	    !std::isfinite(b2.upper_unchecked()) || b2.lower_unchecked() < Real{}) {
		return false;
	}
	auto const& delta = context.positive_disc_distance();
	auto const requires_delta = working.first_exponent() < 0;
	if (delta.has_value() != requires_delta) {
		return false;
	}
	return !delta ||
	       (!delta->is_empty() && std::isfinite(delta->lower_unchecked()) &&
	        std::isfinite(delta->upper_unchecked()) &&
	        delta->lower_unchecked() > Real{});
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
class GeometryContext final {
 public:
	[[nodiscard]] static auto create(std::complex<Real> center, Real radius)
			-> std::expected<GeometryContext, SupNormFailure> {
		if (!std::isfinite(center.real()) || !std::isfinite(center.imag()) ||
		    !std::isfinite(radius) || radius < Real{}) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto pi = spectral::rigorous_pi<Real>();
		if (!pi) {
			return std::unexpected(adaptive_engine::map_failure(pi.error()));
		}
		return GeometryContext{center, radius, std::move(*pi)};
	}

	[[nodiscard]] auto center() const noexcept -> std::complex<Real> {
		return center_;
	}
	[[nodiscard]] auto radius() const noexcept -> Real { return radius_; }
	[[nodiscard]] auto pi() const noexcept
			-> quest_qsvt::intervals::interval<Real> const& {
		return pi_;
	}

 private:
	GeometryContext(std::complex<Real> center,
	                Real radius,
	                quest_qsvt::intervals::interval<Real> pi)
			: center_{center}, radius_{radius}, pi_{std::move(pi)} {}

	std::complex<Real> center_{};
	Real radius_{};
	quest_qsvt::intervals::interval<Real> pi_;
};

[[nodiscard]] inline auto initial_dyadic_cells(std::size_t grid_size)
		-> decltype(adaptive::initial_dyadic_cells(grid_size)) {
	return adaptive::initial_dyadic_cells(grid_size);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
class Arc final {
 public:
	[[nodiscard]] auto cell() const noexcept -> adaptive::DyadicCell const& {
		return cell_;
	}
	[[nodiscard]] auto physical_point() const noexcept
			-> ComplexRectangle<Real> const& {
		return physical_point_;
	}
	[[nodiscard]] auto sample_lower() const noexcept -> Real {
		return sample_lower_;
	}
	[[nodiscard]] auto range_upper() const noexcept -> Real {
		return range_upper_;
	}
	[[nodiscard]] auto unresolved() const noexcept -> bool { return unresolved_; }
	[[nodiscard]] auto heap_position() const noexcept -> std::size_t {
		return heap_position_;
	}

 private:
	Arc(adaptive::DyadicCell cell,
	    ComplexRectangle<Real> physical_point,
	    Real sample_lower,
	    Real range_upper,
	    bool unresolved)
			: cell_{std::move(cell)},
				physical_point_{std::move(physical_point)},
				sample_lower_{sample_lower},
				range_upper_{range_upper},
				unresolved_{unresolved} {}

	adaptive::DyadicCell cell_;
	ComplexRectangle<Real> physical_point_;
	Real sample_lower_{};
	Real range_upper_{};
	bool unresolved_{};
	std::size_t heap_position_{};

	friend class GeneralCoverTestAccess<Real>;
	friend class GeneralInitialCoverBuilder<Real>;
	friend class GeneralDirectCoverBuilder<Real>;
	friend class GeneralArcEvaluator<Real>;
	friend class general_disc::GeneralCoverCommitter<Real>;
	template <quest_qsvt::intervals::production_interval_endpoint>
	friend class IndexedCover;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
class GeneralArcEvaluator final {
 public:
	[[nodiscard]] static auto evaluate(
			CertifiedDiscNormInputState<Real> const& source,
			general_disc::TrimmedWorkingPolynomial<Real> const& working,
			GeometryContext<Real> const& geometry,
			Real global_upper,
			adaptive::DyadicCell const& cell)
			-> std::expected<Arc<Real>, SupNormFailure> {
		auto const tail_upper = working.disc_weighted_upper_bound();
		if (working.coefficients().empty() || !valid_taylor_context(working) ||
		    !std::isfinite(tail_upper) || tail_upper < Real{} ||
		    !std::isfinite(global_upper) || global_upper < Real{}) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto boundary = general_disc::enclose_dyadic_boundary_arc<Real>(
				geometry.center(), geometry.radius(), cell.center_numerator(),
				cell.denominator_power(), geometry.pi());
		if (!boundary) {
			return std::unexpected(map_failure(boundary.error()));
		}
		auto point_value = std::visit(
				[&](auto const& polynomial) {
					return evaluate_native_at_rectangle(polynomial,
			                                        boundary->boundary_point(),
			                                        source.source_nonzero_support);
				},
				source.polynomial);
		if (!point_value) {
			return std::unexpected(point_value.error());
		}
		auto point_magnitude = rectangular::magnitude(*point_value);
		if (!point_magnitude) {
			return std::unexpected(point_magnitude.error());
		}
		auto const sample_lower = point_magnitude->lower_unchecked();
		auto taylor_point = general_disc::evaluate_taylor_point(
				working.coefficients(), working.first_exponent(),
				boundary->boundary_point(), boundary->center_root(), geometry.radius(),
				working.taylor_context());
		if (!taylor_point &&
		    taylor_point.error() == general_disc::Failure::NeedsSubdivision) {
			if (!std::isfinite(sample_lower) || sample_lower < Real{} ||
			    sample_lower > global_upper) {
				return std::unexpected(SupNormFailure::InvalidEnclosure);
			}
			return Arc<Real>{cell, boundary->boundary_point(), sample_lower,
			                 global_upper, true};
		}
		if (!taylor_point) {
			return std::unexpected(map_failure(taylor_point.error()));
		}
		auto taylor_upper = adaptive::taylor_arc_upper(
				taylor_point->first, taylor_point->second,
				working.taylor_context().second_derivative_bound(),
				boundary->half_width());
		if (!taylor_upper) {
			return std::unexpected(
					adaptive_engine::map_failure(taylor_upper.error()));
		}
		auto combined = general_disc::with_upward_rounding(
				spectral::implementation::standard_rounding_control{},
				[&]() -> std::expected<Real, general_disc::Failure> {
					using Interval = quest_qsvt::intervals::interval<Real>;
					auto const sum = *taylor_upper + Interval::point(tail_upper);
					if (sum.is_empty() || !std::isfinite(sum.upper_unchecked())) {
						return std::unexpected(
								general_disc::Failure::OutwardArithmeticFailure);
					}
					return sum.upper_unchecked();
				});
		if (!combined) {
			return std::unexpected(map_failure(combined.error()));
		}
		auto const range_upper = std::min(*combined, global_upper);
		if (!std::isfinite(sample_lower) || sample_lower < Real{} ||
		    sample_lower > range_upper) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		return Arc<Real>{cell, boundary->boundary_point(), sample_lower,
		                 range_upper, false};
	}

	GeneralArcEvaluator() = delete;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
class PendingChild final {
 public:
	[[nodiscard]] auto arc() const noexcept -> Arc<Real> const& { return arc_; }
	[[nodiscard]] auto parent_id() const noexcept -> std::size_t {
		return parent_id_;
	}
	[[nodiscard]] auto ordinal() const noexcept -> std::size_t {
		return ordinal_;
	}

 private:
	PendingChild(Arc<Real> arc, std::size_t parent_id, std::size_t ordinal)
			: arc_{std::move(arc)}, parent_id_{parent_id}, ordinal_{ordinal} {}

	Arc<Real> arc_;
	std::size_t parent_id_{};
	std::size_t ordinal_{};

	friend class GeneralInitialCoverBuilder<Real>;
	friend class GeneralDirectCoverBuilder<Real>;
	friend class general_disc::GeneralCoverCommitter<Real>;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
class PendingIndexedGrowth;

template <quest_qsvt::intervals::production_interval_endpoint Real>
class IndexedCover final {
 public:
	using ArcBuffer = spectral::implementation::ExactBuffer<Arc<Real>>;
	using IdBuffer = spectral::implementation::ExactBuffer<std::size_t>;

	IndexedCover(IndexedCover const&) = delete;
	auto operator=(IndexedCover const&) -> IndexedCover& = delete;
	IndexedCover(IndexedCover&&) noexcept = default;
	auto operator=(IndexedCover&&) noexcept -> IndexedCover& = default;

	[[nodiscard]] static auto create(ArcBuffer arcs, IdBuffer heap_order)
			-> std::expected<IndexedCover, SupNormFailure> {
		auto const size = arcs.size();
		if (size == 0 || heap_order.size() != size || arcs.capacity() != size ||
		    heap_order.capacity() != size) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}

		for (auto& arc : arcs) {
			if (!valid_arc(arc)) {
				return std::unexpected(SupNormFailure::InvalidEnclosure);
			}
			arc.heap_position_ = size;
		}
		for (auto position = std::size_t{}; position < size; ++position) {
			auto const id = heap_order[position];
			if (id >= size || arcs[id].heap_position_ != size) {
				return std::unexpected(SupNormFailure::InvalidEnclosure);
			}
			arcs[id].heap_position_ = position;
		}

		for (auto id = std::size_t{}; id < size; ++id) {
			heap_order[id] = id;
		}
		auto result = IndexedCover{std::move(arcs), std::move(heap_order)};
		result.build_canonical_heap();
		result.refresh_initial_best_id();
		if (!result.valid_heap()) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		return result;
	}

	[[nodiscard]] auto arcs() const noexcept -> std::span<Arc<Real> const> {
		return arcs_.span();
	}
	[[nodiscard]] auto heap_order() const noexcept
			-> std::span<std::size_t const> {
		return heap_order_.span();
	}
	[[nodiscard]] auto size() const noexcept -> std::size_t {
		return arcs_.size();
	}
	[[nodiscard]] auto arc_capacity() const noexcept -> std::size_t {
		return arcs_.capacity();
	}
	[[nodiscard]] auto heap_capacity() const noexcept -> std::size_t {
		return heap_order_.capacity();
	}
	[[nodiscard]] auto top_id() const noexcept -> std::size_t {
		return heap_order_.front();
	}
	[[nodiscard]] auto best_id() const noexcept -> std::size_t {
		return initial_best_id_.value_or(size());
	}

	[[nodiscard]] auto higher_priority_id(std::size_t left,
	                                      std::size_t right) const noexcept
			-> bool {
		auto const& left_arc = arcs_[left];
		auto const& right_arc = arcs_[right];
		if (left_arc.range_upper_ != right_arc.range_upper_) {
			return left_arc.range_upper_ > right_arc.range_upper_;
		}
		if (left_arc.cell_.lineage() != right_arc.cell_.lineage()) {
			return left_arc.cell_.lineage() < right_arc.cell_.lineage();
		}
		return left < right;
	}

	[[nodiscard]] auto prepare_growth(std::size_t arc_capacity,
	                                  std::size_t heap_capacity) const
			-> std::expected<PendingIndexedGrowth<Real>, SupNormFailure>;

	[[nodiscard]] auto valid_growth(
			PendingIndexedGrowth<Real> const& growth) const noexcept -> bool;

 private:
	IndexedCover(ArcBuffer arcs, IdBuffer heap_order)
			: arcs_{std::move(arcs)}, heap_order_{std::move(heap_order)} {}

	[[nodiscard]] static auto valid_arc(Arc<Real> const& arc) noexcept -> bool {
		return general_disc::implementation::finite(arc.physical_point_) &&
		       std::isfinite(arc.sample_lower_) &&
		       std::isfinite(arc.range_upper_) && arc.sample_lower_ >= Real{} &&
		       arc.sample_lower_ <= arc.range_upper_;
	}

	auto sift_down(std::size_t position) noexcept -> void {
		for (;;) {
			auto const left = (2 * position) + 1;
			if (left >= heap_order_.size()) {
				return;
			}
			auto const right = left + 1;
			auto best = left;
			if (right < heap_order_.size() &&
			    higher_priority_id(heap_order_[right], heap_order_[left])) {
				best = right;
			}
			if (!higher_priority_id(heap_order_[best], heap_order_[position])) {
				return;
			}
			std::swap(heap_order_[best], heap_order_[position]);
			position = best;
		}
	}

	auto refresh_positions() noexcept -> void {
		for (auto position = std::size_t{}; position < heap_order_.size();
		     ++position) {
			arcs_[heap_order_[position]].heap_position_ = position;
		}
	}

	auto swap_heap_positions(std::size_t left, std::size_t right) noexcept
			-> void {
		std::swap(heap_order_[left], heap_order_[right]);
		arcs_[heap_order_[left]].heap_position_ = left;
		arcs_[heap_order_[right]].heap_position_ = right;
	}

	auto sift_down_indexed(std::size_t position) noexcept -> void {
		for (;;) {
			auto const left = (2 * position) + 1;
			if (left >= heap_order_.size()) {
				return;
			}
			auto const right = left + 1;
			auto best = left;
			if (right < heap_order_.size() &&
			    higher_priority_id(heap_order_[right], heap_order_[left])) {
				best = right;
			}
			if (!higher_priority_id(heap_order_[best], heap_order_[position])) {
				return;
			}
			swap_heap_positions(best, position);
			position = best;
		}
	}

	auto sift_up_indexed(std::size_t position) noexcept -> void {
		while (position != 0) {
			auto const parent = (position - 1) / 2;
			if (!higher_priority_id(heap_order_[position], heap_order_[parent])) {
				return;
			}
			swap_heap_positions(position, parent);
			position = parent;
		}
	}

	auto commit_top_split(Arc<Real>&& left, Arc<Real>&& right) noexcept -> void {
		auto const parent_id = heap_order_.front();
		arcs_[parent_id] = std::move(left);
		sift_down_indexed(0);

		auto const right_id = arcs_.size();
		arcs_.emplace_back_unchecked(std::move(right));
		heap_order_.emplace_back_unchecked(right_id);
		arcs_[right_id].heap_position_ = heap_order_.size() - 1;
		sift_up_indexed(arcs_[right_id].heap_position_);
	}

	auto build_canonical_heap() noexcept -> void {
		for (auto end = heap_order_.size() / 2; end != 0; --end) {
			sift_down(end - 1);
		}
		refresh_positions();
	}

	auto refresh_initial_best_id() noexcept -> void {
		initial_best_id_ = 0;
		for (auto id = std::size_t{1}; id < arcs_.size(); ++id) {
			auto const best_id = *initial_best_id_;
			if (arcs_[id].sample_lower_ > arcs_[best_id].sample_lower_ ||
			    (arcs_[id].sample_lower_ == arcs_[best_id].sample_lower_ &&
			     (arcs_[id].cell_.lineage() < arcs_[best_id].cell_.lineage() ||
			      (arcs_[id].cell_.lineage() == arcs_[best_id].cell_.lineage() &&
			       id < best_id)))) {
				initial_best_id_ = id;
			}
		}
	}

	[[nodiscard]] auto consume_initial_best_id() noexcept
			-> std::optional<std::size_t> {
		return std::exchange(initial_best_id_, std::nullopt);
	}

	[[nodiscard]] auto valid_heap() const noexcept -> bool {
		if (arcs_.empty() || heap_order_.size() != arcs_.size() ||
		    (initial_best_id_ && *initial_best_id_ >= arcs_.size())) {
			return false;
		}
		for (auto position = std::size_t{}; position < heap_order_.size();
		     ++position) {
			auto const id = heap_order_[position];
			if (id >= arcs_.size() || arcs_[id].heap_position_ != position) {
				return false;
			}
			if (position != 0 &&
			    higher_priority_id(id, heap_order_[(position - 1) / 2])) {
				return false;
			}
			if (initial_best_id_ &&
			    (arcs_[id].sample_lower_ > arcs_[*initial_best_id_].sample_lower_ ||
			     (arcs_[id].sample_lower_ == arcs_[*initial_best_id_].sample_lower_ &&
			      (arcs_[id].cell_.lineage() <
			           arcs_[*initial_best_id_].cell_.lineage() ||
			       (arcs_[id].cell_.lineage() ==
			            arcs_[*initial_best_id_].cell_.lineage() &&
			        id < *initial_best_id_))))) {
				return false;
			}
		}
		return true;
	}

	ArcBuffer arcs_;
	IdBuffer heap_order_;
	std::optional<std::size_t> initial_best_id_;

	friend class GeneralCoverTestAccess<Real>;
	friend class GeneralInitialCoverBuilder<Real>;
	friend class GeneralDirectCoverBuilder<Real>;
	friend class general_disc::GeneralCoverCommitter<Real>;
	friend class PendingIndexedGrowth<Real>;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
class PendingIndexedGrowth final {
 public:
	PendingIndexedGrowth(PendingIndexedGrowth const&) = delete;
	auto operator=(PendingIndexedGrowth const&) -> PendingIndexedGrowth& = delete;
	PendingIndexedGrowth(PendingIndexedGrowth&&) noexcept = default;
	auto operator=(PendingIndexedGrowth&&) noexcept
			-> PendingIndexedGrowth& = default;

 private:
	PendingIndexedGrowth(IndexedCover<Real> const* source,
	                     Arc<Real> const* source_arcs,
	                     std::size_t const* source_heap,
	                     std::size_t source_size,
	                     typename IndexedCover<Real>::ArcBuffer arcs,
	                     typename IndexedCover<Real>::IdBuffer heap_order)
			: source_{source},
				source_arcs_{source_arcs},
				source_heap_{source_heap},
				source_size_{source_size},
				arcs_{std::move(arcs)},
				heap_order_{std::move(heap_order)} {}

	IndexedCover<Real> const* source_{};
	Arc<Real> const* source_arcs_{};
	std::size_t const* source_heap_{};
	std::size_t source_size_{};
	typename IndexedCover<Real>::ArcBuffer arcs_;
	typename IndexedCover<Real>::IdBuffer heap_order_;

	friend class IndexedCover<Real>;
	friend class general_disc::GeneralCoverCommitter<Real>;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
auto IndexedCover<Real>::prepare_growth(std::size_t arc_capacity,
                                        std::size_t heap_capacity) const
		-> std::expected<PendingIndexedGrowth<Real>, SupNormFailure> {
	if (arc_capacity < size() || heap_capacity < size()) {
		return std::unexpected(SupNormFailure::InvalidEnclosure);
	}
	auto copied_arcs = ArcBuffer::copy_with_capacity(arcs(), arc_capacity);
	auto copied_heap = IdBuffer::copy_with_capacity(heap_order(), heap_capacity);
	if (!copied_arcs || !copied_heap) {
		return std::unexpected(adaptive_engine::map_failure(
				!copied_arcs ? copied_arcs.error() : copied_heap.error()));
	}
	return PendingIndexedGrowth<Real>{
			this,   arcs().data(),           heap_order().data(),
			size(), std::move(*copied_arcs), std::move(*copied_heap)};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
auto IndexedCover<Real>::valid_growth(
		PendingIndexedGrowth<Real> const& growth) const noexcept -> bool {
	return growth.source_ == this && growth.source_arcs_ == arcs().data() &&
	       growth.source_heap_ == heap_order().data() &&
	       growth.source_size_ == size() && growth.arcs_.size() == size() &&
	       growth.heap_order_.size() == size() &&
	       growth.arcs_.capacity() >= size() &&
	       growth.heap_order_.capacity() >= size();
}

[[nodiscard]] inline auto grown_capacity(std::size_t current,
                                         std::size_t required)
		-> std::expected<std::size_t, SupNormFailure> {
	if (required <= current) {
		return current;
	}
	auto const increment = std::max(std::size_t{1}, current / 2);
	if (increment > std::numeric_limits<std::size_t>::max() - current) {
		return required;
	}
	return std::max(required, current + increment);
}

[[nodiscard]] inline auto map_failure(general_disc::Failure failure)
		-> SupNormFailure {
	switch (failure) {
		case general_disc::Failure::InvalidInput:
			return SupNormFailure::InvalidEnclosure;
		case general_disc::Failure::InvalidSupport:
			return SupNormFailure::InvalidSupport;
		case general_disc::Failure::NonFiniteCoefficient:
			return SupNormFailure::NonFiniteCoefficient;
		case general_disc::Failure::DirectedRoundingFailure:
			return SupNormFailure::DirectedRoundingFailure;
		case general_disc::Failure::OutwardArithmeticFailure:
		case general_disc::Failure::NonPositiveDiscDistance:
		case general_disc::Failure::NeedsSubdivision:
			return SupNormFailure::OutwardArithmeticFailure;
		case general_disc::Failure::ResourceOverflow:
			return SupNormFailure::AccountingOverflow;
		case general_disc::Failure::AllocationFailure:
			return SupNormFailure::AllocationFailure;
	}
	return SupNormFailure::InvalidEnclosure;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
class NativeBaselineGapAuthority final {
 public:
	NativeBaselineGapAuthority(NativeBaselineGapAuthority const&) = delete;
	auto operator=(NativeBaselineGapAuthority const&)
			-> NativeBaselineGapAuthority& = delete;
	NativeBaselineGapAuthority(NativeBaselineGapAuthority&& other) noexcept
			: binding_{std::move(other.binding_)} {
		other.binding_.reset();
	}
	auto operator=(NativeBaselineGapAuthority&& other) noexcept
			-> NativeBaselineGapAuthority& {
		if (this != &other) {
			binding_ = std::move(other.binding_);
			other.binding_.reset();
		}
		return *this;
	}

	[[nodiscard]] static auto create(Real lower_bound,
	                                 Real upper_bound,
	                                 SupNormConfig<Real> const& config)
			-> std::expected<NativeBaselineGapAuthority, SupNormFailure> {
		auto gap =
				SupNormGapCertificate<Real>::create(lower_bound, upper_bound, config);
		if (!gap) {
			return std::unexpected(gap.error());
		}
		return NativeBaselineGapAuthority{
				Binding{lower_bound, upper_bound, config, std::move(*gap)}};
	}

	[[nodiscard]] auto bound_to(Real lower_bound,
	                            Real upper_bound,
	                            SupNormConfig<Real> const& config) const noexcept
			-> bool {
		return binding_ && binding_->lower_bound == lower_bound &&
		       binding_->upper_bound == upper_bound &&
		       general_disc::same_general_config(binding_->config, config);
	}

	[[nodiscard]] auto certified() const noexcept -> bool {
		return binding_ && binding_->gap.certified();
	}

	[[nodiscard]] auto consume(Real lower_bound,
	                           Real upper_bound,
	                           SupNormConfig<Real> const& config) && -> std::
			expected<SupNormGapCertificate<Real>, SupNormFailure> {
		if (!bound_to(lower_bound, upper_bound, config)) {
			binding_.reset();
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto gap = std::move(binding_->gap);
		binding_.reset();
		return gap;
	}

 private:
	struct Binding {
		Real lower_bound;
		Real upper_bound;
		SupNormConfig<Real> config;
		SupNormGapCertificate<Real> gap;
	};

	explicit NativeBaselineGapAuthority(Binding binding)
			: binding_{std::move(binding)} {}

	std::optional<Binding> binding_;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
struct NativeBaseline final {
	NativeBaseline(Real lower,
	               Real upper,
	               SupNormWitness<Real> sealed_witness,
	               NativeBaselineGapAuthority<Real> authority,
	               general_disc::GeneralLedgerSnapshot sealed_snapshot)
			: lower_bound{lower},
				upper_bound{upper},
				witness{std::move(sealed_witness)},
				pending_gap{std::move(authority)},
				snapshot{sealed_snapshot} {}
	NativeBaseline(NativeBaseline const&) = delete;
	auto operator=(NativeBaseline const&) -> NativeBaseline& = delete;
	NativeBaseline(NativeBaseline&&) noexcept = default;
	auto operator=(NativeBaseline&&) noexcept -> NativeBaseline& = default;

	Real lower_bound{};
	Real upper_bound{};
	SupNormWitness<Real> witness;
	NativeBaselineGapAuthority<Real> pending_gap;
	general_disc::GeneralLedgerSnapshot snapshot;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
class PreparedGeneralProblem final {
 public:
	PreparedGeneralProblem(PreparedGeneralProblem const&) = delete;
	auto operator=(PreparedGeneralProblem const&)
			-> PreparedGeneralProblem& = delete;
	PreparedGeneralProblem(PreparedGeneralProblem&&) noexcept = default;
	auto operator=(PreparedGeneralProblem&&) noexcept
			-> PreparedGeneralProblem& = default;

	[[nodiscard]] auto source_owner() const noexcept
			-> std::shared_ptr<CertifiedDiscNormInputState<Real> const> const& {
		return source_;
	}
	[[nodiscard]] auto working_coefficients() const noexcept
			-> std::span<ComplexRectangle<Real> const> {
		return working_.coefficients();
	}
	[[nodiscard]] auto preparation_certificate() const noexcept
			-> general_disc::GeneralEvidenceCertificate<Real> const& {
		return certificate_;
	}
	[[nodiscard]] auto geometry() const noexcept -> GeometryContext<Real> const& {
		return geometry_;
	}
	[[nodiscard]] auto native_lower_bound() const noexcept -> Real {
		return baseline_.lower_bound;
	}
	[[nodiscard]] auto native_upper_bound() const noexcept -> Real {
		return baseline_.upper_bound;
	}

 private:
	PreparedGeneralProblem(
			std::shared_ptr<CertifiedDiscNormInputState<Real> const> source,
			general_disc::TrimmedWorkingPolynomial<Real> working,
			general_disc::GeneralEvidenceCertificate<Real> certificate,
			NativeBaseline<Real> baseline,
			GeometryContext<Real> geometry)
			: source_{std::move(source)},
				working_{std::move(working)},
				certificate_{std::move(certificate)},
				baseline_{std::move(baseline)},
				geometry_{std::move(geometry)} {}

	std::shared_ptr<CertifiedDiscNormInputState<Real> const> source_;
	general_disc::TrimmedWorkingPolynomial<Real> working_;
	general_disc::GeneralEvidenceCertificate<Real> certificate_;
	NativeBaseline<Real> baseline_;
	GeometryContext<Real> geometry_;

	friend class GeneralCoverTestAccess<Real>;
	friend class GeneralInitialCoverBuilder<Real>;
	friend class general_disc::GeneralCoverCommitter<Real>;
	template <quest_qsvt::intervals::production_interval_endpoint R>
	friend auto stage_general_preparation(
			std::shared_ptr<CertifiedDiscNormInputState<R> const>,
			DiscNormSourceMetadata<R> const&,
			DiscNormWorkLedger*,
			SupNormConfig<R> const&)
			-> std::expected<
					std::variant<PreparedGeneralProblem<R>,
	                     std::shared_ptr<SupNormEnclosureState<R> const>>,
					SupNormFailure>;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
using GeneralPreparationOutcome =
		std::variant<PreparedGeneralProblem<Real>,
                 std::shared_ptr<SupNormEnclosureState<Real> const>>;

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto make_native_baseline(
		DiscNormPolynomialVariant<Real> const& polynomial,
		DiscNormSourceMetadata<Real> const& source,
		std::complex<Real> center,
		Real radius,
		SupNormConfig<Real> const& config,
		DiscNormWorkLedger* ledger)
		-> std::expected<NativeBaseline<Real>, SupNormFailure> {
	auto const full_source =
			PreparedTail<Real>{source.nonzero_support, 0, Real{}, Real{}};
	auto upper = native_disc_upper_bound(
			polynomial, full_source, center, radius, config, ledger,
			NativeDiscCoefficientSelection::retain_full_source);
	if (!upper) {
		return std::unexpected(upper.error());
	}
	auto point_value = std::visit(
			[&](auto const& source_polynomial) {
				return evaluate_native_at_point(source_polynomial, center,
		                                    source.nonzero_support);
			},
			polynomial);
	if (!point_value) {
		return std::unexpected(point_value.error());
	}
	auto point_magnitude = rectangular::magnitude(*point_value);
	if (!point_magnitude) {
		return std::unexpected(point_magnitude.error());
	}
	auto point_charged = charge_interval_operations(ledger);
	if (!point_charged) {
		return std::unexpected(point_charged.error());
	}
	if ((source.basis == Basis::Monomial || source.basis == Basis::Laurent) &&
	    source.nonzero_support) {
		auto const first = source.nonzero_support->first_exponent();
		if (first != 0) {
			auto const magnitude = static_cast<std::uint64_t>(
					first > 0 ? static_cast<std::int64_t>(first)
										: -static_cast<std::int64_t>(first));
			auto power_work = power_multiplication_work(magnitude);
			if (!power_work) {
				return std::unexpected(power_work.error());
			}
			auto charged = charge_interval_operations(ledger, *power_work);
			if (!charged) {
				return std::unexpected(charged.error());
			}
			if (first < 0) {
				charged = charge_interval_operations(ledger);
				if (!charged) {
					return std::unexpected(charged.error());
				}
			}
		}
	}
	auto point_recurrence = native_point_recurrence_steps(source);
	if (!point_recurrence) {
		return std::unexpected(point_recurrence.error());
	}
	auto scans = report_validation::checked_sum(
			std::array{source.coefficient_count, upper->coefficient_scans});
	auto recurrence = report_validation::checked_sum(
			std::array{*point_recurrence, upper->recurrence_steps});
	if (!scans || !recurrence) {
		return std::unexpected(!scans ? scans.error() : recurrence.error());
	}
	auto total = report_validation::checked_sum(
			std::array{*scans, *recurrence, std::size_t{1},
	               ledger->interval_operations, ledger->exact_geometry_proofs});
	if (!total) {
		return std::unexpected(total.error());
	}
	auto const lower = point_magnitude->lower_unchecked();
	if (!std::isfinite(lower) || !std::isfinite(upper->upper_bound) ||
	    lower < Real{} || lower > upper->upper_bound) {
		return std::unexpected(SupNormFailure::InvalidEnclosure);
	}
	auto pending_gap = NativeBaselineGapAuthority<Real>::create(
			lower, upper->upper_bound, config);
	if (!pending_gap) {
		return std::unexpected(pending_gap.error());
	}
	return NativeBaseline<Real>{
			lower, upper->upper_bound,
			SupNormWitness<Real>::center_point(rectangular::point(center), center,
	                                       lower),
			std::move(*pending_gap),
			general_disc::GeneralLedgerSnapshot{
					.work = {.total_work_units = *total,
	                 .coefficient_scans = *scans,
	                 .native_recurrence_steps = *recurrence,
	                 .point_evaluations = 1,
	                 .interval_operations = ledger->interval_operations,
	                 .exact_geometry_proofs = ledger->exact_geometry_proofs},
					.memory = {.source_coefficient_payload_bytes =
	                       source.coefficient_payload_bytes},
					.stage = general_disc::GeneralStage::NativeBaseline}};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto make_unapplied_tail(SupNormConfig<Real> const& config)
		-> SupNormTailEvidence<Real> {
	return {config.tail_policy(),
	        config.coefficient_threshold(),
	        false,
	        0,
	        Real{},
	        Real{}};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto make_native_fingerprint(
		DiscNormSourceMetadata<Real> const& source,
		std::complex<Real> center,
		Real radius,
		SupNormConfig<Real> const& config)
		-> std::expected<general_disc::GeneralFingerprint<Real>, SupNormFailure> {
	if (source.coefficient_count == 0) {
		return std::unexpected(SupNormFailure::InvalidSupport);
	}
	return general_disc::GeneralFingerprint<Real>{
			center,
			radius,
			config,
			SupNormSupportEvidence<Real>{
					source.basis, source.basis, source.parameters, source.allocated_range,
					source.nonzero_support, std::nullopt, source.nonzero_support},
			make_unapplied_tail(config),
			source.coefficient_count,
			0,
			0,
			general_disc::GeneralPreparationScope::NativeOnly,
			source.coefficient_payload_bytes,
			0,
			0};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto make_conversion_fingerprint(
		DiscNormSourceMetadata<Real> const& source,
		std::complex<Real> center,
		Real radius,
		SupNormConfig<Real> const& config)
		-> std::expected<general_disc::GeneralFingerprint<Real>, SupNormFailure> {
	using Rectangle = ComplexRectangle<Real>;
	auto const count = source.coefficient_count;
	if (count == 0 ||
	    count > std::numeric_limits<std::size_t>::max() / sizeof(Rectangle)) {
		return std::unexpected(SupNormFailure::AccountingOverflow);
	}
	auto const prepared =
			general_disc::implementation::conversion_peak_bytes<Real>(source.basis,
	                                                              count);
	if (!prepared) {
		return std::unexpected(SupNormFailure::AccountingOverflow);
	}
	return general_disc::GeneralFingerprint<Real>{
			center,
			radius,
			config,
			SupNormSupportEvidence<Real>{
					source.basis, source.basis, source.parameters, source.allocated_range,
					source.nonzero_support, std::nullopt, source.nonzero_support},
			make_unapplied_tail(config),
			count,
			count,
			count,
			general_disc::GeneralPreparationScope::ConversionOnly,
			source.coefficient_payload_bytes,
			count * sizeof(Rectangle),
			*prepared};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto make_trim_fingerprint(
		DiscNormSourceMetadata<Real> const& source,
		std::complex<Real> center,
		Real radius,
		SupNormConfig<Real> const& config,
		Basis working_basis,
		std::optional<CoefficientSupport> converted_support,
		std::optional<CoefficientSupport> retained_support,
		std::size_t active_span,
		SupNormTailEvidence<Real> tail)
		-> std::expected<general_disc::GeneralFingerprint<Real>, SupNormFailure> {
	using Rectangle = ComplexRectangle<Real>;
	auto const count = source.coefficient_count;
	if (count == 0 ||
	    count > std::numeric_limits<std::size_t>::max() / sizeof(Rectangle)) {
		return std::unexpected(SupNormFailure::AccountingOverflow);
	}
	auto const prepared =
			general_disc::implementation::preparation_peak_bytes<Real>(
					source.basis, count, active_span,
					general_disc::GeneralPreparationScope::ConversionAndTrim);
	if (!prepared) {
		return std::unexpected(SupNormFailure::AccountingOverflow);
	}
	return general_disc::GeneralFingerprint<Real>{
			center,
			radius,
			config,
			SupNormSupportEvidence<Real>{
					source.basis, working_basis, source.parameters,
					source.allocated_range, source.nonzero_support,
					std::move(converted_support), std::move(retained_support)},
			std::move(tail),
			count,
			count,
			active_span,
			general_disc::GeneralPreparationScope::ConversionAndTrim,
			source.coefficient_payload_bytes,
			count * sizeof(Rectangle),
			*prepared};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto finalize_native_completion(
		NativeBaseline<Real> baseline,
		general_disc::GeneralFingerprint<Real> fingerprint)
		-> std::expected<std::shared_ptr<SupNormEnclosureState<Real> const>,
                     SupNormFailure> {
	auto const replay = GeneralCandidateReplayMetadata<Real>{
			.source_coefficient_capacity = fingerprint.source_coefficient_capacity(),
			.working_coefficient_capacity =
					fingerprint.working_coefficient_capacity(),
			.working_active_span = fingerprint.working_active_span(),
			.preparation_scope = fingerprint.preparation_scope(),
			.source_coefficient_payload_bytes =
					fingerprint.source_coefficient_payload_bytes(),
			.working_coefficient_payload_bytes =
					fingerprint.working_coefficient_payload_bytes(),
			.prepared_coefficient_peak_bytes =
					fingerprint.prepared_coefficient_peak_bytes()};
	auto const support = fingerprint.support();
	auto const tail = fingerprint.tail();
	auto const config = fingerprint.config();
	if (!baseline.pending_gap.bound_to(baseline.lower_bound, baseline.upper_bound,
	                                   config) ||
	    !baseline.pending_gap.certified()) {
		return std::unexpected(SupNormFailure::InvalidEnclosure);
	}
	auto certificate =
			general_disc::GeneralWorkingFactory<Real>::native_completion(
					std::move(fingerprint), baseline.snapshot);
	if (!certificate) {
		return std::unexpected(certificate.error());
	}
	auto gap = std::move(baseline.pending_gap)
	               .consume(baseline.lower_bound, baseline.upper_bound, config);
	if (!gap) {
		return std::unexpected(gap.error());
	}
	auto reported = certificate->report_base_snapshot();
	if (reported.work.total_work_units >
	        std::numeric_limits<std::size_t>::max() - 3 ||
	    reported.work.interval_operations >
	        std::numeric_limits<std::size_t>::max() - 3) {
		return std::unexpected(SupNormFailure::AccountingOverflow);
	}
	reported.work.total_work_units += 3;
	reported.work.interval_operations += 3;
	auto const report_view = general_disc::GeneralReportView<Real>{
			.lower_bound = baseline.lower_bound,
			.upper_bound = baseline.upper_bound,
			.rigor = SupNormRigor::OutwardRounded,
			.termination = SupNormTermination::CertifiedTolerance,
			.witness = &baseline.witness,
			.gap_certificate = &*gap};
	auto finalized = general_disc::GeneralReportFinalizer<Real>::finalize(
			*certificate, reported, report_view);
	if (!finalized) {
		return std::unexpected(finalized.error());
	}
	return make_validated_enclosure_state(SupNormEnclosureCandidate<Real>{
			.lower_bound = baseline.lower_bound,
			.upper_bound = baseline.upper_bound,
			.center = finalized->fingerprint().center(),
			.radius = finalized->fingerprint().radius(),
			.rigor = SupNormRigor::OutwardRounded,
			.termination = SupNormTermination::CertifiedTolerance,
			.analytic_method = std::nullopt,
			.support = support,
			.tail = tail,
			.witness = baseline.witness,
			.work = SupNormWork{reported.work},
			.memory = SupNormMemoryEvidence{reported.memory},
			.resource_evidence = std::nullopt,
			.gap_certificate = std::move(*gap),
			.adaptive_certificate = std::nullopt,
			.general_certificate = std::move(*finalized),
			.general_replay = replay,
			.config = config});
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto finalize_rejected_preparation(
		NativeBaseline<Real> baseline,
		general_disc::GeneralFingerprint<Real> fingerprint,
		general_disc::GeneralActionPlan plan,
		general_disc::GeneralLedgerSnapshot retained,
		general_disc::GeneralLedgerSnapshot prospective,
		SupNormResourceEvidence resource)
		-> std::expected<std::shared_ptr<SupNormEnclosureState<Real> const>,
                     SupNormFailure> {
	auto const replay = GeneralCandidateReplayMetadata<Real>{
			.source_coefficient_capacity = fingerprint.source_coefficient_capacity(),
			.working_coefficient_capacity =
					fingerprint.working_coefficient_capacity(),
			.working_active_span = fingerprint.working_active_span(),
			.preparation_scope = fingerprint.preparation_scope(),
			.source_coefficient_payload_bytes =
					fingerprint.source_coefficient_payload_bytes(),
			.working_coefficient_payload_bytes =
					fingerprint.working_coefficient_payload_bytes(),
			.prepared_coefficient_peak_bytes =
					fingerprint.prepared_coefficient_peak_bytes()};
	auto const support = fingerprint.support();
	auto const tail = fingerprint.tail();
	auto const config = fingerprint.config();
	if (!baseline.pending_gap.bound_to(baseline.lower_bound, baseline.upper_bound,
	                                   config) ||
	    baseline.pending_gap.certified()) {
		return std::unexpected(SupNormFailure::InvalidEnclosure);
	}
	auto certificate =
			general_disc::GeneralWorkingFactory<Real>::rejected_preparation(
					std::move(fingerprint), std::move(plan), retained, prospective,
					general_disc::snapshot_general_resource(resource));
	if (!certificate) {
		return std::unexpected(certificate.error());
	}
	auto gap = std::move(baseline.pending_gap)
	               .consume(baseline.lower_bound, baseline.upper_bound, config);
	if (!gap) {
		return std::unexpected(gap.error());
	}
	auto reported = certificate->report_base_snapshot();
	if (reported.work.total_work_units >
	        std::numeric_limits<std::size_t>::max() - 3 ||
	    reported.work.interval_operations >
	        std::numeric_limits<std::size_t>::max() - 3) {
		return std::unexpected(SupNormFailure::AccountingOverflow);
	}
	reported.work.total_work_units += 3;
	reported.work.interval_operations += 3;
	auto const report_view = general_disc::GeneralReportView<Real>{
			.lower_bound = baseline.lower_bound,
			.upper_bound = baseline.upper_bound,
			.rigor = SupNormRigor::OutwardRounded,
			.termination =
					general_disc::general_resource_termination(resource.kind()),
			.witness = &baseline.witness,
			.gap_certificate = &*gap};
	auto finalized = general_disc::GeneralReportFinalizer<Real>::finalize(
			*certificate, reported, report_view);
	if (!finalized) {
		return std::unexpected(finalized.error());
	}
	return make_validated_enclosure_state(SupNormEnclosureCandidate<Real>{
			.lower_bound = baseline.lower_bound,
			.upper_bound = baseline.upper_bound,
			.center = finalized->fingerprint().center(),
			.radius = finalized->fingerprint().radius(),
			.rigor = SupNormRigor::OutwardRounded,
			.termination = report_view.termination,
			.analytic_method = std::nullopt,
			.support = support,
			.tail = tail,
			.witness = baseline.witness,
			.work = SupNormWork{reported.work},
			.memory = SupNormMemoryEvidence{reported.memory},
			.resource_evidence = std::move(resource),
			.gap_certificate = std::move(*gap),
			.adaptive_certificate = std::nullopt,
			.general_certificate = std::move(*finalized),
			.general_replay = replay,
			.config = config});
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto same_source_metadata(
		DiscNormSourceMetadata<Real> const& left,
		DiscNormSourceMetadata<Real> const& right) noexcept -> bool {
	auto const same_sole =
			left.sole_nonzero_coefficient.has_value() ==
					right.sole_nonzero_coefficient.has_value() &&
			(!left.sole_nonzero_coefficient ||
	     *left.sole_nonzero_coefficient == *right.sole_nonzero_coefficient);
	return left.basis == right.basis &&
	       general_disc::same_general_parameters(left.parameters,
	                                             right.parameters) &&
	       general_disc::same_general_range(left.allocated_range,
	                                        right.allocated_range) &&
	       general_disc::same_general_support_range(left.nonzero_support,
	                                                right.nonzero_support) &&
	       same_sole &&
	       left.coefficient_payload_bytes == right.coefficient_payload_bytes &&
	       left.coefficient_count == right.coefficient_count;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto valid_source_metadata(
		CertifiedDiscNormInputState<Real> const& owner,
		DiscNormSourceMetadata<Real> const& cached,
		DiscNormSourceMetadata<Real> const& rescanned) noexcept -> bool {
	return same_source_metadata(cached, rescanned) &&
	       owner.center == owner.center && std::isfinite(owner.center.real()) &&
	       std::isfinite(owner.center.imag()) && std::isfinite(owner.radius) &&
	       owner.radius >= Real{} &&
	       general_disc::same_general_range(owner.source_allocated_range,
	                                        rescanned.allocated_range) &&
	       general_disc::same_general_support_range(owner.source_nonzero_support,
	                                                rescanned.nonzero_support) &&
	       owner.source_coefficient_payload_bytes ==
	           rescanned.coefficient_payload_bytes;
}

[[nodiscard]] inline auto advance_general_ledger(
		DiscNormWorkLedger* ledger,
		general_disc::GeneralLedgerSnapshot const& target)
		-> std::expected<void, SupNormFailure> {
	if (!ledger || ledger->coefficient_scans > target.work.coefficient_scans ||
	    ledger->interval_operations > target.work.interval_operations ||
	    ledger->exact_geometry_proofs > target.work.exact_geometry_proofs) {
		return std::unexpected(SupNormFailure::InvalidEnclosure);
	}
	auto scans = ledger->add_coefficient_scans(target.work.coefficient_scans -
	                                           ledger->coefficient_scans);
	auto intervals = ledger->add_interval_operations(
			target.work.interval_operations - ledger->interval_operations);
	auto proofs = ledger->add_exact_geometry_proofs(
			target.work.exact_geometry_proofs - ledger->exact_geometry_proofs);
	return !scans       ? std::unexpected(scans.error())
	       : !intervals ? std::unexpected(intervals.error())
	       : !proofs    ? std::unexpected(proofs.error())
	                    : std::expected<void, SupNormFailure>{};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto stage_general_preparation(
		std::shared_ptr<CertifiedDiscNormInputState<Real> const> source_owner,
		DiscNormSourceMetadata<Real> const& source,
		DiscNormWorkLedger* ledger,
		SupNormConfig<Real> const& config)
		-> std::expected<
				std::variant<PreparedGeneralProblem<Real>,
                     std::shared_ptr<SupNormEnclosureState<Real> const>>,
				SupNormFailure> {
	if (!source_owner || !ledger) {
		return std::unexpected(SupNormFailure::InvalidEnclosure);
	}
	auto rescanned = rescan_disc_norm_source(source_owner->polynomial);
	if (!rescanned || !valid_source_metadata(*source_owner, source, *rescanned)) {
		return std::unexpected(rescanned ? SupNormFailure::InvalidSupport
		                                 : rescanned.error());
	}
	auto const center = source_owner->center;
	auto const radius = source_owner->radius;
	auto const prefix_coefficient_scans = ledger->coefficient_scans;
	auto baseline = make_native_baseline(source_owner->polynomial, *rescanned,
	                                     center, radius, config, ledger);
	if (!baseline) {
		return std::unexpected(baseline.error());
	}
	if (prefix_coefficient_scans >
	        std::numeric_limits<std::size_t>::max() -
	            baseline->snapshot.work.coefficient_scans ||
	    prefix_coefficient_scans > std::numeric_limits<std::size_t>::max() -
	                                   baseline->snapshot.work.total_work_units) {
		return std::unexpected(SupNormFailure::AccountingOverflow);
	}
	baseline->snapshot.work.coefficient_scans += prefix_coefficient_scans;
	baseline->snapshot.work.total_work_units += prefix_coefficient_scans;
	auto baseline_charged = advance_general_ledger(ledger, baseline->snapshot);
	if (!baseline_charged) {
		return std::unexpected(baseline_charged.error());
	}
	if (baseline->pending_gap.certified()) {
		auto native = make_native_fingerprint(*rescanned, center, radius, config);
		if (!native || !general_disc::valid_general_fingerprint(*native)) {
			return std::unexpected(native ? SupNormFailure::InvalidEnclosure
			                              : native.error());
		}
		auto report =
				finalize_native_completion(std::move(*baseline), std::move(*native));
		if (!report) {
			return std::unexpected(report.error());
		}
		return GeneralPreparationOutcome<Real>{std::in_place_index<1>,
		                                       std::move(*report)};
	}
	auto fingerprint =
			make_conversion_fingerprint(*rescanned, center, radius, config);
	if (!fingerprint || !general_disc::valid_general_fingerprint(*fingerprint)) {
		return std::unexpected(fingerprint ? SupNormFailure::InvalidEnclosure
		                                   : fingerprint.error());
	}
	auto plan = general_disc::GeneralWorkingFactory<
			Real>::conversion_and_classification();
	auto prospective = general_disc::implementation::expected_general_transition(
			general_disc::GeneralAction::PrepareWorking, *fingerprint, plan,
			baseline->snapshot);
	if (!prospective) {
		return std::unexpected(SupNormFailure::InvalidEnclosure);
	}
	auto selected = DiscNormResourceSelector::select_general_preparation(
			baseline->snapshot, *prospective, config);
	if (!selected) {
		return std::unexpected(selected.error());
	}
	if (std::holds_alternative<SupNormResourceEvidence>(*selected)) {
		auto const retained = baseline->snapshot;
		auto report = finalize_rejected_preparation(
				std::move(*baseline), std::move(*fingerprint), std::move(plan),
				retained, *prospective,
				std::get<SupNormResourceEvidence>(std::move(*selected)));
		if (!report) {
			return std::unexpected(report.error());
		}
		return GeneralPreparationOutcome<Real>{std::in_place_index<1>,
		                                       std::move(*report)};
	}
	auto converted = std::visit(
			[](auto const& source_polynomial)
					-> std::expected<general_disc::ConvertedWorkingPolynomial<Real>,
	                         general_disc::Failure> {
				return general_disc::outward_convert_to_working(source_polynomial);
			},
			source_owner->polynomial);
	if (!converted) {
		return std::unexpected(map_failure(converted.error()));
	}
	auto classified = general_disc::classify_working_coefficients(
			std::move(*converted), config.tail_policy(),
			config.coefficient_threshold());
	if (!classified) {
		return std::unexpected(map_failure(classified.error()));
	}
	auto trim = general_disc::trim_execution_plan(*classified, center, radius);
	if (!trim) {
		return std::unexpected(map_failure(trim.error()));
	}
	auto trim_fingerprint = make_trim_fingerprint(
			*rescanned, center, radius, config, classified->working_basis(),
			classified->converted_support(), classified->retained_support(),
			classified->active_span(), make_unapplied_tail(config));
	if (!trim_fingerprint ||
	    !general_disc::valid_general_fingerprint(*trim_fingerprint)) {
		return std::unexpected(trim_fingerprint ? SupNormFailure::InvalidEnclosure
		                                        : trim_fingerprint.error());
	}
	auto trim_plan = general_disc::GeneralWorkingFactory<Real>::trim_execution(
			general_disc::GeneralTrimExecutionPlan{
					.coefficient_scans = trim->coefficient_scans,
					.interval_operations = trim->interval_operations,
					.exact_geometry_proofs = trim->exact_geometry_proofs,
					.coefficient_peak_slots = trim->coefficient_peak_slots,
					.transition_index_bytes = trim->transition_index_bytes});
	auto prepared = general_disc::implementation::expected_general_transition(
			general_disc::GeneralAction::PrepareWorking, *trim_fingerprint, trim_plan,
			*prospective);
	if (!prepared) {
		return std::unexpected(SupNormFailure::InvalidEnclosure);
	}
	auto conversion_charged = advance_general_ledger(ledger, *prospective);
	if (!conversion_charged) {
		return std::unexpected(conversion_charged.error());
	}
	selected = DiscNormResourceSelector::select_general_preparation(
			*prospective, *prepared, config);
	if (!selected) {
		return std::unexpected(selected.error());
	}
	if (std::holds_alternative<SupNormResourceEvidence>(*selected)) {
		auto report = finalize_rejected_preparation(
				std::move(*baseline), std::move(*trim_fingerprint),
				std::move(trim_plan), *prospective, *prepared,
				std::get<SupNormResourceEvidence>(std::move(*selected)));
		if (!report) {
			return std::unexpected(report.error());
		}
		return GeneralPreparationOutcome<Real>{std::in_place_index<1>,
		                                       std::move(*report)};
	}
	auto trimmed = general_disc::execute_trim_working_coefficients(
			std::move(*classified), center, radius);
	if (!trimmed) {
		return std::unexpected(map_failure(trimmed.error()));
	}
	auto committed_fingerprint = make_trim_fingerprint(
			*rescanned, center, radius, config, trimmed->working_basis(),
			trimmed->converted_support(), trimmed->retained_support(),
			trimmed->coefficients().size(),
			SupNormTailEvidence<Real>{config.tail_policy(),
	                              config.coefficient_threshold(), true,
	                              trimmed->discarded_coefficient_count(),
	                              trimmed->discarded_l1_upper_bound(),
	                              trimmed->disc_weighted_upper_bound()});
	if (!committed_fingerprint ||
	    !general_disc::valid_general_fingerprint(*committed_fingerprint)) {
		return std::unexpected(committed_fingerprint
		                           ? SupNormFailure::InvalidEnclosure
		                           : committed_fingerprint.error());
	}
	auto certificate =
			general_disc::GeneralWorkingFactory<Real>::prepared_working(
					std::move(*committed_fingerprint), std::move(trim_plan), *prospective,
					*prepared);
	if (!certificate) {
		return std::unexpected(certificate.error());
	}
	auto preparation_charged = advance_general_ledger(ledger, *prepared);
	if (!preparation_charged) {
		return std::unexpected(preparation_charged.error());
	}
	auto geometry = GeometryContext<Real>::create(center, radius);
	if (!geometry) {
		return std::unexpected(geometry.error());
	}
	auto problem = PreparedGeneralProblem<Real>{
			std::move(source_owner), std::move(*trimmed), std::move(*certificate),
			std::move(*baseline), std::move(*geometry)};
	return GeneralPreparationOutcome<Real>{std::in_place_index<0>,
	                                       std::move(problem)};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto prepare_general_working(
		std::shared_ptr<CertifiedDiscNormInputState<Real> const> source_owner,
		DiscNormSourceMetadata<Real> const& source,
		DiscNormWorkLedger* ledger,
		SupNormConfig<Real> const& config)
		-> std::expected<std::shared_ptr<SupNormEnclosureState<Real> const>,
                     SupNormFailure>;

template <quest_qsvt::intervals::production_interval_endpoint Real>
class InitialCoverAssembly final {
 public:
	InitialCoverAssembly(InitialCoverAssembly const&) = delete;
	auto operator=(InitialCoverAssembly const&) -> InitialCoverAssembly& = delete;
	InitialCoverAssembly(InitialCoverAssembly&&) noexcept = default;
	auto operator=(InitialCoverAssembly&&) noexcept
			-> InitialCoverAssembly& = default;

	[[nodiscard]] auto problem() const noexcept
			-> PreparedGeneralProblem<Real> const& {
		return problem_;
	}
	[[nodiscard]] auto indexed() const noexcept -> IndexedCover<Real> const& {
		return indexed_;
	}
	[[nodiscard]] auto plan() const noexcept
			-> general_disc::GeneralActionPlan const& {
		return plan_;
	}
	[[nodiscard]] auto expected_snapshot() const noexcept
			-> general_disc::GeneralLedgerSnapshot const& {
		return expected_;
	}

 private:
	InitialCoverAssembly(PreparedGeneralProblem<Real> problem,
	                     IndexedCover<Real> indexed,
	                     general_disc::GeneralActionPlan plan,
	                     general_disc::GeneralLedgerSnapshot expected)
			: problem_{std::move(problem)},
				indexed_{std::move(indexed)},
				plan_{std::move(plan)},
				expected_{expected} {}

	PreparedGeneralProblem<Real> problem_;
	IndexedCover<Real> indexed_;
	general_disc::GeneralActionPlan plan_;
	general_disc::GeneralLedgerSnapshot expected_;

	friend class GeneralCoverTestAccess<Real>;
	friend class GeneralInitialCoverBuilder<Real>;
	friend class general_disc::GeneralCoverCommitter<Real>;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
class GeneralInitialCoverBuilder final {
 public:
	[[nodiscard]] static auto build(
			PreparedGeneralProblem<Real> problem,
			general_disc::GeneralActionPlan plan,
			general_disc::GeneralLedgerSnapshot const& expected)
			-> std::expected<InitialCoverAssembly<Real>, SupNormFailure> {
		if (!valid_problem(problem) ||
		    !valid_initial_plan(problem, plan, expected)) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto const grid_size = plan.cover()->initial_grid_size;
		if (grid_size > failure_marker(SupNormFailure::UnsupportedCertifiedBasis)) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		auto cells = initial_dyadic_cells(grid_size);
		if (!cells || cells->size() != grid_size) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto arcs = IndexedCover<Real>::ArcBuffer::create(grid_size);
		auto heap = IndexedCover<Real>::IdBuffer::create(grid_size);
		if (!arcs || !heap) {
			return std::unexpected(
					adaptive_engine::map_failure(!arcs ? arcs.error() : heap.error()));
		}
		for (auto id = std::size_t{}; id < grid_size; ++id) {
			heap->emplace_back_unchecked(id);
		}

		static_assert(std::is_nothrow_move_constructible_v<Arc<Real>>);
		auto& arc_buffer = *arcs;
		auto& result_ids = *heap;
		auto const& cell_buffer = *cells;
		auto evaluate = [&](std::size_t id) noexcept {
			try {
				auto arc = GeneralArcEvaluator<Real>::evaluate(
						*problem.source_, problem.working_, problem.geometry_,
						problem.baseline_.upper_bound, cell_buffer[id]);
				if (!arc) {
					result_ids[id] = failure_marker(arc.error());
					return;
				}
				arc_buffer.construct_at_index_unchecked(id, std::move(*arc));
			} catch (std::bad_array_new_length const&) {
				result_ids[id] = failure_marker(SupNormFailure::ResourceOverflow);
			} catch (std::bad_alloc const&) {
				result_ids[id] = failure_marker(SupNormFailure::AllocationFailure);
			} catch (...) {
				result_ids[id] = failure_marker(SupNormFailure::InvalidEnclosure);
			}
		};
		IndexedTaskScheduler::run(grid_size, evaluate);

		auto first_failure = std::optional<SupNormFailure>{};
		for (auto id = std::size_t{}; id < grid_size; ++id) {
			if (result_ids[id] != id && !first_failure) {
				first_failure = decode_failure(result_ids[id]);
			}
		}
		if (first_failure) {
			for (auto id = std::size_t{}; id < grid_size; ++id) {
				if (result_ids[id] == id) {
					arc_buffer.destroy_at_index_unchecked(id);
				}
			}
			return std::unexpected(*first_failure);
		}
		arc_buffer.assume_fully_constructed_unchecked();
		auto indexed =
				IndexedCover<Real>::create(std::move(*arcs), std::move(*heap));
		if (!indexed) {
			return std::unexpected(indexed.error());
		}
		return InitialCoverAssembly<Real>{std::move(problem), std::move(*indexed),
		                                  std::move(plan), expected};
	}

	GeneralInitialCoverBuilder() = delete;

 private:
	[[nodiscard]] static constexpr auto failure_marker(
			SupNormFailure failure) noexcept -> std::size_t {
		return std::numeric_limits<std::size_t>::max() -
		       static_cast<std::size_t>(failure);
	}

	[[nodiscard]] static constexpr auto decode_failure(
			std::size_t marker) noexcept -> SupNormFailure {
		return static_cast<SupNormFailure>(std::numeric_limits<std::size_t>::max() -
		                                   marker);
	}

	[[nodiscard]] static auto same_fingerprint(
			general_disc::GeneralFingerprint<Real> const& left,
			general_disc::GeneralFingerprint<Real> const& right) noexcept -> bool {
		return left.center() == right.center() && left.radius() == right.radius() &&
		       general_disc::same_general_config(left.config(), right.config()) &&
		       general_disc::same_general_support(left.support(),
		                                          right.support()) &&
		       general_disc::same_general_tail(left.tail(), right.tail()) &&
		       left.source_coefficient_capacity() ==
		           right.source_coefficient_capacity() &&
		       left.working_coefficient_capacity() ==
		           right.working_coefficient_capacity() &&
		       left.working_active_span() == right.working_active_span() &&
		       left.preparation_scope() == right.preparation_scope() &&
		       left.source_coefficient_payload_bytes() ==
		           right.source_coefficient_payload_bytes() &&
		       left.working_coefficient_payload_bytes() ==
		           right.working_coefficient_payload_bytes() &&
		       left.prepared_coefficient_peak_bytes() ==
		           right.prepared_coefficient_peak_bytes();
	}

	[[nodiscard]] static auto valid_problem(
			PreparedGeneralProblem<Real> const& problem) noexcept -> bool {
		return valid_prepared_problem(problem, false);
	}

	[[nodiscard]] static auto valid_empty_retained_problem(
			PreparedGeneralProblem<Real> const& problem) noexcept -> bool {
		return valid_prepared_problem(problem, true);
	}

	[[nodiscard]] static auto valid_prepared_problem(
			PreparedGeneralProblem<Real> const& problem,
			bool require_empty_retained) noexcept -> bool {
		if (!problem.source_ ||
		    !general_disc::valid_general_certificate_transition(
						problem.certificate_) ||
		    problem.certificate_.action() !=
		        general_disc::GeneralAction::PrepareWorking ||
		    problem.certificate_.finalized() ||
		    problem.certificate_.prospective_snapshot() ||
		    problem.certificate_.rejected_resource() ||
		    !problem.certificate_.committed_snapshot() ||
		    problem.certificate_.committed_snapshot()->stage !=
		        general_disc::GeneralStage::PreparedOnly) {
			return false;
		}
		auto const& fingerprint = problem.certificate_.fingerprint();
		auto const& support = fingerprint.support();
		auto const& tail = fingerprint.tail();
		auto const source_basis =
				std::visit([](auto const& polynomial) { return polynomial.basis_v; },
		               problem.source_->polynomial);
		auto const source_parameters =
				std::visit([](auto const& polynomial) { return polynomial.params(); },
		               problem.source_->polynomial);
		auto const source_count = std::visit(
				[](auto const& polynomial) {
					return static_cast<std::size_t>(polynomial.coeffs_dense().size());
				},
				problem.source_->polynomial);
		auto const active_bytes = general_disc::implementation::checked_multiply(
				problem.working_.coefficients().size(), sizeof(ComplexRectangle<Real>));
		if (!active_bytes || !valid_taylor_context(problem.working_) ||
		    source_basis != support.source_basis() ||
		    !general_disc::same_general_parameters(source_parameters,
		                                           support.source_parameters()) ||
		    !general_disc::same_general_range(
						problem.source_->source_allocated_range,
						support.source_allocated_range()) ||
		    !general_disc::same_general_support_range(
						problem.source_->source_nonzero_support,
						support.source_nonzero_support()) ||
		    problem.source_->source_coefficient_payload_bytes !=
		        fingerprint.source_coefficient_payload_bytes() ||
		    source_count != fingerprint.source_coefficient_capacity() ||
		    problem.source_->center != fingerprint.center() ||
		    problem.source_->radius != fingerprint.radius() ||
		    problem.geometry_.center() != fingerprint.center() ||
		    problem.geometry_.radius() != fingerprint.radius() ||
		    problem.geometry_.pi().is_empty() ||
		    !std::isfinite(problem.geometry_.pi().lower_unchecked()) ||
		    !std::isfinite(problem.geometry_.pi().upper_unchecked()) ||
		    problem.working_.working_basis() != support.working_basis() ||
		    !general_disc::same_general_support_range(
						problem.working_.converted_support(),
						support.converted_nonzero_support()) ||
		    !general_disc::same_general_support_range(
						problem.working_.retained_support(),
						support.retained_nonzero_support()) ||
		    problem.working_.coefficients().size() !=
		        fingerprint.working_active_span() ||
		    *active_bytes !=
		        problem.certificate_.committed_snapshot()->working_storage_bytes ||
		    !tail.applied() ||
		    problem.working_.discarded_coefficient_count() !=
		        tail.discarded_coefficient_count() ||
		    problem.working_.discarded_l1_upper_bound() !=
		        tail.discarded_l1_upper_bound() ||
		    problem.working_.disc_weighted_upper_bound() !=
		        tail.disc_weighted_upper_bound()) {
			return false;
		}
		auto const& retained = problem.working_.retained_support();
		if (require_empty_retained) {
			if (retained || !problem.working_.coefficients().empty() ||
			    problem.working_.first_exponent() != 0) {
				return false;
			}
		} else {
			if (!retained || problem.working_.coefficients().empty() ||
			    problem.working_.first_exponent() != retained->first_exponent()) {
				return false;
			}
			auto const span = static_cast<std::int64_t>(retained->last_exponent()) -
			                  static_cast<std::int64_t>(retained->first_exponent()) +
			                  1;
			if (span <= 0 || static_cast<std::size_t>(span) !=
			                     problem.working_.coefficients().size()) {
				return false;
			}
		}
		if (!std::ranges::all_of(problem.working_.coefficients(),
		                         [](auto const& value) {
															 return general_disc::implementation::finite(
																	 value);
														 }) ||
		    !std::isfinite(problem.baseline_.lower_bound) ||
		    !std::isfinite(problem.baseline_.upper_bound) ||
		    problem.baseline_.lower_bound < Real{} ||
		    problem.baseline_.lower_bound > problem.baseline_.upper_bound ||
		    !problem.baseline_.pending_gap.bound_to(problem.baseline_.lower_bound,
		                                            problem.baseline_.upper_bound,
		                                            fingerprint.config()) ||
		    problem.baseline_.pending_gap.certified() ||
		    problem.baseline_.snapshot.stage !=
		        general_disc::GeneralStage::NativeBaseline ||
		    problem.baseline_.snapshot.memory.source_coefficient_payload_bytes !=
		        fingerprint.source_coefficient_payload_bytes() ||
		    !report_validation::valid_witness(
						problem.baseline_.witness, problem.baseline_.lower_bound,
						fingerprint.center(), fingerprint.radius())) {
			return false;
		}
		auto rebuilt = make_trim_fingerprint(
				DiscNormSourceMetadata<Real>{
						.basis = source_basis,
						.parameters = source_parameters,
						.allocated_range = problem.source_->source_allocated_range,
						.nonzero_support = problem.source_->source_nonzero_support,
						.sole_nonzero_coefficient = std::nullopt,
						.coefficient_payload_bytes =
								problem.source_->source_coefficient_payload_bytes,
						.coefficient_count = source_count},
				problem.source_->center, problem.source_->radius, fingerprint.config(),
				problem.working_.working_basis(), problem.working_.converted_support(),
				problem.working_.retained_support(),
				problem.working_.coefficients().size(), tail);
		return rebuilt && same_fingerprint(*rebuilt, fingerprint);
	}

	[[nodiscard]] static auto valid_initial_plan(
			PreparedGeneralProblem<Real> const& problem,
			general_disc::GeneralActionPlan const& plan,
			general_disc::GeneralLedgerSnapshot const& expected) noexcept -> bool {
		auto const& certificate = problem.certificate_;
		if (plan.kind() != general_disc::GeneralPlanKind::InitialBuild ||
		    !plan.cover() || !certificate.committed_snapshot()) {
			return false;
		}
		auto const& projection = *plan.cover();
		auto const calculated =
				general_disc::implementation::expected_general_transition(
						general_disc::GeneralAction::InitialBuild,
						certificate.fingerprint(), plan, *certificate.committed_snapshot());
		return calculated &&
		       general_disc::same_general_ledger(*calculated, expected) &&
		       general_disc::general_snapshot_within_caps(
							 expected, certificate.fingerprint().config()) &&
		       projection.arc_pool_capacity == projection.initial_grid_size &&
		       projection.heap_capacity == projection.initial_grid_size &&
		       initial_dyadic_cells(projection.initial_grid_size).has_value();
	}

	friend class general_disc::GeneralCoverCommitter<Real>;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
class Cover final {
 public:
	Cover(Cover const&) = delete;
	auto operator=(Cover const&) -> Cover& = delete;
	Cover(Cover&&) noexcept = default;
	auto operator=(Cover&&) noexcept -> Cover& = default;

	[[nodiscard]] auto source_owner() const noexcept
			-> std::shared_ptr<CertifiedDiscNormInputState<Real> const> const& {
		return source_;
	}
	[[nodiscard]] auto working_coefficients() const noexcept
			-> std::span<ComplexRectangle<Real> const> {
		return working_.coefficients();
	}
	[[nodiscard]] auto working_basis() const noexcept -> Basis {
		return working_.working_basis();
	}
	[[nodiscard]] auto first_exponent() const noexcept -> int {
		return working_.first_exponent();
	}
	[[nodiscard]] auto converted_support() const noexcept
			-> std::optional<CoefficientSupport> const& {
		return working_.converted_support();
	}
	[[nodiscard]] auto retained_support() const noexcept
			-> std::optional<CoefficientSupport> const& {
		return working_.retained_support();
	}
	[[nodiscard]] auto arcs() const noexcept -> std::span<Arc<Real> const> {
		return indexed_.arcs();
	}
	[[nodiscard]] auto heap_order() const noexcept
			-> std::span<std::size_t const> {
		return indexed_.heap_order();
	}
	[[nodiscard]] auto arc_capacity() const noexcept -> std::size_t {
		return indexed_.arc_capacity();
	}
	[[nodiscard]] auto heap_capacity() const noexcept -> std::size_t {
		return indexed_.heap_capacity();
	}
	[[nodiscard]] auto geometry() const noexcept -> GeometryContext<Real> const& {
		return geometry_;
	}
	[[nodiscard]] auto certificate() const noexcept
			-> general_disc::GeneralEvidenceCertificate<Real> const& {
		return certificate_;
	}
	[[nodiscard]] auto historical_witness() const noexcept
			-> SupNormWitness<Real> const& {
		return historical_witness_;
	}
	[[nodiscard]] auto global_upper() const noexcept -> Real {
		return global_upper_;
	}
	[[nodiscard]] auto next_lineage() const noexcept -> std::size_t {
		return next_lineage_;
	}

 private:
	Cover(std::shared_ptr<CertifiedDiscNormInputState<Real> const> source,
	      general_disc::TrimmedWorkingPolynomial<Real> working,
	      IndexedCover<Real> indexed,
	      GeometryContext<Real> geometry,
	      general_disc::GeneralEvidenceCertificate<Real> certificate,
	      SupNormWitness<Real> historical_witness,
	      Real global_upper,
	      std::size_t next_lineage)
			: source_{std::move(source)},
				working_{std::move(working)},
				indexed_{std::move(indexed)},
				geometry_{std::move(geometry)},
				certificate_{std::move(certificate)},
				historical_witness_{std::move(historical_witness)},
				global_upper_{global_upper},
				next_lineage_{next_lineage} {}

	std::shared_ptr<CertifiedDiscNormInputState<Real> const> source_;
	general_disc::TrimmedWorkingPolynomial<Real> working_;
	IndexedCover<Real> indexed_;
	GeometryContext<Real> geometry_;
	general_disc::GeneralEvidenceCertificate<Real> certificate_;
	SupNormWitness<Real> historical_witness_;
	Real global_upper_{};
	std::size_t next_lineage_{};

	friend class GeneralCoverTestAccess<Real>;
	friend class GeneralDirectCoverBuilder<Real>;
	friend class general_disc::GeneralCoverCommitter<Real>;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
class DirectSplitToken final {
 public:
	DirectSplitToken(DirectSplitToken const&) = delete;
	auto operator=(DirectSplitToken const&) -> DirectSplitToken& = delete;
	DirectSplitToken(DirectSplitToken&& other) noexcept
			: source_{std::exchange(other.source_, nullptr)},
				source_arcs_{std::exchange(other.source_arcs_, nullptr)},
				source_heap_{std::exchange(other.source_heap_, nullptr)},
				source_size_{std::exchange(other.source_size_, 0)},
				retained_{other.retained_},
				parent_id_{other.parent_id_},
				parent_{other.parent_},
				children_{other.children_},
				lineage_end_{other.lineage_end_} {}
	auto operator=(DirectSplitToken&& other) noexcept -> DirectSplitToken& {
		if (this != &other) {
			source_ = std::exchange(other.source_, nullptr);
			source_arcs_ = std::exchange(other.source_arcs_, nullptr);
			source_heap_ = std::exchange(other.source_heap_, nullptr);
			source_size_ = std::exchange(other.source_size_, 0);
			retained_ = other.retained_;
			parent_id_ = other.parent_id_;
			parent_ = other.parent_;
			children_ = other.children_;
			lineage_end_ = other.lineage_end_;
		}
		return *this;
	}

 private:
	DirectSplitToken(Cover<Real> const* source,
	                 Arc<Real> const* source_arcs,
	                 std::size_t const* source_heap,
	                 std::size_t source_size,
	                 general_disc::GeneralLedgerSnapshot retained,
	                 std::size_t parent_id,
	                 adaptive::DyadicCell parent,
	                 std::array<adaptive::DyadicCell, 2> children,
	                 std::size_t lineage_end)
			: source_{source},
				source_arcs_{source_arcs},
				source_heap_{source_heap},
				source_size_{source_size},
				retained_{retained},
				parent_id_{parent_id},
				parent_{std::move(parent)},
				children_{std::move(children)},
				lineage_end_{lineage_end} {}

	Cover<Real> const* source_{};
	Arc<Real> const* source_arcs_{};
	std::size_t const* source_heap_{};
	std::size_t source_size_{};
	general_disc::GeneralLedgerSnapshot retained_{};
	std::size_t parent_id_{};
	adaptive::DyadicCell parent_;
	std::array<adaptive::DyadicCell, 2> children_;
	std::size_t lineage_end_{};

	friend class GeneralDirectCoverBuilder<Real>;
	friend class general_disc::GeneralCoverCommitter<Real>;
};

enum class GeneralLoopHeadDisposition : std::uint8_t {
	Certified,
	PrecisionStall,
	Refinable
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
class GeneralLoopHeadToken final {
 public:
	GeneralLoopHeadToken(GeneralLoopHeadToken const&) = delete;
	auto operator=(GeneralLoopHeadToken const&) -> GeneralLoopHeadToken& = delete;
	GeneralLoopHeadToken(GeneralLoopHeadToken&& other) noexcept
			: source_{std::exchange(other.source_, nullptr)},
				source_arcs_{std::exchange(other.source_arcs_, nullptr)},
				source_heap_{std::exchange(other.source_heap_, nullptr)},
				source_size_{std::exchange(other.source_size_, 0)},
				retained_{other.retained_},
				lower_bound_{other.lower_bound_},
				upper_bound_{other.upper_bound_},
				gap_{std::move(other.gap_)},
				disposition_{other.disposition_},
				top_id_{other.top_id_},
				top_cell_{other.top_cell_},
				split_{std::move(other.split_)} {
		other.split_.reset();
	}
	auto operator=(GeneralLoopHeadToken&& other) noexcept
			-> GeneralLoopHeadToken& {
		if (this != &other) {
			source_ = std::exchange(other.source_, nullptr);
			source_arcs_ = std::exchange(other.source_arcs_, nullptr);
			source_heap_ = std::exchange(other.source_heap_, nullptr);
			source_size_ = std::exchange(other.source_size_, 0);
			retained_ = other.retained_;
			lower_bound_ = other.lower_bound_;
			upper_bound_ = other.upper_bound_;
			gap_ = std::move(other.gap_);
			disposition_ = other.disposition_;
			top_id_ = other.top_id_;
			top_cell_ = other.top_cell_;
			split_ = std::move(other.split_);
			other.split_.reset();
		}
		return *this;
	}

	[[nodiscard]] auto disposition() const noexcept
			-> GeneralLoopHeadDisposition {
		return disposition_;
	}

 private:
	GeneralLoopHeadToken(Cover<Real> const* source,
	                     Arc<Real> const* source_arcs,
	                     std::size_t const* source_heap,
	                     std::size_t source_size,
	                     general_disc::GeneralLedgerSnapshot retained,
	                     Real lower_bound,
	                     Real upper_bound,
	                     SupNormGapCertificate<Real> gap,
	                     GeneralLoopHeadDisposition disposition,
	                     std::size_t top_id,
	                     adaptive::DyadicCell top_cell,
	                     std::optional<DirectSplitToken<Real>> split)
			: source_{source},
				source_arcs_{source_arcs},
				source_heap_{source_heap},
				source_size_{source_size},
				retained_{retained},
				lower_bound_{lower_bound},
				upper_bound_{upper_bound},
				gap_{std::move(gap)},
				disposition_{disposition},
				top_id_{top_id},
				top_cell_{std::move(top_cell)},
				split_{std::move(split)} {}

	Cover<Real> const* source_{};
	Arc<Real> const* source_arcs_{};
	std::size_t const* source_heap_{};
	std::size_t source_size_{};
	general_disc::GeneralLedgerSnapshot retained_{};
	Real lower_bound_{};
	Real upper_bound_{};
	SupNormGapCertificate<Real> gap_;
	GeneralLoopHeadDisposition disposition_{};
	std::size_t top_id_{};
	adaptive::DyadicCell top_cell_;
	std::optional<DirectSplitToken<Real>> split_;

	friend class GeneralDirectCoverBuilder<Real>;
	friend class general_disc::GeneralCoverCommitter<Real>;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
class DirectCoverAssembly final {
 public:
	DirectCoverAssembly(DirectCoverAssembly const&) = delete;
	auto operator=(DirectCoverAssembly const&) -> DirectCoverAssembly& = delete;
	DirectCoverAssembly(DirectCoverAssembly&&) noexcept = default;
	auto operator=(DirectCoverAssembly&&) noexcept
			-> DirectCoverAssembly& = default;

 private:
	DirectCoverAssembly(GeneralLoopHeadToken<Real> token,
	                    std::array<PendingChild<Real>, 2> children,
	                    std::optional<PendingIndexedGrowth<Real>> growth,
	                    general_disc::GeneralActionPlan plan,
	                    general_disc::GeneralLedgerSnapshot expected)
			: token_{std::move(token)},
				children_{std::move(children)},
				growth_{std::move(growth)},
				plan_{std::move(plan)},
				expected_{expected} {}

	GeneralLoopHeadToken<Real> token_;
	std::array<PendingChild<Real>, 2> children_;
	std::optional<PendingIndexedGrowth<Real>> growth_;
	general_disc::GeneralActionPlan plan_;
	general_disc::GeneralLedgerSnapshot expected_{};

	friend class GeneralDirectCoverBuilder<Real>;
	friend class general_disc::GeneralCoverCommitter<Real>;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
class GeneralDirectCoverBuilder final {
 public:
	[[nodiscard]] static auto preflight(Cover<Real> const& cover)
			-> std::expected<GeneralLoopHeadToken<Real>, SupNormFailure> {
		if (!valid_cover(cover)) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto const parent_id = cover.indexed_.top_id();
		auto const parent = cover.indexed_.arcs_[parent_id].cell_;
		auto const lower = cover.historical_witness_.magnitude_lower_bound();
		auto const upper = std::min(cover.global_upper_,
		                            cover.indexed_.arcs_[parent_id].range_upper_);
		auto gap = SupNormGapCertificate<Real>::create(
				lower, upper, cover.certificate_.fingerprint().config());
		if (!gap) {
			return std::unexpected(gap.error());
		}
		if (gap->certified()) {
			return GeneralLoopHeadToken<Real>{
					&cover,
					cover.arcs().data(),
					cover.heap_order().data(),
					cover.indexed_.size(),
					*cover.certificate_.committed_snapshot(),
					lower,
					upper,
					std::move(*gap),
					GeneralLoopHeadDisposition::Certified,
					parent_id,
					parent,
					std::nullopt};
		}
		if (cover.next_lineage_ >
		        static_cast<std::size_t>(std::numeric_limits<std::uint64_t>::max() -
		                                 1) ||
		    cover.next_lineage_ > std::numeric_limits<std::size_t>::max() - 2) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		auto children = adaptive::split_dyadic_cell(
				parent, {static_cast<std::uint64_t>(cover.next_lineage_),
		             static_cast<std::uint64_t>(cover.next_lineage_ + 1)});
		if (!children) {
			if (children.error() == adaptive::Failure::PrecisionStall) {
				return GeneralLoopHeadToken<Real>{
						&cover,
						cover.arcs().data(),
						cover.heap_order().data(),
						cover.indexed_.size(),
						*cover.certificate_.committed_snapshot(),
						lower,
						upper,
						std::move(*gap),
						GeneralLoopHeadDisposition::PrecisionStall,
						parent_id,
						parent,
						std::nullopt};
			}
			return std::unexpected(adaptive_engine::map_failure(children.error()));
		}
		auto split =
				DirectSplitToken<Real>{&cover,
		                           cover.arcs().data(),
		                           cover.heap_order().data(),
		                           cover.indexed_.size(),
		                           *cover.certificate_.committed_snapshot(),
		                           parent_id,
		                           parent,
		                           std::move(*children),
		                           cover.next_lineage_ + 2};
		return GeneralLoopHeadToken<Real>{
				&cover,
				cover.arcs().data(),
				cover.heap_order().data(),
				cover.indexed_.size(),
				*cover.certificate_.committed_snapshot(),
				lower,
				upper,
				std::move(*gap),
				GeneralLoopHeadDisposition::Refinable,
				parent_id,
				parent,
				std::optional<DirectSplitToken<Real>>{std::move(split)}};
	}

	[[nodiscard]] static auto build(Cover<Real> const& cover,
	                                GeneralLoopHeadToken<Real> token,
	                                general_disc::GeneralActionPlan plan,
	                                general_disc::GeneralLedgerSnapshot expected)
			-> std::expected<DirectCoverAssembly<Real>, SupNormFailure> {
		if (!valid_cover(cover) || !valid_head_token(cover, token) ||
		    token.disposition_ != GeneralLoopHeadDisposition::Refinable ||
		    !token.split_ || !valid_split_token(cover, *token.split_) ||
		    !valid_direct_plan(cover, plan, expected)) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto const& split = *token.split_;

		static_assert(std::is_nothrow_move_constructible_v<PendingChild<Real>>);
		auto evaluated = std::array<std::optional<PendingChild<Real>>, 2>{};
		auto failures = std::array<std::optional<SupNormFailure>, 2>{};
		auto evaluate = [&](std::size_t ordinal) noexcept {
			try {
				auto child = evaluate_child(cover, split.children_[ordinal]);
				if (!child) {
					failures[ordinal] = child.error();
					return;
				}
				evaluated[ordinal].emplace(
						PendingChild<Real>{std::move(*child), split.parent_id_, ordinal});
			} catch (std::bad_array_new_length const&) {
				failures[ordinal] = SupNormFailure::ResourceOverflow;
			} catch (std::bad_alloc const&) {
				failures[ordinal] = SupNormFailure::AllocationFailure;
			} catch (...) {
				failures[ordinal] = SupNormFailure::InvalidEnclosure;
			}
		};
		IndexedTaskScheduler::run(evaluated.size(), evaluate);
		for (auto ordinal = std::size_t{}; ordinal < evaluated.size(); ++ordinal) {
			if (failures[ordinal]) {
				return std::unexpected(*failures[ordinal]);
			}
			if (!evaluated[ordinal]) {
				return std::unexpected(SupNormFailure::InvalidEnclosure);
			}
		}
		auto children =
				std::array{std::move(*evaluated[0]), std::move(*evaluated[1])};

		auto growth = std::optional<PendingIndexedGrowth<Real>>{};
		auto const& projection = *plan.cover();
		if (projection.arc_pool_capacity != cover.arc_capacity() ||
		    projection.heap_capacity != cover.heap_capacity()) {
			auto prepared = cover.indexed_.prepare_growth(
					projection.arc_pool_capacity, projection.heap_capacity);
			if (!prepared) {
				return std::unexpected(prepared.error());
			}
			growth.emplace(std::move(*prepared));
		}
		return DirectCoverAssembly<Real>{std::move(token), std::move(children),
		                                 std::move(growth), std::move(plan),
		                                 expected};
	}

	GeneralDirectCoverBuilder() = delete;

 private:
	[[nodiscard]] static auto same_projection(
			general_disc::GeneralCoverProjection const& left,
			general_disc::GeneralCoverProjection const& right) noexcept -> bool {
		return left.initial_grid_size == right.initial_grid_size &&
		       left.final_grid_size == right.final_grid_size &&
		       left.largest_grid_size == right.largest_grid_size &&
		       left.current_live_arcs == right.current_live_arcs &&
		       left.peak_live_arcs == right.peak_live_arcs &&
		       left.arc_pool_capacity == right.arc_pool_capacity &&
		       left.heap_capacity == right.heap_capacity &&
		       left.logical_workspace_peak_bytes ==
		           right.logical_workspace_peak_bytes &&
		       left.arc_pool_bytes == right.arc_pool_bytes &&
		       left.heap_id_bytes == right.heap_id_bytes &&
		       left.pending_child_bytes == right.pending_child_bytes &&
		       left.transition_index_bytes == right.transition_index_bytes;
	}

	[[nodiscard]] static auto valid_cover(Cover<Real> const& cover) noexcept
			-> bool {
		if (!cover.source_ || cover.working_.coefficients().empty() ||
		    cover.indexed_.size() == 0 ||
		    !general_disc::valid_general_certificate_transition(
						cover.certificate_) ||
		    cover.certificate_.finalized() ||
		    cover.certificate_.prospective_snapshot() ||
		    cover.certificate_.rejected_resource() ||
		    !cover.certificate_.committed_snapshot() ||
		    (cover.certificate_.action() !=
		         general_disc::GeneralAction::InitialBuild &&
		     cover.certificate_.action() !=
		         general_disc::GeneralAction::DirectBatch)) {
			return false;
		}
		auto const& fingerprint = cover.certificate_.fingerprint();
		auto const& snapshot = *cover.certificate_.committed_snapshot();
		auto const& retained_support =
				fingerprint.support().retained_nonzero_support();
		auto const top_id = cover.indexed_.top_id();
		if (!retained_support || top_id >= cover.indexed_.size() ||
		    cover.indexed_.arcs_[top_id].heap_position_ != 0 ||
		    !IndexedCover<Real>::valid_arc(cover.indexed_.arcs_[top_id]) ||
		    cover.indexed_.arcs_[top_id].range_upper_ > cover.global_upper_ ||
		    (cover.indexed_.arcs_[top_id].unresolved_ &&
		     cover.indexed_.arcs_[top_id].range_upper_ != cover.global_upper_)) {
			return false;
		}
		if (snapshot.stage != general_disc::GeneralStage::LiveCover ||
		    !general_disc::same_general_ledger(cover.certificate_.snapshot(),
		                                       snapshot) ||
		    !general_disc::same_general_ledger(
						cover.certificate_.report_base_snapshot(), snapshot) ||
		    snapshot.current_live_arcs != cover.indexed_.size() ||
		    snapshot.work.current_live_arcs != cover.indexed_.size() ||
		    snapshot.arc_pool_capacity != cover.indexed_.arc_capacity() ||
		    snapshot.heap_capacity != cover.indexed_.heap_capacity() ||
		    cover.next_lineage_ != snapshot.work.arcs_constructed ||
		    cover.geometry_.center() != fingerprint.center() ||
		    cover.geometry_.radius() != fingerprint.radius() ||
		    cover.source_->center != fingerprint.center() ||
		    cover.source_->radius != fingerprint.radius() ||
		    !valid_taylor_context(cover.working_) ||
		    cover.working_.working_basis() !=
		        fingerprint.support().working_basis() ||
		    cover.working_.coefficients().size() !=
		        fingerprint.working_active_span() ||
		    cover.working_.first_exponent() != retained_support->first_exponent() ||
		    !general_disc::same_general_support_range(
						cover.working_.converted_support(),
						fingerprint.support().converted_nonzero_support()) ||
		    !general_disc::same_general_support_range(
						cover.working_.retained_support(),
						fingerprint.support().retained_nonzero_support()) ||
		    cover.working_.discarded_coefficient_count() !=
		        fingerprint.tail().discarded_coefficient_count() ||
		    cover.working_.discarded_l1_upper_bound() !=
		        fingerprint.tail().discarded_l1_upper_bound() ||
		    cover.working_.disc_weighted_upper_bound() !=
		        fingerprint.tail().disc_weighted_upper_bound() ||
		    !std::isfinite(cover.global_upper_) || cover.global_upper_ < Real{} ||
		    cover.historical_witness_.magnitude_lower_bound() >
		        cover.global_upper_ ||
		    !report_validation::valid_witness(
						cover.historical_witness_,
						cover.historical_witness_.magnitude_lower_bound(),
						fingerprint.center(), fingerprint.radius())) {
			return false;
		}
		return cover.indexed_.arcs_[top_id].cell_.lineage() < cover.next_lineage_;
	}

	[[nodiscard]] static auto valid_head_token(
			Cover<Real> const& cover,
			GeneralLoopHeadToken<Real> const& token) noexcept -> bool {
		if (token.source_ != &cover || token.source_arcs_ != cover.arcs().data() ||
		    token.source_heap_ != cover.heap_order().data() ||
		    token.source_size_ != cover.indexed_.size() ||
		    token.top_id_ != cover.indexed_.top_id() ||
		    token.top_cell_ != cover.indexed_.arcs_[token.top_id_].cell_ ||
		    !cover.certificate_.committed_snapshot() ||
		    !general_disc::same_general_ledger(
						token.retained_, *cover.certificate_.committed_snapshot())) {
			return false;
		}
		auto const lower = cover.historical_witness_.magnitude_lower_bound();
		auto const upper = std::min(
				cover.global_upper_, cover.indexed_.arcs_[token.top_id_].range_upper_);
		if (token.lower_bound_ != lower || token.upper_bound_ != upper) {
			return false;
		}
		if (token.disposition_ == GeneralLoopHeadDisposition::Certified) {
			return token.gap_.certified() && !token.split_;
		}
		if (token.gap_.certified() ||
		    cover.next_lineage_ >
		        static_cast<std::size_t>(std::numeric_limits<std::uint64_t>::max() -
		                                 1) ||
		    cover.next_lineage_ > std::numeric_limits<std::size_t>::max() - 2) {
			return false;
		}
		if (token.disposition_ == GeneralLoopHeadDisposition::Refinable) {
			return token.split_ && valid_split_token(cover, *token.split_);
		}
		auto children = adaptive::split_dyadic_cell(
				token.top_cell_, {static_cast<std::uint64_t>(cover.next_lineage_),
		                      static_cast<std::uint64_t>(cover.next_lineage_ + 1)});
		return token.disposition_ == GeneralLoopHeadDisposition::PrecisionStall &&
		       !token.split_ && !children &&
		       children.error() == adaptive::Failure::PrecisionStall;
	}

	[[nodiscard]] static auto valid_split_token(
			Cover<Real> const& cover,
			DirectSplitToken<Real> const& token) noexcept -> bool {
		if (token.source_ != &cover || token.source_arcs_ != cover.arcs().data() ||
		    token.source_heap_ != cover.heap_order().data() ||
		    token.source_size_ != cover.indexed_.size() ||
		    token.parent_id_ != cover.indexed_.top_id() ||
		    token.parent_ != cover.indexed_.arcs_[token.parent_id_].cell_ ||
		    token.lineage_end_ != cover.next_lineage_ + 2 ||
		    !cover.certificate_.committed_snapshot() ||
		    !general_disc::same_general_ledger(
						token.retained_, *cover.certificate_.committed_snapshot())) {
			return false;
		}
		auto children = adaptive::split_dyadic_cell(
				token.parent_, {static_cast<std::uint64_t>(cover.next_lineage_),
		                    static_cast<std::uint64_t>(cover.next_lineage_ + 1)});
		return children && *children == token.children_;
	}

	[[nodiscard]] static auto valid_direct_plan(
			Cover<Real> const& cover,
			general_disc::GeneralActionPlan const& plan,
			general_disc::GeneralLedgerSnapshot const& expected) noexcept -> bool {
		if (plan.kind() != general_disc::GeneralPlanKind::DirectBatch ||
		    !plan.cover() || !cover.certificate_.committed_snapshot()) {
			return false;
		}
		auto const& retained = *cover.certificate_.committed_snapshot();
		auto const committed = general_disc::implementation::checked_add(
				retained.current_live_arcs, std::size_t{1});
		auto const staged = general_disc::implementation::checked_add(
				retained.current_live_arcs, std::size_t{2});
		auto const arc_capacity =
				committed ? grown_capacity(retained.arc_pool_capacity, *committed)
									: std::expected<std::size_t, SupNormFailure>{
												std::unexpected(SupNormFailure::AccountingOverflow)};
		auto const heap_capacity =
				committed ? grown_capacity(retained.heap_capacity, *committed)
									: std::expected<std::size_t, SupNormFailure>{
												std::unexpected(SupNormFailure::AccountingOverflow)};
		if (!committed || !staged || !arc_capacity || !heap_capacity) {
			return false;
		}
		auto const old_arc_bytes = general_disc::implementation::checked_multiply(
				retained.arc_pool_capacity, sizeof(Arc<Real>));
		auto const old_heap_bytes = general_disc::implementation::checked_multiply(
				retained.heap_capacity, sizeof(std::size_t));
		auto const arc_bytes = general_disc::implementation::checked_multiply(
				*arc_capacity, sizeof(Arc<Real>));
		auto const heap_bytes = general_disc::implementation::checked_multiply(
				*heap_capacity, sizeof(std::size_t));
		auto const pending_bytes = general_disc::implementation::checked_multiply(
				std::size_t{2}, sizeof(PendingChild<Real>));
		if (!old_arc_bytes || !old_heap_bytes || !arc_bytes || !heap_bytes ||
		    !pending_bytes || *old_arc_bytes != retained.memory.arc_pool_bytes ||
		    *old_heap_bytes != retained.memory.heap_id_bytes) {
			return false;
		}
		auto phase = general_disc::implementation::checked_sum(
				std::array{retained.working_storage_bytes, *arc_bytes, *heap_bytes,
		               *pending_bytes, sizeof(std::size_t)});
		if (!phase) {
			return false;
		}
		auto const grows = *arc_capacity != retained.arc_pool_capacity ||
		                   *heap_capacity != retained.heap_capacity;
		if (grows) {
			phase = general_disc::implementation::checked_sum(
					std::array{*phase, *old_arc_bytes, *old_heap_bytes});
			if (!phase) {
				return false;
			}
		}
		auto const canonical = general_disc::GeneralCoverProjection{
				.initial_grid_size = retained.work.initial_grid_size,
				.final_grid_size = retained.work.final_grid_size,
				.largest_grid_size = retained.work.largest_grid_size,
				.current_live_arcs = *committed,
				.peak_live_arcs = std::max(retained.work.peak_live_arcs, *staged),
				.arc_pool_capacity = *arc_capacity,
				.heap_capacity = *heap_capacity,
				.logical_workspace_peak_bytes =
						std::max(retained.historical_peak_bytes, *phase),
				.arc_pool_bytes = *arc_bytes,
				.heap_id_bytes = *heap_bytes,
				.pending_child_bytes =
						std::max(retained.memory.pending_child_bytes, *pending_bytes),
				.transition_index_bytes = std::max(
						retained.memory.transition_index_bytes, sizeof(std::size_t))};
		auto calculated = general_disc::implementation::expected_general_transition(
				general_disc::GeneralAction::DirectBatch,
				cover.certificate_.fingerprint(), plan, retained);
		return same_projection(*plan.cover(), canonical) && calculated &&
		       general_disc::same_general_ledger(*calculated, expected) &&
		       general_disc::general_snapshot_within_caps(
							 expected, cover.certificate_.fingerprint().config());
	}

	[[nodiscard]] static auto evaluate_child(Cover<Real> const& cover,
	                                         adaptive::DyadicCell const& cell)
			-> std::expected<Arc<Real>, SupNormFailure> {
		return GeneralArcEvaluator<Real>::evaluate(*cover.source_, cover.working_,
		                                           cover.geometry_,
		                                           cover.global_upper_, cell);
	}

	friend class general_disc::GeneralCoverCommitter<Real>;
};

}  // namespace general_disc_engine

namespace general_disc {

template <quest_qsvt::intervals::production_interval_endpoint Real>
class GeneralCoverCommitter final {
 public:
	[[nodiscard]] static auto plan_initial_build(
			GeneralFingerprint<Real> const& fingerprint,
			GeneralLedgerSnapshot const& retained,
			std::size_t grid_size)
			-> std::expected<GeneralActionPlan, SupNormFailure> {
		if (!valid_general_fingerprint(fingerprint) ||
		    !valid_general_snapshot(retained, fingerprint) ||
		    !general_snapshot_within_caps(retained, fingerprint.config()) ||
		    retained.stage != GeneralStage::PreparedOnly) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto const required_grid = report_validation::initial_grid_requirement(
				fingerprint.support().retained_nonzero_support(),
				fingerprint.config().minimum_grid_size());
		if (!required_grid) {
			return std::unexpected(required_grid.error());
		}
		if (grid_size != *required_grid ||
		    !general_disc_engine::initial_dyadic_cells(grid_size)) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}

		auto const arc_bytes = implementation::checked_multiply(
				grid_size, sizeof(general_disc_engine::Arc<Real>));
		auto const heap_bytes =
				implementation::checked_multiply(grid_size, sizeof(std::size_t));
		if (!arc_bytes || !heap_bytes) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		auto const phase = implementation::checked_sum(
				std::array{retained.working_storage_bytes, *arc_bytes, *heap_bytes});
		if (!phase) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}

		auto const projection = GeneralCoverProjection{
				.initial_grid_size = grid_size,
				.final_grid_size = grid_size,
				.largest_grid_size = grid_size,
				.current_live_arcs = grid_size,
				.peak_live_arcs = grid_size,
				.arc_pool_capacity = grid_size,
				.heap_capacity = grid_size,
				.logical_workspace_peak_bytes =
						std::max(retained.historical_peak_bytes, *phase),
				.arc_pool_bytes = *arc_bytes,
				.heap_id_bytes = *heap_bytes,
				.pending_child_bytes = 0,
				.transition_index_bytes = retained.memory.transition_index_bytes};
		auto const work = implementation::canonical_cover_delta(
				GeneralAction::InitialBuild, fingerprint, projection);
		if (!work) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		auto plan = GeneralActionPlan::initial_build(*work, projection);
		if (!implementation::expected_general_transition(
						GeneralAction::InitialBuild, fingerprint, plan, retained)) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		return plan;
	}

	[[nodiscard]] static auto plan_direct_batch(
			GeneralFingerprint<Real> const& fingerprint,
			GeneralLedgerSnapshot const& retained)
			-> std::expected<GeneralActionPlan, SupNormFailure> {
		if (!valid_general_fingerprint(fingerprint) ||
		    !valid_general_snapshot(retained, fingerprint) ||
		    !general_snapshot_within_caps(retained, fingerprint.config()) ||
		    retained.stage != GeneralStage::LiveCover) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}

		auto const old_arc_bytes = implementation::checked_multiply(
				retained.arc_pool_capacity, sizeof(general_disc_engine::Arc<Real>));
		auto const old_heap_bytes = implementation::checked_multiply(
				retained.heap_capacity, sizeof(std::size_t));
		if (!old_arc_bytes || !old_heap_bytes) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		if (*old_arc_bytes != retained.memory.arc_pool_bytes ||
		    *old_heap_bytes != retained.memory.heap_id_bytes) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}

		auto const committed =
				implementation::checked_add(retained.current_live_arcs, std::size_t{1});
		auto const staged =
				implementation::checked_add(retained.current_live_arcs, std::size_t{2});
		if (!committed || !staged) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		auto const arc_capacity = general_disc_engine::grown_capacity(
				retained.arc_pool_capacity, *committed);
		auto const heap_capacity =
				general_disc_engine::grown_capacity(retained.heap_capacity, *committed);
		if (!arc_capacity || !heap_capacity) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}

		auto const arc_bytes = implementation::checked_multiply(
				*arc_capacity, sizeof(general_disc_engine::Arc<Real>));
		auto const heap_bytes =
				implementation::checked_multiply(*heap_capacity, sizeof(std::size_t));
		auto const pending_bytes = implementation::checked_multiply(
				std::size_t{2}, sizeof(general_disc_engine::PendingChild<Real>));
		if (!arc_bytes || !heap_bytes || !pending_bytes) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		auto const transition_index_bytes =
				std::max(retained.memory.transition_index_bytes, sizeof(std::size_t));
		auto phase = implementation::checked_sum(
				std::array{retained.working_storage_bytes, *arc_bytes, *heap_bytes,
		               *pending_bytes, sizeof(std::size_t)});
		if (!phase) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		auto const grows_storage = *arc_capacity != retained.arc_pool_capacity ||
		                           *heap_capacity != retained.heap_capacity;
		if (grows_storage) {
			phase = implementation::checked_sum(
					std::array{*phase, *old_arc_bytes, *old_heap_bytes});
			if (!phase) {
				return std::unexpected(SupNormFailure::AccountingOverflow);
			}
		}

		auto const projection = GeneralCoverProjection{
				.initial_grid_size = retained.work.initial_grid_size,
				.final_grid_size = retained.work.final_grid_size,
				.largest_grid_size = retained.work.largest_grid_size,
				.current_live_arcs = *committed,
				.peak_live_arcs = std::max(retained.work.peak_live_arcs, *staged),
				.arc_pool_capacity = *arc_capacity,
				.heap_capacity = *heap_capacity,
				.logical_workspace_peak_bytes =
						std::max(retained.historical_peak_bytes, *phase),
				.arc_pool_bytes = *arc_bytes,
				.heap_id_bytes = *heap_bytes,
				.pending_child_bytes =
						std::max(retained.memory.pending_child_bytes, *pending_bytes),
				.transition_index_bytes = transition_index_bytes};
		auto const work = implementation::canonical_cover_delta(
				GeneralAction::DirectBatch, fingerprint, projection);
		if (!work) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		auto plan = GeneralActionPlan::direct_batch(*work, projection);
		if (!implementation::expected_general_transition(
						GeneralAction::DirectBatch, fingerprint, plan, retained)) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		return plan;
	}

	[[nodiscard]] static auto plan_direct_batch(
			general_disc_engine::Cover<Real> const& cover,
			general_disc_engine::GeneralLoopHeadToken<Real> const& token)
			-> std::expected<GeneralActionPlan, SupNormFailure> {
		using Builder = general_disc_engine::GeneralDirectCoverBuilder<Real>;
		if (!Builder::valid_cover(cover) ||
		    !Builder::valid_head_token(cover, token) ||
		    token.disposition_ !=
		        general_disc_engine::GeneralLoopHeadDisposition::Refinable) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		return plan_direct_batch(cover.certificate_.fingerprint(), token.retained_);
	}

	[[nodiscard]] static auto initial_build(
			general_disc_engine::InitialCoverAssembly<Real>&& assembly)
			-> std::expected<general_disc_engine::Cover<Real>, SupNormFailure> {
		using Builder = general_disc_engine::GeneralInitialCoverBuilder<Real>;
		auto& problem = assembly.problem_;
		auto& indexed = assembly.indexed_;
		if (!Builder::valid_problem(problem) ||
		    !Builder::valid_initial_plan(problem, assembly.plan_,
		                                 assembly.expected_) ||
		    !indexed.valid_heap() || indexed.size() == 0 ||
		    !indexed.initial_best_id_ || indexed.arc_capacity() != indexed.size() ||
		    indexed.heap_capacity() != indexed.size() || !assembly.plan_.cover() ||
		    assembly.plan_.cover()->initial_grid_size != indexed.size()) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto cells = general_disc_engine::initial_dyadic_cells(indexed.size());
		if (!cells || cells->size() != indexed.size()) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto const cap = problem.baseline_.upper_bound;
		for (auto id = std::size_t{}; id < indexed.size(); ++id) {
			auto const& arc = indexed.arcs_[id];
			auto const& canonical = (*cells)[id];
			if (arc.cell_.center_numerator() != canonical.center_numerator() ||
			    arc.cell_.denominator_power() != canonical.denominator_power() ||
			    arc.cell_.lineage() != canonical.lineage() ||
			    arc.range_upper_ > cap ||
			    (arc.unresolved_ && arc.range_upper_ != cap)) {
				return std::unexpected(SupNormFailure::InvalidEnclosure);
			}
		}

		auto historical = problem.baseline_.witness;
		auto const initial_best_id = *indexed.initial_best_id_;
		auto const& best = indexed.arcs_[initial_best_id];
		if (best.sample_lower_ > problem.baseline_.lower_bound) {
			historical = SupNormWitness<Real>::dyadic_boundary(
					DyadicAngleProvenance{best.cell_.center_numerator(),
			                          best.cell_.denominator_power(),
			                          best.cell_.lineage()},
					best.physical_point_, rectangle_display_point(best.physical_point_),
					best.sample_lower_);
		}
		auto certificate =
				GeneralEvidenceCertificate<Real>::committed_initial_build(
						problem.certificate_.fingerprint(), std::move(assembly.plan_),
						*problem.certificate_.committed_snapshot(), assembly.expected_);
		if (!certificate) {
			return std::unexpected(certificate.error());
		}
		auto consumed_gap =
				std::move(problem.baseline_.pending_gap)
						.consume(problem.baseline_.lower_bound,
		                 problem.baseline_.upper_bound,
		                 problem.certificate_.fingerprint().config());
		if (!consumed_gap) {
			return std::unexpected(consumed_gap.error());
		}
		auto const consumed_best_id = indexed.consume_initial_best_id();
		if (!consumed_best_id || *consumed_best_id != initial_best_id) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto const next_lineage = indexed.size();
		return general_disc_engine::Cover<Real>{
				std::move(assembly.problem_.source_),
				std::move(assembly.problem_.working_),
				std::move(assembly.indexed_),
				std::move(assembly.problem_.geometry_),
				std::move(*certificate),
				std::move(historical),
				cap,
				next_lineage};
	}

	[[nodiscard]] static auto empty_retained_completion(
			general_disc_engine::PreparedGeneralProblem<Real> problem)
			-> std::expected<std::shared_ptr<SupNormEnclosureState<Real> const>,
	                     SupNormFailure> {
		using Builder = general_disc_engine::GeneralInitialCoverBuilder<Real>;
		if (!Builder::valid_empty_retained_problem(problem)) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}

		auto fingerprint = problem.certificate_.fingerprint();
		auto const replay = GeneralCandidateReplayMetadata<Real>{
				.source_coefficient_capacity =
						fingerprint.source_coefficient_capacity(),
				.working_coefficient_capacity =
						fingerprint.working_coefficient_capacity(),
				.working_active_span = fingerprint.working_active_span(),
				.preparation_scope = fingerprint.preparation_scope(),
				.source_coefficient_payload_bytes =
						fingerprint.source_coefficient_payload_bytes(),
				.working_coefficient_payload_bytes =
						fingerprint.working_coefficient_payload_bytes(),
				.prepared_coefficient_peak_bytes =
						fingerprint.prepared_coefficient_peak_bytes()};
		auto const support = fingerprint.support();
		auto const tail = fingerprint.tail();
		auto const config = fingerprint.config();
		// Stage B proved that no working coefficient remains. Preserve the sealed
		// native enclosure so its one-shot gap authority is the only gap work
		// reported; the applied tail remains provenance, not a second upper bound.
		auto gap = std::move(problem.baseline_.pending_gap)
		               .consume(problem.baseline_.lower_bound,
		                        problem.baseline_.upper_bound, config);
		if (!gap || gap->certified()) {
			return std::unexpected(gap ? SupNormFailure::InvalidEnclosure
			                           : gap.error());
		}
		auto certificate = std::move(problem.certificate_);
		auto reported = certificate.report_base_snapshot();
		if (reported.work.total_work_units >
		        std::numeric_limits<std::size_t>::max() - 3 ||
		    reported.work.interval_operations >
		        std::numeric_limits<std::size_t>::max() - 3) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		reported.work.total_work_units += 3;
		reported.work.interval_operations += 3;
		auto const report_view = GeneralReportView<Real>{
				.lower_bound = problem.baseline_.lower_bound,
				.upper_bound = problem.baseline_.upper_bound,
				.rigor = SupNormRigor::OutwardRounded,
				.termination = SupNormTermination::PrecisionStall,
				.witness = &problem.baseline_.witness,
				.gap_certificate = &*gap};
		auto finalized = GeneralReportFinalizer<Real>::finalize(
				certificate, reported, report_view);
		if (!finalized) {
			return std::unexpected(finalized.error());
		}
		return make_validated_enclosure_state(SupNormEnclosureCandidate<Real>{
				.lower_bound = problem.baseline_.lower_bound,
				.upper_bound = problem.baseline_.upper_bound,
				.center = fingerprint.center(),
				.radius = fingerprint.radius(),
				.rigor = SupNormRigor::OutwardRounded,
				.termination = SupNormTermination::PrecisionStall,
				.analytic_method = std::nullopt,
				.support = support,
				.tail = tail,
				.witness = problem.baseline_.witness,
				.work = SupNormWork{reported.work},
				.memory = SupNormMemoryEvidence{reported.memory},
				.resource_evidence = std::nullopt,
				.gap_certificate = std::move(*gap),
				.adaptive_certificate = std::nullopt,
				.general_certificate = std::move(*finalized),
				.general_replay = replay,
				.config = config});
	}

	[[nodiscard]] static auto direct_batch(
			general_disc_engine::Cover<Real>& cover,
			general_disc_engine::DirectCoverAssembly<Real> assembly)
			-> std::expected<void, SupNormFailure> {
		using Arc = general_disc_engine::Arc<Real>;
		using Builder = general_disc_engine::GeneralDirectCoverBuilder<Real>;
		static_assert(std::is_nothrow_move_assignable_v<Arc>);
		static_assert(std::is_nothrow_move_assignable_v<SupNormWitness<Real>>);
		static_assert(
				std::is_nothrow_move_assignable_v<GeneralEvidenceCertificate<Real>>);

		auto const& head = assembly.token_;
		if (!Builder::valid_cover(cover) ||
		    !Builder::valid_head_token(cover, head) ||
		    head.disposition_ !=
		        general_disc_engine::GeneralLoopHeadDisposition::Refinable ||
		    !head.split_ || !Builder::valid_split_token(cover, *head.split_) ||
		    !Builder::valid_direct_plan(cover, assembly.plan_,
		                                assembly.expected_)) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto const& split = *head.split_;
		auto const& projection = *assembly.plan_.cover();
		auto const grows = projection.arc_pool_capacity != cover.arc_capacity() ||
		                   projection.heap_capacity != cover.heap_capacity();
		if (grows != assembly.growth_.has_value() ||
		    (assembly.growth_ &&
		     (!cover.indexed_.valid_growth(*assembly.growth_) ||
		      assembly.growth_->arcs_.capacity() != projection.arc_pool_capacity ||
		      assembly.growth_->heap_order_.capacity() !=
		          projection.heap_capacity))) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		for (auto ordinal = std::size_t{}; ordinal < assembly.children_.size();
		     ++ordinal) {
			auto const& child = assembly.children_[ordinal];
			auto const& arc = child.arc_;
			if (child.parent_id_ != split.parent_id_ || child.ordinal_ != ordinal ||
			    arc.cell_ != split.children_[ordinal] ||
			    !general_disc_engine::IndexedCover<Real>::valid_arc(arc) ||
			    arc.range_upper_ > cover.global_upper_ ||
			    (arc.unresolved_ && arc.range_upper_ != cover.global_upper_)) {
				return std::unexpected(SupNormFailure::InvalidEnclosure);
			}
		}

		auto certificate = GeneralEvidenceCertificate<Real>::committed_direct_batch(
				cover.certificate_.fingerprint(), std::move(assembly.plan_),
				head.retained_, assembly.expected_);
		if (!certificate) {
			return std::unexpected(certificate.error());
		}
		auto historical = cover.historical_witness_;
		for (auto const& child : assembly.children_) {
			auto const& arc = child.arc_;
			if (arc.sample_lower_ > historical.magnitude_lower_bound()) {
				historical = SupNormWitness<Real>::dyadic_boundary(
						DyadicAngleProvenance{arc.cell_.center_numerator(),
				                          arc.cell_.denominator_power(),
				                          arc.cell_.lineage()},
						arc.physical_point_, rectangle_display_point(arc.physical_point_),
						arc.sample_lower_);
			}
		}

		if (assembly.growth_) {
			cover.indexed_.arcs_.swap(assembly.growth_->arcs_);
			cover.indexed_.heap_order_.swap(assembly.growth_->heap_order_);
		}
		cover.indexed_.commit_top_split(std::move(assembly.children_[0].arc_),
		                                std::move(assembly.children_[1].arc_));
		cover.historical_witness_ = std::move(historical);
		cover.certificate_ = std::move(*certificate);
		cover.next_lineage_ = split.lineage_end_;
		return {};
	}

	[[nodiscard]] static auto finalize_cover(
			general_disc_engine::Cover<Real>&& cover,
			general_disc_engine::GeneralLoopHeadToken<Real> token)
			-> std::expected<std::shared_ptr<SupNormEnclosureState<Real> const>,
	                     SupNormFailure> {
		using Builder = general_disc_engine::GeneralDirectCoverBuilder<Real>;
		if (!Builder::valid_cover(cover) ||
		    !Builder::valid_head_token(cover, token) ||
		    token.disposition_ ==
		        general_disc_engine::GeneralLoopHeadDisposition::Refinable) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto const termination =
				token.disposition_ ==
								general_disc_engine::GeneralLoopHeadDisposition::Certified
						? SupNormTermination::CertifiedTolerance
						: SupNormTermination::PrecisionStall;
		auto certificate = std::move(cover.certificate_);
		return finalize_cover_report(std::move(cover), std::move(certificate),
		                             std::nullopt, std::move(token), termination);
	}

	[[nodiscard]] static auto rejected_direct_batch(
			general_disc_engine::Cover<Real>&& cover,
			general_disc_engine::GeneralLoopHeadToken<Real> token,
			GeneralActionPlan plan,
			GeneralLedgerSnapshot prospective,
			SupNormResourceEvidence resource)
			-> std::expected<std::shared_ptr<SupNormEnclosureState<Real> const>,
	                     SupNormFailure> {
		using Builder = general_disc_engine::GeneralDirectCoverBuilder<Real>;
		if (!Builder::valid_cover(cover) ||
		    !Builder::valid_head_token(cover, token) ||
		    token.disposition_ !=
		        general_disc_engine::GeneralLoopHeadDisposition::Refinable ||
		    !token.split_ || !Builder::valid_split_token(cover, *token.split_)) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto const expected = implementation::expected_general_transition(
				GeneralAction::DirectBatch, cover.certificate_.fingerprint(), plan,
				token.retained_);
		if (!expected || !same_general_ledger(*expected, prospective)) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}

		auto certificate = GeneralEvidenceCertificate<Real>::rejected_direct_batch(
				cover.certificate_.fingerprint(), std::move(plan), token.retained_,
				prospective, snapshot_general_resource(resource));
		if (!certificate) {
			return std::unexpected(certificate.error());
		}
		auto const termination = general_resource_termination(resource.kind());
		return finalize_cover_report(
				std::move(cover), std::move(*certificate),
				std::optional<SupNormResourceEvidence>{std::move(resource)},
				std::move(token), termination);
	}

	[[nodiscard]] static auto rejected_initial_build(
			general_disc_engine::PreparedGeneralProblem<Real> problem,
			GeneralActionPlan plan,
			GeneralLedgerSnapshot prospective,
			SupNormResourceEvidence resource)
			-> std::expected<std::shared_ptr<SupNormEnclosureState<Real> const>,
	                     SupNormFailure> {
		using Builder = general_disc_engine::GeneralInitialCoverBuilder<Real>;
		if (!Builder::valid_problem(problem) ||
		    !problem.certificate_.committed_snapshot()) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto const retained = *problem.certificate_.committed_snapshot();
		auto const expected = implementation::expected_general_transition(
				GeneralAction::InitialBuild, problem.certificate_.fingerprint(), plan,
				retained);
		if (!expected || !same_general_ledger(*expected, prospective)) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}

		auto fingerprint = problem.certificate_.fingerprint();
		auto const replay = GeneralCandidateReplayMetadata<Real>{
				.source_coefficient_capacity =
						fingerprint.source_coefficient_capacity(),
				.working_coefficient_capacity =
						fingerprint.working_coefficient_capacity(),
				.working_active_span = fingerprint.working_active_span(),
				.preparation_scope = fingerprint.preparation_scope(),
				.source_coefficient_payload_bytes =
						fingerprint.source_coefficient_payload_bytes(),
				.working_coefficient_payload_bytes =
						fingerprint.working_coefficient_payload_bytes(),
				.prepared_coefficient_peak_bytes =
						fingerprint.prepared_coefficient_peak_bytes()};
		auto const support = fingerprint.support();
		auto const tail = fingerprint.tail();
		auto const config = fingerprint.config();
		auto certificate = GeneralEvidenceCertificate<Real>::rejected_initial_build(
				std::move(fingerprint), std::move(plan), retained, prospective,
				snapshot_general_resource(resource));
		if (!certificate) {
			return std::unexpected(certificate.error());
		}
		auto gap = std::move(problem.baseline_.pending_gap)
		               .consume(problem.baseline_.lower_bound,
		                        problem.baseline_.upper_bound, config);
		if (!gap) {
			return std::unexpected(gap.error());
		}
		auto reported = certificate->report_base_snapshot();
		if (reported.work.total_work_units >
		        std::numeric_limits<std::size_t>::max() - 3 ||
		    reported.work.interval_operations >
		        std::numeric_limits<std::size_t>::max() - 3) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		reported.work.total_work_units += 3;
		reported.work.interval_operations += 3;
		auto const termination = general_resource_termination(resource.kind());
		auto const report_view =
				GeneralReportView<Real>{.lower_bound = problem.baseline_.lower_bound,
		                            .upper_bound = problem.baseline_.upper_bound,
		                            .rigor = SupNormRigor::OutwardRounded,
		                            .termination = termination,
		                            .witness = &problem.baseline_.witness,
		                            .gap_certificate = &*gap};
		auto finalized = GeneralReportFinalizer<Real>::finalize(
				*certificate, reported, report_view);
		if (!finalized) {
			return std::unexpected(finalized.error());
		}
		return make_validated_enclosure_state(SupNormEnclosureCandidate<Real>{
				.lower_bound = problem.baseline_.lower_bound,
				.upper_bound = problem.baseline_.upper_bound,
				.center = finalized->fingerprint().center(),
				.radius = finalized->fingerprint().radius(),
				.rigor = SupNormRigor::OutwardRounded,
				.termination = termination,
				.analytic_method = std::nullopt,
				.support = support,
				.tail = tail,
				.witness = problem.baseline_.witness,
				.work = SupNormWork{reported.work},
				.memory = SupNormMemoryEvidence{reported.memory},
				.resource_evidence = std::move(resource),
				.gap_certificate = std::move(*gap),
				.adaptive_certificate = std::nullopt,
				.general_certificate = std::move(*finalized),
				.general_replay = replay,
				.config = config});
	}

 private:
	[[nodiscard]] static auto finalize_cover_report(
			general_disc_engine::Cover<Real>&& cover,
			GeneralEvidenceCertificate<Real> certificate,
			std::optional<SupNormResourceEvidence> resource,
			general_disc_engine::GeneralLoopHeadToken<Real> token,
			SupNormTermination termination)
			-> std::expected<std::shared_ptr<SupNormEnclosureState<Real> const>,
	                     SupNormFailure> {
		auto const lower = token.lower_bound_;
		auto const upper = token.upper_bound_;
		if (!std::isfinite(lower) || !std::isfinite(upper) || lower < Real{} ||
		    lower > upper) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}

		auto const fingerprint = certificate.fingerprint();
		auto const replay = GeneralCandidateReplayMetadata<Real>{
				.source_coefficient_capacity =
						fingerprint.source_coefficient_capacity(),
				.working_coefficient_capacity =
						fingerprint.working_coefficient_capacity(),
				.working_active_span = fingerprint.working_active_span(),
				.preparation_scope = fingerprint.preparation_scope(),
				.source_coefficient_payload_bytes =
						fingerprint.source_coefficient_payload_bytes(),
				.working_coefficient_payload_bytes =
						fingerprint.working_coefficient_payload_bytes(),
				.prepared_coefficient_peak_bytes =
						fingerprint.prepared_coefficient_peak_bytes()};
		auto reported = certificate.report_base_snapshot();
		if (reported.work.total_work_units >
		        std::numeric_limits<std::size_t>::max() - 3 ||
		    reported.work.interval_operations >
		        std::numeric_limits<std::size_t>::max() - 3) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		reported.work.total_work_units += 3;
		reported.work.interval_operations += 3;
		auto const report_view =
				GeneralReportView<Real>{.lower_bound = lower,
		                            .upper_bound = upper,
		                            .rigor = SupNormRigor::OutwardRounded,
		                            .termination = termination,
		                            .witness = &cover.historical_witness_,
		                            .gap_certificate = &token.gap_};
		auto finalized = GeneralReportFinalizer<Real>::finalize(
				certificate, reported, report_view);
		if (!finalized) {
			return std::unexpected(finalized.error());
		}
		return make_validated_enclosure_state(SupNormEnclosureCandidate<Real>{
				.lower_bound = lower,
				.upper_bound = upper,
				.center = fingerprint.center(),
				.radius = fingerprint.radius(),
				.rigor = SupNormRigor::OutwardRounded,
				.termination = termination,
				.analytic_method = std::nullopt,
				.support = fingerprint.support(),
				.tail = fingerprint.tail(),
				.witness = cover.historical_witness_,
				.work = SupNormWork{reported.work},
				.memory = SupNormMemoryEvidence{reported.memory},
				.resource_evidence = std::move(resource),
				.gap_certificate = std::move(token.gap_),
				.adaptive_certificate = std::nullopt,
				.general_certificate = std::move(*finalized),
				.general_replay = replay,
				.config = fingerprint.config()});
	}

 public:
	GeneralCoverCommitter() = delete;
};

}  // namespace general_disc

namespace general_disc_engine {

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto run_general_cover(Cover<Real>&& source)
		-> std::expected<std::shared_ptr<SupNormEnclosureState<Real> const>,
                     SupNormFailure> {
	auto cover = std::move(source);
	for (;;) {
		auto head = GeneralDirectCoverBuilder<Real>::preflight(cover);
		if (!head) {
			return std::unexpected(head.error());
		}
		if (head->disposition() != GeneralLoopHeadDisposition::Refinable) {
			return general_disc::GeneralCoverCommitter<Real>::finalize_cover(
					std::move(cover), std::move(*head));
		}

		auto plan = general_disc::GeneralCoverCommitter<Real>::plan_direct_batch(
				cover, *head);
		if (!plan) {
			return std::unexpected(plan.error());
		}
		if (!cover.certificate().committed_snapshot()) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto const retained = *cover.certificate().committed_snapshot();
		auto prospective =
				general_disc::implementation::expected_general_transition(
						general_disc::GeneralAction::DirectBatch,
						cover.certificate().fingerprint(), *plan, retained);
		if (!prospective) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto selected = DiscNormResourceSelector::select_general_cover_action(
				general_disc::GeneralAction::DirectBatch, retained, *prospective,
				cover.certificate().fingerprint().config());
		if (!selected) {
			return std::unexpected(selected.error());
		}
		if (std::holds_alternative<SupNormResourceEvidence>(*selected)) {
			return general_disc::GeneralCoverCommitter<Real>::rejected_direct_batch(
					std::move(cover), std::move(*head), std::move(*plan), *prospective,
					std::get<SupNormResourceEvidence>(std::move(*selected)));
		}
		if (!std::holds_alternative<DiscNormResourceSelector::ResourcesCleared>(
						*selected)) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto assembly = GeneralDirectCoverBuilder<Real>::build(
				cover, std::move(*head), std::move(*plan), *prospective);
		if (!assembly) {
			return std::unexpected(assembly.error());
		}
		auto committed = general_disc::GeneralCoverCommitter<Real>::direct_batch(
				cover, std::move(*assembly));
		if (!committed) {
			return std::unexpected(committed.error());
		}
	}
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto prepare_general_working(
		std::shared_ptr<CertifiedDiscNormInputState<Real> const> source_owner,
		DiscNormSourceMetadata<Real> const& source,
		DiscNormWorkLedger* ledger,
		SupNormConfig<Real> const& config)
		-> std::expected<std::shared_ptr<SupNormEnclosureState<Real> const>,
                     SupNormFailure> {
	auto outcome = stage_general_preparation(std::move(source_owner), source,
	                                         ledger, config);
	if (!outcome) {
		return std::unexpected(outcome.error());
	}
	if (std::holds_alternative<
					std::shared_ptr<SupNormEnclosureState<Real> const>>(*outcome)) {
		return std::get<std::shared_ptr<SupNormEnclosureState<Real> const>>(
				std::move(*outcome));
	}

	auto problem = std::get<PreparedGeneralProblem<Real>>(std::move(*outcome));
	auto const& preparation = problem.preparation_certificate();
	if (!preparation.committed_snapshot()) {
		return std::unexpected(SupNormFailure::InvalidEnclosure);
	}
	if (!preparation.fingerprint().support().retained_nonzero_support()) {
		return general_disc::GeneralCoverCommitter<Real>::empty_retained_completion(
				std::move(problem));
	}
	auto const retained = *preparation.committed_snapshot();
	auto const initial_grid = report_validation::initial_grid_requirement(
			preparation.fingerprint().support().retained_nonzero_support(),
			config.minimum_grid_size());
	if (!initial_grid) {
		return std::unexpected(initial_grid.error());
	}
	auto plan = general_disc::GeneralCoverCommitter<Real>::plan_initial_build(
			preparation.fingerprint(), retained, *initial_grid);
	if (!plan) {
		return std::unexpected(plan.error());
	}
	auto prospective = general_disc::implementation::expected_general_transition(
			general_disc::GeneralAction::InitialBuild, preparation.fingerprint(),
			*plan, retained);
	if (!prospective) {
		return std::unexpected(SupNormFailure::InvalidEnclosure);
	}
	auto selected = DiscNormResourceSelector::select_general_cover_action(
			general_disc::GeneralAction::InitialBuild, retained, *prospective,
			config);
	if (!selected) {
		return std::unexpected(selected.error());
	}
	if (std::holds_alternative<SupNormResourceEvidence>(*selected)) {
		return general_disc::GeneralCoverCommitter<Real>::rejected_initial_build(
				std::move(problem), std::move(*plan), *prospective,
				std::get<SupNormResourceEvidence>(std::move(*selected)));
	}
	if (!std::holds_alternative<DiscNormResourceSelector::ResourcesCleared>(
					*selected)) {
		return std::unexpected(SupNormFailure::InvalidEnclosure);
	}
	auto assembly = GeneralInitialCoverBuilder<Real>::build(
			std::move(problem), std::move(*plan), *prospective);
	if (!assembly) {
		return std::unexpected(assembly.error());
	}
	auto cover = general_disc::GeneralCoverCommitter<Real>::initial_build(
			std::move(*assembly));
	if (!cover) {
		return std::unexpected(cover.error());
	}
	return run_general_cover(std::move(*cover));
}

}  // namespace general_disc_engine

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto analytic_disc_norm_state(
		std::shared_ptr<CertifiedDiscNormInputState<Real> const> source_owner,
		SupNormConfig<Real> const& config)
		-> std::expected<std::shared_ptr<SupNormEnclosureState<Real> const>,
                     SupNormFailure> {
	if (!source_owner) {
		return std::unexpected(SupNormFailure::InvalidEnclosure);
	}
	auto const& polynomial = source_owner->polynomial;
	auto const center = source_owner->center;
	auto const radius = source_owner->radius;
	if (!std::isfinite(center.real()) || !std::isfinite(center.imag())) {
		return std::unexpected(SupNormFailure::NonFiniteCenter);
	}
	if (!std::isfinite(radius) || radius < Real{}) {
		return std::unexpected(SupNormFailure::InvalidRadius);
	}
	auto environment = validate_disc_norm_floating_environment<Real>();
	if (!environment) {
		return std::unexpected(environment.error());
	}
	auto source = rescan_disc_norm_source(polynomial);
	if (!source) {
		return std::unexpected(source.error());
	}
	if (!same_optional(source->allocated_range,
	                   source_owner->source_allocated_range, same_range) ||
	    !same_optional(source->nonzero_support,
	                   source_owner->source_nonzero_support,
	                   report_validation::same_support) ||
	    source->coefficient_payload_bytes !=
	        source_owner->source_coefficient_payload_bytes) {
		return std::unexpected(SupNormFailure::InvalidSupport);
	}
	auto ledger = DiscNormWorkLedger{};
	auto const negative_laurent_support =
			source->basis == Basis::Laurent && source->nonzero_support &&
			source->nonzero_support->first_exponent() < 0;
	if (negative_laurent_support) {
		auto contains_zero =
				closed_disc_contains_zero_exact(center, radius, &ledger);
		if (!contains_zero) {
			return std::unexpected(contains_zero.error());
		}
		if (*contains_zero) {
			auto const scans = source->coefficient_count;
			auto const pole_categories = std::array{scans, ledger.interval_operations,
			                                        ledger.exact_geometry_proofs};
			auto total = report_validation::checked_sum(pole_categories);
			if (!total) {
				return std::unexpected(total.error());
			}
			return make_validated_enclosure_state(SupNormEnclosureCandidate<Real>{
					.lower_bound = std::numeric_limits<Real>::infinity(),
					.upper_bound = std::numeric_limits<Real>::infinity(),
					.center = center,
					.radius = radius,
					.rigor = SupNormRigor::Exact,
					.termination = SupNormTermination::LaurentPole,
					.analytic_method = std::nullopt,
					.support =
							SupNormSupportEvidence<Real>{
									source->basis, source->basis, source->parameters,
									source->allocated_range, source->nonzero_support,
									std::nullopt, source->nonzero_support},
					.tail = SupNormTailEvidence<Real>{config.tail_policy(),
			                                      config.coefficient_threshold(),
			                                      false, 0, Real{}, Real{}},
					.witness = std::nullopt,
					.work =
							SupNormWork{
									{.total_work_units = *total,
			             .coefficient_scans = scans,
			             .interval_operations = ledger.interval_operations,
			             .exact_geometry_proofs = ledger.exact_geometry_proofs}},
					.memory =
							SupNormMemoryEvidence{{.source_coefficient_payload_bytes =
			                                   source->coefficient_payload_bytes}},
					.resource_evidence = std::nullopt,
					.gap_certificate = std::nullopt,
					.adaptive_certificate = std::nullopt,
					.general_certificate = std::nullopt,
					.general_replay = std::nullopt,
					.config = config});
		}
	}
	auto method = [&]() -> std::optional<SupNormAnalyticMethod> {
		if (!source->nonzero_support) {
			return SupNormAnalyticMethod::Zero;
		}
		if (source->nonzero_support->nonzero_count() == 1 &&
		    source->nonzero_support->first_exponent() == 0 &&
		    source->nonzero_support->last_exponent() == 0) {
			return SupNormAnalyticMethod::Constant;
		}
		if (radius == Real{}) {
			return SupNormAnalyticMethod::PointDisc;
		}
		if (source->nonzero_support->nonzero_count() == 1 &&
		    (source->basis == Basis::Monomial || source->basis == Basis::Laurent)) {
			return SupNormAnalyticMethod::SingleMonomial;
		}
		return std::nullopt;
	}();
	auto const phase_three_route =
			center == std::complex<Real>{} && radius == Real{1} &&
			(source->basis == Basis::Monomial || source->basis == Basis::Laurent);
	if (!method && !phase_three_route) {
		return general_disc_engine::prepare_general_working(
				std::move(source_owner), *source, &ledger, config);
	}
	auto tail =
			prepare_tail(polynomial, *source, center, radius, config, &ledger);
	if (!tail) {
		return std::unexpected(tail.error());
	}
	if (!method) {
		if (center == std::complex<Real>{} && radius == Real{1} &&
		    (source->basis == Basis::Monomial || source->basis == Basis::Laurent)) {
			auto adaptive = adaptive_centered_unit_state(polynomial, *source, *tail,
			                                             config, &ledger);
			if (adaptive) {
				return adaptive;
			}
			if (adaptive.error() != SupNormFailure::UnsupportedCertifiedBasis) {
				return std::unexpected(adaptive.error());
			}
		}
		auto upper = native_disc_upper_bound(polynomial, *tail, center, radius,
		                                     config, &ledger);
		if (!upper) {
			return std::unexpected(upper.error());
		}
		auto theta_zero =
				theta_zero_boundary_point_enclosure(center, radius, &ledger);
		if (!theta_zero) {
			return std::unexpected(theta_zero.error());
		}
		auto point_value = std::visit(
				[&](auto const& source_polynomial) {
					return evaluate_native_at_rectangle(source_polynomial, *theta_zero,
			                                        source->nonzero_support);
				},
				polynomial);
		if (!point_value) {
			return std::unexpected(point_value.error());
		}
		auto point_magnitude = rectangular::magnitude(*point_value);
		if (!point_magnitude) {
			return std::unexpected(point_magnitude.error());
		}
		auto point_charged = charge_interval_operations(&ledger);
		if (!point_charged) {
			return std::unexpected(point_charged.error());
		}
		auto const lower_bound = point_magnitude->lower_unchecked();
		auto const upper_bound = upper->upper_bound;
		if (!std::isfinite(lower_bound) || !std::isfinite(upper_bound) ||
		    lower_bound < Real{} || lower_bound > upper_bound) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}

		if ((source->basis == Basis::Monomial || source->basis == Basis::Laurent) &&
		    source->nonzero_support) {
			auto const first = source->nonzero_support->first_exponent();
			if (first != 0) {
				auto const magnitude = static_cast<std::uint64_t>(
						first > 0 ? static_cast<std::int64_t>(first)
											: -static_cast<std::int64_t>(first));
				auto power_work = power_multiplication_work(magnitude);
				if (!power_work) {
					return std::unexpected(power_work.error());
				}
				auto charged = charge_interval_operations(&ledger, *power_work);
				if (!charged) {
					return std::unexpected(charged.error());
				}
				if (first < 0) {
					charged = charge_interval_operations(&ledger);
					if (!charged) {
						return std::unexpected(charged.error());
					}
				}
			}
		}

		auto witness = SupNormWitness<Real>::dyadic_boundary(
				DyadicAngleProvenance{0, 0, 0}, *theta_zero,
				rectangle_display_point(*theta_zero), lower_bound);
		auto gap =
				SupNormGapCertificate<Real>::create(lower_bound, upper_bound, config);
		if (!gap) {
			return std::unexpected(gap.error());
		}
		auto gap_charged = charge_interval_operations(&ledger, 3);
		if (!gap_charged) {
			return std::unexpected(gap_charged.error());
		}

		auto coefficient_scans = report_validation::checked_sum(
				std::array{source->coefficient_count,
		               config.tail_policy() == CoefficientTailPolicy::Threshold
		                   ? source->coefficient_count
		                   : std::size_t{},
		               upper->coefficient_scans});
		if (!coefficient_scans) {
			return std::unexpected(coefficient_scans.error());
		}
		auto point_recurrence_steps = native_point_recurrence_steps(*source);
		if (!point_recurrence_steps) {
			return std::unexpected(point_recurrence_steps.error());
		}
		auto recurrence_steps = report_validation::checked_sum(
				std::array{*point_recurrence_steps, upper->recurrence_steps});
		if (!recurrence_steps) {
			return std::unexpected(recurrence_steps.error());
		}
		auto total_work = report_validation::checked_sum(
				std::array{*coefficient_scans, *recurrence_steps, std::size_t{1},
		               ledger.interval_operations, ledger.exact_geometry_proofs});
		if (!total_work) {
			return std::unexpected(total_work.error());
		}

		auto retained_count =
				report_validation::retained_coefficient_count(tail->retained_support);
		if (!retained_count) {
			return std::unexpected(retained_count.error());
		}
		if (*retained_count > std::numeric_limits<std::size_t>::max() /
		                          sizeof(ComplexRectangle<Real>)) {
			return std::unexpected(SupNormFailure::ResourceOverflow);
		}
		auto const required_workspace =
				*retained_count * sizeof(ComplexRectangle<Real>);
		auto initial_grid = report_validation::initial_grid_requirement(
				tail->retained_support, config.minimum_grid_size());
		if (!initial_grid) {
			return std::unexpected(initial_grid.error());
		}
		auto termination = SupNormTermination::PrecisionStall;
		auto resource = std::optional<SupNormResourceEvidence>{};
		if (gap->certified()) {
			termination = SupNormTermination::CertifiedTolerance;
		} else {
			auto const exact_adaptive_initial =
					center == std::complex<Real>{} && radius == Real{1} &&
					(source->basis == Basis::Monomial ||
			     source->basis == Basis::Laurent) &&
					tail->retained_support &&
					tail->retained_support->first_exponent() >= 0;
			auto initial = std::optional<adaptive::InitialEvidence<Real>>{};
			if (exact_adaptive_initial) {
				auto planned = adaptive::make_initial_evidence<Real>(
						*retained_count, *initial_grid, source->coefficient_payload_bytes);
				if (!planned) {
					return std::unexpected(adaptive_engine::map_failure(planned.error()));
				}
				initial.emplace(std::move(*planned));
			}
			auto const workspace_requirement =
					initial ? SupNormResourceRequirement::exact(
												initial->memory().logical_workspace_peak_bytes())
									: SupNormResourceRequirement::at_least(required_workspace);
			auto const work_requirement =
					initial ? SupNormResourceRequirement::exact(
												initial->work().adaptive_work_units())
									: SupNormResourceRequirement::at_least(*initial_grid);
			auto selected = DiscNormResourceSelector::select(
					DiscNormResourceSelector::Requirements{
							.workspace_peak_bytes = workspace_requirement,
							.live_arcs = SupNormResourceRequirement::exact(*initial_grid),
							.grid_size = SupNormResourceRequirement::exact(*initial_grid),
							.refinement_count = std::nullopt,
							.adaptive_work = work_requirement},
					DiscNormResourceSelector::Current{0, 0, 0, 0, 0}, config);
			if (!selected) {
				return std::unexpected(selected.error());
			}
			if (!std::holds_alternative<SupNormResourceEvidence>(*selected)) {
				return std::unexpected(SupNormFailure::UnsupportedCertifiedBasis);
			}
			resource = std::get<SupNormResourceEvidence>(std::move(*selected));
			switch (resource->kind()) {
				case SupNormResourceKind::WorkspacePeakBytes:
				case SupNormResourceKind::LiveArcs:
					termination = SupNormTermination::MemoryLimit;
					break;
				case SupNormResourceKind::GridSize:
					termination = SupNormTermination::GridLimit;
					break;
				case SupNormResourceKind::RefinementCount:
					termination = SupNormTermination::RefinementLimit;
					break;
				case SupNormResourceKind::AdaptiveWork:
					termination = SupNormTermination::WorkLimit;
					break;
			}
		}

		return make_validated_enclosure_state(SupNormEnclosureCandidate<Real>{
				.lower_bound = lower_bound,
				.upper_bound = upper_bound,
				.center = center,
				.radius = radius,
				.rigor = SupNormRigor::OutwardRounded,
				.termination = termination,
				.analytic_method = std::nullopt,
				.support =
						SupNormSupportEvidence<Real>{
								source->basis, source->basis, source->parameters,
								source->allocated_range, source->nonzero_support, std::nullopt,
								tail->retained_support},
				.tail = SupNormTailEvidence<Real>{config.tail_policy(),
		                                      config.coefficient_threshold(), true,
		                                      tail->discarded_count,
		                                      tail->discarded_l1_upper,
		                                      tail->weighted_upper},
				.witness = std::move(witness),
				.work = SupNormWork{{.total_work_units = *total_work,
		                         .coefficient_scans = *coefficient_scans,
		                         .native_recurrence_steps = *recurrence_steps,
		                         .point_evaluations = 1,
		                         .interval_operations = ledger.interval_operations,
		                         .exact_geometry_proofs =
		                             ledger.exact_geometry_proofs}},
				.memory =
						SupNormMemoryEvidence{{.source_coefficient_payload_bytes =
		                                   source->coefficient_payload_bytes}},
				.resource_evidence = std::move(resource),
				.gap_certificate = *gap,
				.adaptive_certificate = std::nullopt,
				.general_certificate = std::nullopt,
				.general_replay = std::nullopt,
				.config = config});
	}
	auto bounds = [&]()
			-> std::expected<quest_qsvt::intervals::interval<Real>, SupNormFailure> {
		switch (*method) {
			case SupNormAnalyticMethod::Zero:
				return quest_qsvt::intervals::interval<Real>::point(Real{});
			case SupNormAnalyticMethod::Constant: {
				auto const& coefficient = source->sole_nonzero_coefficient;
				if (!coefficient) {
					return std::unexpected(SupNormFailure::InvalidSupport);
				}
				return finite_complex_magnitude_enclosure(*coefficient, &ledger);
			}
			case SupNormAnalyticMethod::PointDisc: {
				auto value = std::visit(
						[&](auto const& source_polynomial) {
							return evaluate_native_at_point(source_polynomial, center,
					                                    source->nonzero_support);
						},
						polynomial);
				if (!value) {
					return std::unexpected(value.error());
				}
				return rectangular::magnitude(*value);
			}
			case SupNormAnalyticMethod::SingleMonomial: {
				auto const& coefficient = source->sole_nonzero_coefficient;
				if (!coefficient) {
					return std::unexpected(SupNormFailure::InvalidSupport);
				}
				return analytic_monomial_norm(*coefficient,
				                              source->nonzero_support->first_exponent(),
				                              center, radius, &ledger);
			}
		}
		return std::unexpected(SupNormFailure::InvalidEnclosure);
	}();
	if (!bounds || bounds->is_empty() ||
	    !std::isfinite(bounds->lower_unchecked()) ||
	    !std::isfinite(bounds->upper_unchecked())) {
		return std::unexpected(bounds ? SupNormFailure::OutwardArithmeticFailure
		                              : bounds.error());
	}
	if (*method == SupNormAnalyticMethod::PointDisc &&
	    (source->basis == Basis::Monomial || source->basis == Basis::Laurent) &&
	    source->nonzero_support) {
		auto const first = source->nonzero_support->first_exponent();
		if (first != 0) {
			auto const magnitude = static_cast<std::uint64_t>(
					first > 0 ? static_cast<std::int64_t>(first)
										: -static_cast<std::int64_t>(first));
			auto offset_work = power_multiplication_work(magnitude);
			if (!offset_work) {
				return std::unexpected(offset_work.error());
			}
			auto offset_charged = charge_interval_operations(&ledger, *offset_work);
			if (!offset_charged) {
				return std::unexpected(offset_charged.error());
			}
			if (first < 0) {
				offset_charged = charge_interval_operations(&ledger);
				if (!offset_charged) {
					return std::unexpected(offset_charged.error());
				}
			}
		}
	}
	auto witness = [&]() -> std::expected<SupNormWitness<Real>, SupNormFailure> {
		auto const lower = bounds->lower_unchecked();
		if (*method == SupNormAnalyticMethod::Zero ||
		    *method == SupNormAnalyticMethod::Constant ||
		    *method == SupNormAnalyticMethod::PointDisc) {
			return SupNormWitness<Real>::center_point(rectangular::point(center),
			                                          center, lower);
		}
		auto const exponent = source->nonzero_support->first_exponent();
		if (exponent > 0 && center == std::complex<Real>{}) {
			auto point = theta_zero_boundary_point_enclosure(center, radius, &ledger);
			if (!point) {
				return std::unexpected(point.error());
			}
			return SupNormWitness<Real>::dyadic_boundary(
					DyadicAngleProvenance{0, 0, 0}, *point,
					rectangle_display_point(*point), lower);
		}
		auto const direction =
				exponent > 0 ? RadialDirection::Outward : RadialDirection::Inward;
		auto point =
				radial_boundary_point_enclosure(center, radius, direction, &ledger);
		if (!point) {
			return std::unexpected(point.error());
		}
		return exponent > 0 ? SupNormWitness<Real>::analytic_radial_outward(
															*point, rectangle_display_point(*point), lower)
		                    : SupNormWitness<Real>::analytic_radial_inward(
															*point, rectangle_display_point(*point), lower);
	}();
	if (!witness) {
		return std::unexpected(witness.error());
	}
	auto gap = SupNormGapCertificate<Real>::create(
			bounds->lower_unchecked(), bounds->upper_unchecked(), config);
	if (!gap) {
		return std::unexpected(gap.error());
	}
	auto gap_charged = charge_interval_operations(&ledger, 3);
	if (!gap_charged) {
		return std::unexpected(gap_charged.error());
	}
	auto coefficient_scans = source->coefficient_count;
	if (config.tail_policy() == CoefficientTailPolicy::Threshold) {
		if (coefficient_scans >
		    std::numeric_limits<std::size_t>::max() - source->coefficient_count) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		coefficient_scans += source->coefficient_count;
	}
	auto recurrence_steps = std::size_t{};
	if (*method == SupNormAnalyticMethod::PointDisc) {
		auto active_steps = native_point_recurrence_steps(*source);
		if (!active_steps) {
			return std::unexpected(active_steps.error());
		}
		recurrence_steps = *active_steps;
	}
	auto const point_evaluations = *method == SupNormAnalyticMethod::PointDisc
	                                   ? std::size_t{1}
	                                   : std::size_t{};
	auto const categories =
			std::array{coefficient_scans, recurrence_steps, point_evaluations,
	               ledger.interval_operations, ledger.exact_geometry_proofs};
	auto total_work = report_validation::checked_sum(categories);
	if (!total_work) {
		return std::unexpected(total_work.error());
	}
	return make_validated_enclosure_state(SupNormEnclosureCandidate<Real>{
			.lower_bound = bounds->lower_unchecked(),
			.upper_bound = bounds->upper_unchecked(),
			.center = center,
			.radius = radius,
			.rigor = bounds->lower_unchecked() == bounds->upper_unchecked()
	                 ? SupNormRigor::Exact
	                 : SupNormRigor::OutwardRounded,
			.termination = SupNormTermination::AnalyticCompletion,
			.analytic_method = method,
			.support =
					SupNormSupportEvidence<Real>{
							source->basis, source->basis, source->parameters,
							source->allocated_range, source->nonzero_support, std::nullopt,
							tail->retained_support},
			.tail = SupNormTailEvidence<Real>{config.tail_policy(),
	                                      config.coefficient_threshold(), true,
	                                      tail->discarded_count,
	                                      tail->discarded_l1_upper,
	                                      tail->weighted_upper},
			.witness = *witness,
			.work =
					SupNormWork{{.total_work_units = *total_work,
	                     .coefficient_scans = coefficient_scans,
	                     .native_recurrence_steps = recurrence_steps,
	                     .point_evaluations = point_evaluations,
	                     .interval_operations = ledger.interval_operations,
	                     .exact_geometry_proofs = ledger.exact_geometry_proofs}},
			.memory = SupNormMemoryEvidence{{.source_coefficient_payload_bytes =
	                                         source->coefficient_payload_bytes}},
			.resource_evidence = std::nullopt,
			.gap_certificate = *gap,
			.adaptive_certificate = std::nullopt,
			.general_certificate = std::nullopt,
			.general_replay = std::nullopt,
			.config = config});
}

}  // namespace qsp_tools::polynomial::detail

#pragma once

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <optional>
#include <type_traits>
#include <utility>

#include "disc_norm_general_evidence.hpp"

namespace qsp_tools::polynomial::detail::general_disc {

template <quest_qsvt::intervals::production_interval_endpoint Real>
class GeneralEvidenceTestAccess {
 public:
	using Certificate = GeneralEvidenceCertificate<Real>;

	[[nodiscard]] static constexpr auto native_completion_plan()
			-> GeneralActionPlan {
		return GeneralActionPlan::native_completion();
	}

	[[nodiscard]] static constexpr auto conversion_and_classification()
			-> GeneralActionPlan {
		return GeneralActionPlan::conversion_and_classification();
	}

	[[nodiscard]] static constexpr auto trim_execution(
			GeneralTrimExecutionPlan plan) -> GeneralActionPlan {
		return GeneralActionPlan::trim_execution(plan);
	}

	[[nodiscard]] static constexpr auto initial_build(
			GeneralWorkDelta work,
			GeneralCoverProjection projection) -> GeneralActionPlan {
		return GeneralActionPlan::initial_build(work, projection);
	}

	[[nodiscard]] static constexpr auto direct_batch(
			GeneralWorkDelta work,
			GeneralCoverProjection projection) -> GeneralActionPlan {
		return GeneralActionPlan::direct_batch(work, projection);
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

	[[nodiscard]] static constexpr auto native_completion(
			GeneralFingerprint<Real> fingerprint,
			GeneralLedgerSnapshot retained)
			-> std::expected<Certificate, SupNormFailure> {
		return Certificate::native_completion(std::move(fingerprint), retained);
	}

	[[nodiscard]] static constexpr auto committed_initial_build(
			GeneralFingerprint<Real> fingerprint,
			GeneralActionPlan plan,
			GeneralLedgerSnapshot retained,
			GeneralLedgerSnapshot committed)
			-> std::expected<Certificate, SupNormFailure> {
		return Certificate::committed_initial_build(
				std::move(fingerprint), std::move(plan), retained, committed);
	}

	[[nodiscard]] static constexpr auto rejected_initial_build(
			GeneralFingerprint<Real> fingerprint,
			GeneralActionPlan plan,
			GeneralLedgerSnapshot retained,
			GeneralLedgerSnapshot prospective,
			GeneralResourceSnapshot resource)
			-> std::expected<Certificate, SupNormFailure> {
		return Certificate::rejected_initial_build(
				std::move(fingerprint), std::move(plan), retained, prospective,
				std::move(resource));
	}

	[[nodiscard]] static constexpr auto committed_direct_batch(
			GeneralFingerprint<Real> fingerprint,
			GeneralActionPlan plan,
			GeneralLedgerSnapshot retained,
			GeneralLedgerSnapshot committed)
			-> std::expected<Certificate, SupNormFailure> {
		return Certificate::committed_direct_batch(
				std::move(fingerprint), std::move(plan), retained, committed);
	}

	[[nodiscard]] static constexpr auto rejected_direct_batch(
			GeneralFingerprint<Real> fingerprint,
			GeneralActionPlan plan,
			GeneralLedgerSnapshot retained,
			GeneralLedgerSnapshot prospective,
			GeneralResourceSnapshot resource)
			-> std::expected<Certificate, SupNormFailure> {
		return Certificate::rejected_direct_batch(std::move(fingerprint),
		                                          std::move(plan), retained,
		                                          prospective, std::move(resource));
	}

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

}  // namespace qsp_tools::polynomial::detail::general_disc

namespace qsp_disc_norm_general_test {

namespace polynomial = qsp_tools::polynomial;
namespace general = qsp_tools::polynomial::detail::general_disc;

using Real = double;
using Rectangle = polynomial::ComplexRectangle<Real>;
using Access = general::GeneralEvidenceTestAccess<Real>;
using Fingerprint = general::GeneralFingerprint<Real>;
using Snapshot = general::GeneralLedgerSnapshot;

inline constexpr auto source_count = std::size_t{3};
inline constexpr auto active_count = std::size_t{2};
inline constexpr auto initial_grid = std::size_t{8};
inline constexpr auto rectangle_bytes = sizeof(Rectangle);
inline constexpr auto source_payload_bytes = source_count * sizeof(std::complex<Real>);
inline constexpr auto dense_working_bytes = source_count * rectangle_bytes;
inline constexpr auto active_working_bytes = active_count * rectangle_bytes;

inline constexpr auto chebyshev_conversion_bytes = 12 * rectangle_bytes;
inline constexpr auto chebyshev_preparation_bytes = 12 * rectangle_bytes;
inline constexpr auto chebyshev_conversion_logical_bytes = 12 * rectangle_bytes;
inline constexpr auto chebyshev_preparation_logical_bytes = 12 * rectangle_bytes;

inline constexpr auto monomial_conversion_bytes = 3 * rectangle_bytes;
inline constexpr auto monomial_preparation_bytes = 8 * rectangle_bytes;
inline constexpr auto monomial_conversion_logical_bytes =
		(3 * rectangle_bytes) + source_count;
inline constexpr auto monomial_preparation_logical_bytes =
		(8 * rectangle_bytes) + source_count;

[[nodiscard]] inline auto make_support(polynomial::Basis source_basis,
                                std::size_t retained_count)
		-> polynomial::SupNormSupportEvidence<Real> {
	auto const retained =
			retained_count == 0
					? std::optional<polynomial::CoefficientSupport>{}
					: std::optional{polynomial::CoefficientSupport{
								0, static_cast<int>(retained_count - 1), retained_count}};
	auto const source =
			source_basis == polynomial::Basis::Monomial ||
							source_basis == polynomial::Basis::Laurent
					? retained
					: std::optional{polynomial::CoefficientSupport{0, 2, source_count}};
	return {source_basis,
	        source_basis == polynomial::Basis::Laurent
	            ? polynomial::Basis::Laurent
	            : polynomial::Basis::Monomial,
	        polynomial::BasisParams<Real>{},
	        polynomial::ExponentRange{0, 2},
	        source,
	        retained,
	        retained};
}

[[nodiscard]] inline auto make_preconversion_support(polynomial::Basis source_basis)
		-> polynomial::SupNormSupportEvidence<Real> {
	return {source_basis,
	        source_basis,
	        polynomial::BasisParams<Real>{},
	        polynomial::ExponentRange{0, 2},
	        polynomial::CoefficientSupport{0, 2, source_count},
	        std::nullopt,
	        polynomial::CoefficientSupport{0, 2, source_count}};
}

[[nodiscard]] inline auto make_tail(std::size_t retained_count)
		-> polynomial::SupNormTailEvidence<Real> {
	return {polynomial::CoefficientTailPolicy::ExactZero,
	        Real{},
	        true,
	        source_count - retained_count,
	        Real{},
	        Real{}};
}

[[nodiscard]] inline auto make_fingerprint(
		polynomial::Basis source_basis,
		general::GeneralPreparationScope scope,
		std::size_t retained_count,
		std::size_t source_capacity = source_count,
		std::size_t working_capacity = source_count,
		std::size_t source_bytes = source_payload_bytes,
		std::size_t working_bytes = dense_working_bytes,
		std::optional<std::size_t> prepared_bytes = std::nullopt,
		polynomial::SupNormConfig<Real> config = {},
		std::optional<std::size_t> active_span = std::nullopt,
		std::optional<polynomial::SupNormSupportEvidence<Real>> support_override =
				std::nullopt,
		std::optional<polynomial::SupNormTailEvidence<Real>> tail_override =
				std::nullopt,
		std::complex<Real> center = {0.25, -0.5},
		Real radius = 1.25) -> Fingerprint {
	auto const expected_prepared = [&] {
		if (source_basis == polynomial::Basis::Monomial ||
		    source_basis == polynomial::Basis::Laurent) {
			return scope == general::GeneralPreparationScope::ConversionOnly
			           ? monomial_conversion_bytes
			           : monomial_preparation_bytes;
		}
		return scope == general::GeneralPreparationScope::ConversionOnly
		           ? chebyshev_conversion_bytes
		           : chebyshev_preparation_bytes;
	}();
	return Fingerprint{
			center,
			radius,
			std::move(config),
			support_override.value_or(make_support(source_basis, retained_count)),
			tail_override.value_or(make_tail(retained_count)),
			source_capacity,
			working_capacity,
			active_span.value_or(retained_count),
			scope,
			source_bytes,
			working_bytes,
			prepared_bytes.value_or(expected_prepared)};
}

[[nodiscard]] inline auto make_unapplied_tail()
		-> polynomial::SupNormTailEvidence<Real> {
	return {polynomial::CoefficientTailPolicy::ExactZero,
	        Real{},
	        false,
	        0,
	        Real{},
	        Real{}};
}

[[nodiscard]] inline auto make_native_fingerprint(
		polynomial::SupNormConfig<Real> config = {},
		std::size_t source_capacity = source_count,
		std::size_t working_capacity = 0,
		std::size_t active_span = 0,
		std::size_t source_bytes = source_payload_bytes,
		std::size_t working_bytes = 0,
		std::size_t prepared_bytes = 0,
		std::optional<polynomial::SupNormSupportEvidence<Real>> support_override =
				std::nullopt,
		std::optional<polynomial::SupNormTailEvidence<Real>> tail_override =
				std::nullopt,
		general::GeneralPreparationScope scope =
				general::GeneralPreparationScope::NativeOnly,
		std::complex<Real> center = {0.25, -0.5},
		Real radius = 1.25) -> Fingerprint {
	return Fingerprint{center,
	                   radius,
	                   std::move(config),
	                   support_override.value_or(make_preconversion_support(
												 polynomial::Basis::Chebyshev)),
	                   tail_override.value_or(make_unapplied_tail()),
	                   source_capacity,
	                   working_capacity,
	                   active_span,
	                   scope,
	                   source_bytes,
	                   working_bytes,
	                   prepared_bytes};
}

[[nodiscard]] inline auto make_preconversion_fingerprint(
		polynomial::SupNormConfig<Real> config = {}) -> Fingerprint {
	return make_fingerprint(
			polynomial::Basis::Chebyshev,
			general::GeneralPreparationScope::ConversionOnly, source_count,
			source_count, source_count, source_payload_bytes, dense_working_bytes,
			chebyshev_conversion_bytes, std::move(config), source_count,
			make_preconversion_support(polynomial::Basis::Chebyshev),
			make_unapplied_tail());
}

[[nodiscard]] inline auto make_unapplied_full_fingerprint(
		polynomial::Basis source_basis = polynomial::Basis::Chebyshev,
		polynomial::SupNormConfig<Real> config = {}) -> Fingerprint {
	return make_fingerprint(
			source_basis, general::GeneralPreparationScope::ConversionAndTrim,
			active_count, source_count, source_count, source_payload_bytes,
			dense_working_bytes, std::nullopt, std::move(config), active_count,
			std::nullopt, make_unapplied_tail());
}

[[nodiscard]] inline auto chebyshev_conversion_fingerprint() -> Fingerprint {
	return make_fingerprint(polynomial::Basis::Chebyshev,
	                        general::GeneralPreparationScope::ConversionOnly,
	                        source_count);
}

[[nodiscard]] inline auto chebyshev_full_fingerprint() -> Fingerprint {
	return make_fingerprint(polynomial::Basis::Chebyshev,
	                        general::GeneralPreparationScope::ConversionAndTrim,
	                        active_count);
}

[[nodiscard]] inline auto monomial_full_fingerprint() -> Fingerprint {
	return make_fingerprint(polynomial::Basis::Monomial,
	                        general::GeneralPreparationScope::ConversionAndTrim,
	                        active_count);
}

[[nodiscard]] inline auto baseline(Fingerprint const& fingerprint) -> Snapshot {
	return {.memory = {.source_coefficient_payload_bytes =
	                       fingerprint.source_coefficient_payload_bytes()},
	        .stage = general::GeneralStage::NativeBaseline};
}

[[nodiscard]] constexpr auto chebyshev_conversion_work()
		-> polynomial::SupNormWorkCounters {
	return {.total_work_units = 28,
	        .adaptive_work_units = 28,
	        .coefficient_scans = 12,
	        .adaptive_coefficient_scans = 12,
	        .native_recurrence_steps = 1,
	        .adaptive_native_recurrence_steps = 1,
	        .interval_operations = 15,
	        .adaptive_interval_operations = 15};
}

[[nodiscard]] constexpr auto monomial_conversion_work()
		-> polynomial::SupNormWorkCounters {
	return {.total_work_units = 9,
	        .adaptive_work_units = 9,
	        .coefficient_scans = 6,
	        .adaptive_coefficient_scans = 6,
	        .interval_operations = 3,
	        .adaptive_interval_operations = 3};
}

[[nodiscard]] inline auto conversion_ready(Fingerprint const& fingerprint)
		-> Snapshot {
	auto const monomial =
			fingerprint.support().source_basis() == polynomial::Basis::Monomial ||
			fingerprint.support().source_basis() == polynomial::Basis::Laurent;
	auto const prepared =
			monomial ? monomial_conversion_bytes : chebyshev_conversion_bytes;
	auto const logical = monomial ? monomial_conversion_logical_bytes
	                              : chebyshev_conversion_logical_bytes;
	return {.work = monomial ? monomial_conversion_work()
	                         : chebyshev_conversion_work(),
	        .memory = {.source_coefficient_payload_bytes = source_payload_bytes,
	                   .logical_workspace_peak_bytes = logical,
	                   .prepared_coefficient_bytes = prepared,
	                   .transition_index_bytes = source_count},
	        .stage = general::GeneralStage::ConversionReady,
	        .working_storage_bytes = dense_working_bytes,
	        .historical_peak_bytes = logical};
}

[[nodiscard]] constexpr auto canonical_trim()
		-> general::GeneralTrimExecutionPlan {
	return {.coefficient_scans = source_count,
	        .interval_operations = 2,
	        .exact_geometry_proofs = 0,
	        .coefficient_peak_slots = (2 * source_count) + active_count,
	        .transition_index_bytes = source_count};
}

constexpr void add_delta(polynomial::SupNormWorkCounters& work,
                         general::GeneralWorkDelta const& delta) {
	work.coefficient_scans += delta.coefficient_scans;
	work.adaptive_coefficient_scans += delta.coefficient_scans;
	work.native_recurrence_steps += delta.native_recurrence_steps;
	work.adaptive_native_recurrence_steps += delta.native_recurrence_steps;
	work.point_evaluations += delta.point_evaluations;
	work.adaptive_point_evaluations += delta.point_evaluations;
	work.interval_operations +=
			delta.interval_operations + delta.gap_interval_operations;
	work.adaptive_interval_operations += delta.interval_operations;
	work.exact_geometry_proofs += delta.exact_geometry_proofs;
	work.arcs_constructed += delta.arcs_constructed;
	work.arcs_evaluated += delta.arcs_evaluated;
	work.arc_refinements += delta.arc_refinements;
	work.total_work_units +=
			delta.coefficient_scans + delta.native_recurrence_steps +
			delta.point_evaluations + delta.interval_operations +
			delta.gap_interval_operations + delta.exact_geometry_proofs +
			delta.arcs_constructed + delta.arcs_evaluated + delta.arc_refinements;
	work.adaptive_work_units +=
			delta.coefficient_scans + delta.native_recurrence_steps +
			delta.point_evaluations + delta.interval_operations +
			delta.arcs_constructed + delta.arcs_evaluated + delta.arc_refinements;
}

[[nodiscard]] inline auto prepared(Fingerprint const& fingerprint) -> Snapshot {
	auto result = conversion_ready(fingerprint);
	add_delta(result.work,
	          {.coefficient_scans = canonical_trim().coefficient_scans,
	           .interval_operations = canonical_trim().interval_operations,
	           .exact_geometry_proofs = canonical_trim().exact_geometry_proofs});
	auto const monomial =
			fingerprint.support().source_basis() == polynomial::Basis::Monomial ||
			fingerprint.support().source_basis() == polynomial::Basis::Laurent;
	result.stage = general::GeneralStage::PreparedOnly;
	result.memory.logical_workspace_peak_bytes =
			monomial ? monomial_preparation_logical_bytes
							 : chebyshev_preparation_logical_bytes;
	result.memory.prepared_coefficient_bytes =
			fingerprint.prepared_coefficient_peak_bytes();
	result.working_storage_bytes = active_working_bytes;
	result.historical_peak_bytes = result.memory.logical_workspace_peak_bytes;
	return result;
}

[[nodiscard]] constexpr auto initial_delta() -> general::GeneralWorkDelta {
	return {.native_recurrence_steps = 32,
	        .point_evaluations = 8,
	        .interval_operations = 8,
	        .gap_interval_operations = 3,
	        .arcs_constructed = 8,
	        .arcs_evaluated = 8};
}

[[nodiscard]] constexpr auto initial_projection()
		-> general::GeneralCoverProjection {
	return {.initial_grid_size = initial_grid,
	        .final_grid_size = initial_grid,
	        .largest_grid_size = initial_grid,
	        .current_live_arcs = initial_grid,
	        .peak_live_arcs = initial_grid,
	        .arc_pool_capacity = initial_grid,
	        .heap_capacity = initial_grid,
	        .logical_workspace_peak_bytes = 2048,
	        .arc_pool_bytes = 512,
	        .heap_id_bytes = 128,
	        .pending_child_bytes = 0,
	        .transition_index_bytes = source_count};
}

[[nodiscard]] inline auto live_cover(Fingerprint const& fingerprint) -> Snapshot {
	auto result = prepared(fingerprint);
	add_delta(result.work, initial_delta());
	auto const projection = initial_projection();
	result.stage = general::GeneralStage::LiveCover;
	result.work.initial_grid_size = projection.initial_grid_size;
	result.work.final_grid_size = projection.final_grid_size;
	result.work.largest_grid_size = projection.largest_grid_size;
	result.work.current_live_arcs = projection.current_live_arcs;
	result.work.peak_live_arcs = projection.peak_live_arcs;
	result.memory.logical_workspace_peak_bytes =
			projection.logical_workspace_peak_bytes;
	result.memory.arc_pool_bytes = projection.arc_pool_bytes;
	result.memory.heap_id_bytes = projection.heap_id_bytes;
	result.memory.pending_child_bytes = projection.pending_child_bytes;
	result.memory.transition_index_bytes = projection.transition_index_bytes;
	result.current_live_arcs = projection.current_live_arcs;
	result.arc_pool_capacity = projection.arc_pool_capacity;
	result.heap_capacity = projection.heap_capacity;
	result.historical_peak_bytes = projection.logical_workspace_peak_bytes;
	return result;
}

[[nodiscard]] constexpr auto direct_delta() -> general::GeneralWorkDelta {
	return {.native_recurrence_steps = 8,
	        .point_evaluations = 2,
	        .interval_operations = 2,
	        .gap_interval_operations = 3,
	        .arcs_constructed = 2,
	        .arcs_evaluated = 2,
	        .arc_refinements = 1};
}

[[nodiscard]] constexpr auto direct_projection()
		-> general::GeneralCoverProjection {
	return {.initial_grid_size = initial_grid,
	        .final_grid_size = initial_grid,
	        .largest_grid_size = initial_grid,
	        .current_live_arcs = initial_grid + 1,
	        .peak_live_arcs = initial_grid + 2,
	        .arc_pool_capacity = initial_grid + 2,
	        .heap_capacity = initial_grid + 2,
	        .logical_workspace_peak_bytes = 3072,
	        .arc_pool_bytes = 640,
	        .heap_id_bytes = 160,
	        .pending_child_bytes = 128,
	        .transition_index_bytes = source_count};
}

[[nodiscard]] inline auto after_direct(Fingerprint const& fingerprint) -> Snapshot {
	auto result = live_cover(fingerprint);
	add_delta(result.work, direct_delta());
	auto const projection = direct_projection();
	result.work.current_live_arcs = projection.current_live_arcs;
	result.work.peak_live_arcs = projection.peak_live_arcs;
	result.memory.logical_workspace_peak_bytes =
			projection.logical_workspace_peak_bytes;
	result.memory.arc_pool_bytes = projection.arc_pool_bytes;
	result.memory.heap_id_bytes = projection.heap_id_bytes;
	result.memory.pending_child_bytes = projection.pending_child_bytes;
	result.memory.transition_index_bytes = projection.transition_index_bytes;
	result.current_live_arcs = projection.current_live_arcs;
	result.arc_pool_capacity = projection.arc_pool_capacity;
	result.heap_capacity = projection.heap_capacity;
	result.historical_peak_bytes = projection.logical_workspace_peak_bytes;
	return result;
}

template <typename Mutation>
void check_bad_initial_delta(Mutation mutation) {
	auto const fingerprint = chebyshev_full_fingerprint();
	auto const retained = prepared(fingerprint);
	auto const committed = live_cover(fingerprint);
	auto delta = initial_delta();
	mutation(delta);
	CHECK_FALSE(general::valid_general_transition(
			general::GeneralAction::InitialBuild, fingerprint,
			Access::initial_build(delta, initial_projection()), retained,
			std::nullopt, committed, std::nullopt));
}

template <typename Mutation>
void check_bad_direct_delta(Mutation mutation) {
	auto const fingerprint = chebyshev_full_fingerprint();
	auto const retained = live_cover(fingerprint);
	auto const committed = after_direct(fingerprint);
	auto delta = direct_delta();
	mutation(delta);
	CHECK_FALSE(general::valid_general_transition(
			general::GeneralAction::DirectBatch, fingerprint,
			Access::direct_batch(delta, direct_projection()), retained, std::nullopt,
			committed, std::nullopt));
}

[[nodiscard]] inline auto config_with_caps(
		std::size_t workspace = std::numeric_limits<std::size_t>::max(),
		std::size_t live_arcs = std::numeric_limits<std::size_t>::max(),
		std::size_t grid_size = std::numeric_limits<std::size_t>::max(),
		std::size_t refinements = std::numeric_limits<std::size_t>::max(),
		std::size_t adaptive_work = std::numeric_limits<std::size_t>::max())
		-> polynomial::SupNormConfig<Real> {
	auto created = polynomial::SupNormConfig<Real>::create(
			{.minimum_grid_size = 1,
	     .maximum_grid_size = grid_size,
	     .maximum_arc_count = live_arcs,
	     .maximum_refinements = refinements,
	     .maximum_adaptive_work = adaptive_work,
	     .maximum_workspace_bytes = workspace});
	REQUIRE(created.has_value());
	return *created;
}

[[nodiscard]] constexpr auto snapshot_resource_value(
		Snapshot const& snapshot,
		polynomial::SupNormResourceKind kind) -> std::size_t {
	switch (kind) {
		case polynomial::SupNormResourceKind::WorkspacePeakBytes:
			return snapshot.historical_peak_bytes;
		case polynomial::SupNormResourceKind::LiveArcs:
			return snapshot.current_live_arcs;
		case polynomial::SupNormResourceKind::GridSize:
			return snapshot.work.final_grid_size;
		case polynomial::SupNormResourceKind::RefinementCount:
			return snapshot.work.arc_refinements;
		case polynomial::SupNormResourceKind::AdaptiveWork:
			return snapshot.work.adaptive_work_units;
	}
	return {};
}

[[nodiscard]] constexpr auto exact_resource(std::size_t value)
		-> general::GeneralResourceRequirement {
	return {value, value};
}

[[nodiscard]] inline auto resource_for(general::GeneralAction action,
                                polynomial::SupNormResourceKind selected_kind,
                                Snapshot const& retained,
                                Snapshot const& prospective)
		-> general::GeneralResourceSnapshot {
	auto result = general::GeneralResourceSnapshot{
			.kind = selected_kind,
			.current = snapshot_resource_value(retained, selected_kind),
			.required_next_lower_bound = 0,
			.required_next_upper_bound = std::nullopt,
			.workspace_peak_bytes = exact_resource(prospective.historical_peak_bytes),
			.live_arcs = std::nullopt,
			.grid_size = std::nullopt,
			.refinement_count = std::nullopt,
			.adaptive_work = exact_resource(prospective.work.adaptive_work_units)};
	if (action == general::GeneralAction::InitialBuild) {
		result.live_arcs = exact_resource(prospective.current_live_arcs);
		result.grid_size = exact_resource(prospective.work.final_grid_size);
	} else if (action == general::GeneralAction::DirectBatch) {
		result.live_arcs = exact_resource(prospective.work.peak_live_arcs);
		result.refinement_count = exact_resource(prospective.work.arc_refinements);
	}
	auto const selected = [&]() -> general::GeneralResourceRequirement const& {
		switch (selected_kind) {
			case polynomial::SupNormResourceKind::WorkspacePeakBytes:
				return *result.workspace_peak_bytes;
			case polynomial::SupNormResourceKind::LiveArcs:
				return *result.live_arcs;
			case polynomial::SupNormResourceKind::GridSize:
				return *result.grid_size;
			case polynomial::SupNormResourceKind::RefinementCount:
				return *result.refinement_count;
			case polynomial::SupNormResourceKind::AdaptiveWork:
				return *result.adaptive_work;
		}
		return *result.workspace_peak_bytes;
	}();
	result.required_next_lower_bound = selected.lower_bound;
	result.required_next_upper_bound = selected.upper_bound;
	return result;
}

}  // namespace qsp_disc_norm_general_test

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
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

namespace polynomial = qsp_tools::polynomial;
namespace general = qsp_tools::polynomial::detail::general_disc;

namespace {

using Real = double;
using Rectangle = polynomial::ComplexRectangle<Real>;
using Access = general::GeneralEvidenceTestAccess<Real>;
using Fingerprint = general::GeneralFingerprint<Real>;
using Snapshot = general::GeneralLedgerSnapshot;

constexpr auto source_count = std::size_t{3};
constexpr auto active_count = std::size_t{2};
constexpr auto initial_grid = std::size_t{8};
constexpr auto rectangle_bytes = sizeof(Rectangle);
constexpr auto source_payload_bytes = source_count * sizeof(std::complex<Real>);
constexpr auto dense_working_bytes = source_count * rectangle_bytes;
constexpr auto active_working_bytes = active_count * rectangle_bytes;

constexpr auto chebyshev_conversion_bytes = 12 * rectangle_bytes;
constexpr auto chebyshev_preparation_bytes = 12 * rectangle_bytes;
constexpr auto chebyshev_conversion_logical_bytes = 12 * rectangle_bytes;
constexpr auto chebyshev_preparation_logical_bytes = 12 * rectangle_bytes;

constexpr auto monomial_conversion_bytes = 3 * rectangle_bytes;
constexpr auto monomial_preparation_bytes = 8 * rectangle_bytes;
constexpr auto monomial_conversion_logical_bytes =
		(3 * rectangle_bytes) + source_count;
constexpr auto monomial_preparation_logical_bytes =
		(8 * rectangle_bytes) + source_count;

[[nodiscard]] auto make_support(polynomial::Basis source_basis,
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

[[nodiscard]] auto make_preconversion_support(polynomial::Basis source_basis)
		-> polynomial::SupNormSupportEvidence<Real> {
	return {source_basis,
	        source_basis,
	        polynomial::BasisParams<Real>{},
	        polynomial::ExponentRange{0, 2},
	        polynomial::CoefficientSupport{0, 2, source_count},
	        std::nullopt,
	        polynomial::CoefficientSupport{0, 2, source_count}};
}

[[nodiscard]] auto make_tail(std::size_t retained_count)
		-> polynomial::SupNormTailEvidence<Real> {
	return {polynomial::CoefficientTailPolicy::ExactZero,
	        Real{},
	        true,
	        source_count - retained_count,
	        Real{},
	        Real{}};
}

[[nodiscard]] auto make_fingerprint(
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

[[nodiscard]] auto make_unapplied_tail()
		-> polynomial::SupNormTailEvidence<Real> {
	return {polynomial::CoefficientTailPolicy::ExactZero,
	        Real{},
	        false,
	        0,
	        Real{},
	        Real{}};
}

[[nodiscard]] auto make_native_fingerprint(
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

[[nodiscard]] auto make_preconversion_fingerprint(
		polynomial::SupNormConfig<Real> config = {}) -> Fingerprint {
	return make_fingerprint(
			polynomial::Basis::Chebyshev,
			general::GeneralPreparationScope::ConversionOnly, source_count,
			source_count, source_count, source_payload_bytes, dense_working_bytes,
			chebyshev_conversion_bytes, std::move(config), source_count,
			make_preconversion_support(polynomial::Basis::Chebyshev),
			make_unapplied_tail());
}

[[nodiscard]] auto make_unapplied_full_fingerprint(
		polynomial::Basis source_basis = polynomial::Basis::Chebyshev,
		polynomial::SupNormConfig<Real> config = {}) -> Fingerprint {
	return make_fingerprint(
			source_basis, general::GeneralPreparationScope::ConversionAndTrim,
			active_count, source_count, source_count, source_payload_bytes,
			dense_working_bytes, std::nullopt, std::move(config), active_count,
			std::nullopt, make_unapplied_tail());
}

[[nodiscard]] auto chebyshev_conversion_fingerprint() -> Fingerprint {
	return make_fingerprint(polynomial::Basis::Chebyshev,
	                        general::GeneralPreparationScope::ConversionOnly,
	                        source_count);
}

[[nodiscard]] auto chebyshev_full_fingerprint() -> Fingerprint {
	return make_fingerprint(polynomial::Basis::Chebyshev,
	                        general::GeneralPreparationScope::ConversionAndTrim,
	                        active_count);
}

[[nodiscard]] auto monomial_full_fingerprint() -> Fingerprint {
	return make_fingerprint(polynomial::Basis::Monomial,
	                        general::GeneralPreparationScope::ConversionAndTrim,
	                        active_count);
}

[[nodiscard]] auto baseline(Fingerprint const& fingerprint) -> Snapshot {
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

[[nodiscard]] auto conversion_ready(Fingerprint const& fingerprint)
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

[[nodiscard]] auto prepared(Fingerprint const& fingerprint) -> Snapshot {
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

[[nodiscard]] auto live_cover(Fingerprint const& fingerprint) -> Snapshot {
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

[[nodiscard]] auto after_direct(Fingerprint const& fingerprint) -> Snapshot {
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

[[nodiscard]] auto config_with_caps(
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

[[nodiscard]] auto resource_for(general::GeneralAction action,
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

}  // namespace

TEST_CASE("General evidence action plans and report seals have private gates",
          "[unit][supnorm][disc][general][evidence][types]") {
	using Certificate = general::GeneralEvidenceCertificate<Real>;

	STATIC_REQUIRE_FALSE(std::default_initializable<general::GeneralActionPlan>);
	STATIC_REQUIRE_FALSE(std::is_aggregate_v<general::GeneralActionPlan>);
	STATIC_REQUIRE_FALSE(
			std::constructible_from<
					general::GeneralActionPlan, general::GeneralPlanKind,
					general::GeneralWorkDelta, general::GeneralTrimExecutionPlan,
					std::optional<general::GeneralCoverProjection>>);
	STATIC_REQUIRE_FALSE(
			std::default_initializable<general::GeneralReportSeal<Real>>);
	STATIC_REQUIRE_FALSE(std::is_aggregate_v<general::GeneralReportSeal<Real>>);
	STATIC_REQUIRE_FALSE(std::default_initializable<Certificate>);
	STATIC_REQUIRE_FALSE(std::is_aggregate_v<Certificate>);

	CHECK(Access::native_completion_plan().kind() ==
	      general::GeneralPlanKind::NativeCompletion);
	CHECK(Access::conversion_and_classification().kind() ==
	      general::GeneralPlanKind::ConversionAndClassification);
	CHECK(Access::trim_execution(canonical_trim()).kind() ==
	      general::GeneralPlanKind::TrimExecution);
}

TEST_CASE("Native-only fingerprints bind an absent working lifetime",
          "[unit][supnorm][disc][general][evidence][fingerprint][native]") {
	auto const native = make_native_fingerprint();
	REQUIRE(general::valid_general_fingerprint(native));

	SECTION("all working-lifetime quantities are exactly zero") {
		CHECK_FALSE(general::valid_general_fingerprint(
				make_native_fingerprint({}, source_count, 1)));
		CHECK_FALSE(general::valid_general_fingerprint(
				make_native_fingerprint({}, source_count, 0, 1)));
		CHECK_FALSE(general::valid_general_fingerprint(make_native_fingerprint(
				{}, source_count, 0, 0, source_payload_bytes, 1)));
		CHECK_FALSE(general::valid_general_fingerprint(make_native_fingerprint(
				{}, source_count, 0, 0, source_payload_bytes, 0, 1)));
	}

	SECTION("source capacity and payload remain exact") {
		CHECK_FALSE(general::valid_general_fingerprint(
				make_native_fingerprint({}, source_count + 1)));
		CHECK_FALSE(general::valid_general_fingerprint(make_native_fingerprint(
				{}, source_count, 0, 0, source_payload_bytes + 1)));
	}

	SECTION("native support is unconverted and retained exactly") {
		auto const changed = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Chebyshev,
				polynomial::Basis::Chebyshev,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 2},
				polynomial::CoefficientSupport{0, 2, source_count},
				polynomial::CoefficientSupport{0, 2, source_count},
				polynomial::CoefficientSupport{0, 2, source_count}};
		CHECK_FALSE(general::valid_general_fingerprint(make_native_fingerprint(
				{}, source_count, 0, 0, source_payload_bytes, 0, 0, changed)));

		auto const changed_working_basis = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Chebyshev,
				polynomial::Basis::Monomial,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 2},
				polynomial::CoefficientSupport{0, 2, source_count},
				std::nullopt,
				polynomial::CoefficientSupport{0, 2, source_count}};
		CHECK_FALSE(general::valid_general_fingerprint(
				make_native_fingerprint({}, source_count, 0, 0, source_payload_bytes, 0,
		                            0, changed_working_basis)));

		auto const changed_retained = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Chebyshev,
				polynomial::Basis::Chebyshev,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 2},
				polynomial::CoefficientSupport{0, 2, source_count},
				std::nullopt,
				polynomial::CoefficientSupport{0, 1, 2}};
		CHECK_FALSE(general::valid_general_fingerprint(make_native_fingerprint(
				{}, source_count, 0, 0, source_payload_bytes, 0, 0, changed_retained)));

		auto const invalid_basis = static_cast<polynomial::Basis>(
				std::numeric_limits<std::uint8_t>::max());
		CHECK_FALSE(general::valid_general_fingerprint(
				make_native_fingerprint({}, source_count, 0, 0, source_payload_bytes, 0,
		                            0, make_preconversion_support(invalid_basis))));
	}

	SECTION("native completion has an unapplied zero tail") {
		auto const applied = polynomial::SupNormTailEvidence<Real>{
				polynomial::CoefficientTailPolicy::ExactZero,
				Real{},
				true,
				0,
				Real{},
				Real{}};
		CHECK_FALSE(general::valid_general_fingerprint(
				make_native_fingerprint({}, source_count, 0, 0, source_payload_bytes, 0,
		                            0, std::nullopt, applied)));

		auto const nonzero_discard = polynomial::SupNormTailEvidence<Real>{
				polynomial::CoefficientTailPolicy::ExactZero,
				Real{},
				false,
				1,
				Real{},
				Real{}};
		CHECK_FALSE(general::valid_general_fingerprint(
				make_native_fingerprint({}, source_count, 0, 0, source_payload_bytes, 0,
		                            0, std::nullopt, nonzero_discard)));

		auto const nonzero_bound = polynomial::SupNormTailEvidence<Real>{
				polynomial::CoefficientTailPolicy::ExactZero,
				Real{},
				false,
				0,
				Real{1},
				Real{1}};
		CHECK_FALSE(general::valid_general_fingerprint(
				make_native_fingerprint({}, source_count, 0, 0, source_payload_bytes, 0,
		                            0, std::nullopt, nonzero_bound)));
	}

	SECTION("native-only scope is action-sealed") {
		CHECK_FALSE(general::valid_general_fingerprint(make_native_fingerprint(
				{}, source_count, 0, 0, source_payload_bytes, 0, 0, std::nullopt,
				std::nullopt, general::GeneralPreparationScope::ConversionOnly)));
	}

	SECTION(
			"a 32-bit source may fit even when conversion cannot be represented") {
		if constexpr (sizeof(std::size_t) == 4) {
			constexpr auto large_count = std::size_t{1} << 27U;
			constexpr auto large_source_bytes =
					large_count * sizeof(std::complex<Real>);
			auto const large_support = polynomial::SupNormSupportEvidence<Real>{
					polynomial::Basis::Chebyshev,
					polynomial::Basis::Chebyshev,
					polynomial::BasisParams<Real>{},
					polynomial::ExponentRange{
							0, static_cast<int>(large_count - std::size_t{1})},
					polynomial::CoefficientSupport{
							0, static_cast<int>(large_count - std::size_t{1}), large_count},
					std::nullopt,
					polynomial::CoefficientSupport{
							0, static_cast<int>(large_count - std::size_t{1}), large_count}};
			REQUIRE_FALSE(general::implementation::conversion_peak_bytes<Real>(
					polynomial::Basis::Chebyshev, large_count));
			CHECK(general::valid_general_fingerprint(make_native_fingerprint(
					{}, large_count, 0, 0, large_source_bytes, 0, 0, large_support)));
		} else {
			SUCCEED("32-bit representability guard is compile-time exercised");
		}
	}
}

TEST_CASE("General fingerprints cannot bypass the centered-unit authority",
          "[unit][supnorm][disc][general][evidence][fingerprint][authority]") {
	auto check_centered_native = [](polynomial::Basis basis) {
		CHECK_FALSE(general::valid_general_fingerprint(make_native_fingerprint(
				{}, source_count, 0, 0, source_payload_bytes, 0, 0,
				make_preconversion_support(basis), std::nullopt,
				general::GeneralPreparationScope::NativeOnly, {0.0, 0.0}, 1.0)));
	};
	auto check_centered_preparation = [](polynomial::Basis basis,
	                                     general::GeneralPreparationScope scope) {
		auto const retained =
				scope == general::GeneralPreparationScope::ConversionOnly
						? source_count
						: active_count;
		CHECK_FALSE(general::valid_general_fingerprint(make_fingerprint(
				basis, scope, retained, source_count, source_count,
				source_payload_bytes, dense_working_bytes, std::nullopt, {},
				std::nullopt, std::nullopt, std::nullopt, {0.0, 0.0}, 1.0)));
	};

	for (auto const basis :
	     {polynomial::Basis::Monomial, polynomial::Basis::Laurent}) {
		check_centered_native(basis);
		check_centered_preparation(
				basis, general::GeneralPreparationScope::ConversionOnly);
		check_centered_preparation(
				basis, general::GeneralPreparationScope::ConversionAndTrim);
	}

	SECTION("Chebyshev and non-centered ordinary routes remain admissible") {
		CHECK(general::valid_general_fingerprint(make_fingerprint(
				polynomial::Basis::Chebyshev,
				general::GeneralPreparationScope::ConversionAndTrim, active_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				std::nullopt, {}, std::nullopt, std::nullopt, std::nullopt, {0.0, 0.0},
				1.0)));
		CHECK(general::valid_general_fingerprint(monomial_full_fingerprint()));
	}
}

TEST_CASE("Native completion cannot impersonate an analytic route",
          "[unit][supnorm][disc][general][evidence][native][authority]") {
	auto completion_rejected = [](Fingerprint const& fingerprint) {
		REQUIRE(general::valid_general_fingerprint(fingerprint));
		CHECK_FALSE(Access::native_completion(fingerprint, baseline(fingerprint))
		                .has_value());
	};

	SECTION("zero support") {
		auto const support = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Chebyshev,
				polynomial::Basis::Chebyshev,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 2},
				std::nullopt,
				std::nullopt,
				std::nullopt};
		completion_rejected(make_native_fingerprint(
				{}, source_count, 0, 0, source_payload_bytes, 0, 0, support));
	}

	SECTION("constant support") {
		auto const support = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Chebyshev,
				polynomial::Basis::Chebyshev,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 2},
				polynomial::CoefficientSupport{0, 0, 1},
				std::nullopt,
				polynomial::CoefficientSupport{0, 0, 1}};
		completion_rejected(make_native_fingerprint(
				{}, source_count, 0, 0, source_payload_bytes, 0, 0, support));
	}

	SECTION("point disc") {
		completion_rejected(make_native_fingerprint(
				{}, source_count, 0, 0, source_payload_bytes, 0, 0, std::nullopt,
				std::nullopt, general::GeneralPreparationScope::NativeOnly,
				{0.25, -0.5}, 0.0));
	}

	SECTION("single Monomial or Laurent term") {
		for (auto const basis :
		     {polynomial::Basis::Monomial, polynomial::Basis::Laurent}) {
			auto const support = polynomial::SupNormSupportEvidence<Real>{
					basis,
					basis,
					polynomial::BasisParams<Real>{},
					polynomial::ExponentRange{0, 2},
					polynomial::CoefficientSupport{1, 1, 1},
					std::nullopt,
					polynomial::CoefficientSupport{1, 1, 1}};
			completion_rejected(make_native_fingerprint(
					{}, source_count, 0, 0, source_payload_bytes, 0, 0, support));
		}
	}

	SECTION("an ordinary multi-term native baseline remains admissible") {
		auto const fingerprint = make_native_fingerprint();
		REQUIRE(Access::native_completion(fingerprint, baseline(fingerprint))
		            .has_value());
	}
}

TEST_CASE("General fingerprints bind N K C P and exact logical payloads",
          "[unit][supnorm][disc][general][evidence][fingerprint]") {
	auto const conversion = chebyshev_conversion_fingerprint();
	auto const full = chebyshev_full_fingerprint();
	auto const monomial = monomial_full_fingerprint();
	REQUIRE(general::valid_general_fingerprint(conversion));
	REQUIRE(general::valid_general_fingerprint(full));
	REQUIRE(general::valid_general_fingerprint(monomial));

	SECTION("N is the allocated source and working capacity") {
		CHECK_FALSE(general::valid_general_fingerprint(
				make_fingerprint(polynomial::Basis::Chebyshev,
		                     general::GeneralPreparationScope::ConversionAndTrim,
		                     active_count, source_count + 1)));
		CHECK_FALSE(general::valid_general_fingerprint(
				make_fingerprint(polynomial::Basis::Chebyshev,
		                     general::GeneralPreparationScope::ConversionAndTrim,
		                     active_count, source_count, source_count + 1)));
	}

	SECTION("K is the exact retained support span even when P is recomputed") {
		auto const one_active = make_fingerprint(
				polynomial::Basis::Monomial,
				general::GeneralPreparationScope::ConversionAndTrim, active_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				(7 * rectangle_bytes), {}, 1);
		CHECK_FALSE(general::valid_general_fingerprint(one_active));
	}

	SECTION("source and dense working payloads are exact") {
		CHECK_FALSE(general::valid_general_fingerprint(make_fingerprint(
				polynomial::Basis::Chebyshev,
				general::GeneralPreparationScope::ConversionAndTrim, active_count,
				source_count, source_count, source_payload_bytes + 1)));
		CHECK_FALSE(general::valid_general_fingerprint(
				make_fingerprint(polynomial::Basis::Chebyshev,
		                     general::GeneralPreparationScope::ConversionAndTrim,
		                     active_count, source_count, source_count,
		                     source_payload_bytes, dense_working_bytes + 1)));
	}

	SECTION("C and P use the source basis lifetime plan") {
		CHECK_FALSE(general::valid_general_fingerprint(make_fingerprint(
				polynomial::Basis::Chebyshev,
				general::GeneralPreparationScope::ConversionOnly, source_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				chebyshev_conversion_bytes - 1)));
		CHECK_FALSE(general::valid_general_fingerprint(make_fingerprint(
				polynomial::Basis::Monomial,
				general::GeneralPreparationScope::ConversionAndTrim, active_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				monomial_preparation_bytes - 1)));
	}
}

TEST_CASE("General fingerprints bind representation and tail provenance",
          "[unit][supnorm][disc][general][evidence][fingerprint]") {
	SECTION("a changed working basis requires converted support") {
		auto const support = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Chebyshev,
				polynomial::Basis::Monomial,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 2},
				polynomial::CoefficientSupport{0, 2, source_count},
				std::nullopt,
				polynomial::CoefficientSupport{0, 2, source_count}};
		CHECK_FALSE(general::valid_general_fingerprint(make_fingerprint(
				polynomial::Basis::Chebyshev,
				general::GeneralPreparationScope::ConversionAndTrim, source_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				chebyshev_preparation_bytes, {}, source_count, support)));
	}

	SECTION("converted support stays inside the allocated working range") {
		auto const displaced = polynomial::CoefficientSupport{100, 101, 2};
		auto const support = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Chebyshev,
				polynomial::Basis::Monomial,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 2},
				polynomial::CoefficientSupport{0, 2, source_count},
				displaced,
				displaced};
		CHECK_FALSE(general::valid_general_fingerprint(make_fingerprint(
				polynomial::Basis::Chebyshev,
				general::GeneralPreparationScope::ConversionAndTrim, active_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				chebyshev_preparation_bytes, {}, active_count, support)));
	}

	SECTION("same-basis direct copies expose an exact converted descriptor") {
		REQUIRE(general::valid_general_fingerprint(monomial_full_fingerprint()));
		auto const support = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Monomial,
				polynomial::Basis::Monomial,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 2},
				polynomial::CoefficientSupport{0, 1, 2},
				polynomial::CoefficientSupport{0, 2, 2},
				polynomial::CoefficientSupport{0, 2, 2}};
		CHECK_FALSE(general::valid_general_fingerprint(make_fingerprint(
				polynomial::Basis::Monomial,
				general::GeneralPreparationScope::ConversionAndTrim, active_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				9 * rectangle_bytes, {}, 3, support)));
	}

	SECTION("applied tails count every allocated slot not proved retained") {
		auto const wrong_tail = polynomial::SupNormTailEvidence<Real>{
				polynomial::CoefficientTailPolicy::ExactZero,
				Real{},
				true,
				0,
				Real{},
				Real{}};
		CHECK_FALSE(general::valid_general_fingerprint(make_fingerprint(
				polynomial::Basis::Chebyshev,
				general::GeneralPreparationScope::ConversionAndTrim, active_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				chebyshev_preparation_bytes, {}, active_count, std::nullopt,
				wrong_tail)));
	}

	SECTION("ExactZero retains exactly the converted nonzero support") {
		auto const support = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Chebyshev,
				polynomial::Basis::Monomial,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 2},
				polynomial::CoefficientSupport{0, 2, source_count},
				polynomial::CoefficientSupport{0, 2, source_count},
				polynomial::CoefficientSupport{0, 1, active_count}};
		CHECK_FALSE(general::valid_general_fingerprint(make_fingerprint(
				polynomial::Basis::Chebyshev,
				general::GeneralPreparationScope::ConversionAndTrim, active_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				chebyshev_preparation_bytes, {}, active_count, support)));
	}

	SECTION("Threshold cardinality permits internal zeros inside K") {
		auto config = polynomial::SupNormConfig<Real>::create(
				{.tail_policy = polynomial::CoefficientTailPolicy::Threshold,
		     .coefficient_threshold = 0.25});
		REQUIRE(config.has_value());
		auto const support = polynomial::SupNormSupportEvidence<Real>{
				polynomial::Basis::Monomial,
				polynomial::Basis::Monomial,
				polynomial::BasisParams<Real>{},
				polynomial::ExponentRange{0, 2},
				polynomial::CoefficientSupport{0, 2, 2},
				polynomial::CoefficientSupport{0, 2, 2},
				polynomial::CoefficientSupport{0, 2, 1}};
		auto const tail = polynomial::SupNormTailEvidence<Real>{
				polynomial::CoefficientTailPolicy::Threshold, 0.25, true, 2, 0.5, 0.25};
		CHECK(general::valid_general_fingerprint(make_fingerprint(
				polynomial::Basis::Monomial,
				general::GeneralPreparationScope::ConversionAndTrim, 1, source_count,
				source_count, source_payload_bytes, dense_working_bytes,
				9 * rectangle_bytes, *config, 3, support, tail)));
	}
}

TEST_CASE("Unapplied tails are evidence only for rejected preparation",
          "[unit][supnorm][disc][general][evidence][prepare][tail]") {
	SECTION("rejected Stage A may retain pre-conversion provenance") {
		auto const fingerprint = make_preconversion_fingerprint(
				config_with_caps(chebyshev_conversion_logical_bytes - 1));
		auto const retained = baseline(fingerprint);
		auto const prospective = conversion_ready(fingerprint);
		auto const resource =
				resource_for(general::GeneralAction::PrepareWorking,
		                 polynomial::SupNormResourceKind::WorkspacePeakBytes,
		                 retained, prospective);
		CHECK(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint,
				Access::conversion_and_classification(), retained, prospective,
				std::nullopt, resource));
	}

	SECTION("rejected Stage B may expose classified but unapplied tail data") {
		auto const fingerprint = make_unapplied_full_fingerprint(
				polynomial::Basis::Monomial,
				config_with_caps(monomial_preparation_logical_bytes - 1));
		auto const retained = conversion_ready(fingerprint);
		auto const prospective = prepared(fingerprint);
		auto const resource =
				resource_for(general::GeneralAction::PrepareWorking,
		                 polynomial::SupNormResourceKind::WorkspacePeakBytes,
		                 retained, prospective);
		CHECK(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint,
				Access::trim_execution(canonical_trim()), retained, prospective,
				std::nullopt, resource));
	}

	SECTION("committed Stage A requires applied tail provenance") {
		auto const fingerprint = make_fingerprint(
				polynomial::Basis::Chebyshev,
				general::GeneralPreparationScope::ConversionOnly, source_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				chebyshev_conversion_bytes, {}, source_count, std::nullopt,
				make_unapplied_tail());
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint,
				Access::conversion_and_classification(), baseline(fingerprint),
				std::nullopt, conversion_ready(fingerprint), std::nullopt));
	}

	SECTION("committed Stage B requires applied tail provenance") {
		auto const fingerprint = make_unapplied_full_fingerprint();
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint,
				Access::trim_execution(canonical_trim()), conversion_ready(fingerprint),
				std::nullopt, prepared(fingerprint), std::nullopt));
	}

	SECTION("initial and direct cover commits require applied tail provenance") {
		auto const fingerprint = make_unapplied_full_fingerprint();
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::InitialBuild, fingerprint,
				Access::initial_build(initial_delta(), initial_projection()),
				prepared(fingerprint), std::nullopt, live_cover(fingerprint),
				std::nullopt));
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::DirectBatch, fingerprint,
				Access::direct_batch(direct_delta(), direct_projection()),
				live_cover(fingerprint), std::nullopt, after_direct(fingerprint),
				std::nullopt));
	}
}

TEST_CASE(
		"General preparation snapshots bind dense active mask and logical peaks",
		"[unit][supnorm][disc][general][evidence][memory]") {
	auto const fingerprint = monomial_full_fingerprint();
	auto const ready = conversion_ready(fingerprint);
	auto const compact = prepared(fingerprint);
	REQUIRE(general::valid_general_snapshot(ready, fingerprint));
	REQUIRE(general::valid_general_snapshot(compact, fingerprint));

	SECTION("ConversionReady owns dense N working rectangles") {
		auto changed = ready;
		++changed.working_storage_bytes;
		CHECK_FALSE(general::valid_general_snapshot(changed, fingerprint));
	}

	SECTION("ConversionReady records C independently") {
		auto changed = ready;
		++changed.memory.prepared_coefficient_bytes;
		CHECK_FALSE(general::valid_general_snapshot(changed, fingerprint));
	}

	SECTION("ConversionReady records the N-byte classification mask") {
		auto changed = ready;
		++changed.memory.transition_index_bytes;
		CHECK_FALSE(general::valid_general_snapshot(changed, fingerprint));
	}

	SECTION("ConversionReady records its simultaneous logical peak") {
		auto changed = ready;
		++changed.memory.logical_workspace_peak_bytes;
		++changed.historical_peak_bytes;
		CHECK_FALSE(general::valid_general_snapshot(changed, fingerprint));
	}

	SECTION("PreparedOnly owns compact K working rectangles") {
		auto changed = compact;
		++changed.working_storage_bytes;
		CHECK_FALSE(general::valid_general_snapshot(changed, fingerprint));
	}

	SECTION("PreparedOnly records P independently") {
		auto changed = compact;
		--changed.memory.prepared_coefficient_bytes;
		CHECK_FALSE(general::valid_general_snapshot(changed, fingerprint));
	}

	SECTION("PreparedOnly retains exactly the N-byte mask") {
		auto changed = compact;
		++changed.memory.transition_index_bytes;
		CHECK_FALSE(general::valid_general_snapshot(changed, fingerprint));
	}

	SECTION("PreparedOnly records the trim logical peak") {
		auto changed = compact;
		--changed.memory.logical_workspace_peak_bytes;
		--changed.historical_peak_bytes;
		CHECK_FALSE(general::valid_general_snapshot(changed, fingerprint));
	}
}

TEST_CASE("General stage A replays exact conversion and classification",
          "[unit][supnorm][disc][general][evidence][prepare]") {
	auto const fingerprint = chebyshev_conversion_fingerprint();
	auto const retained = baseline(fingerprint);
	auto const next = conversion_ready(fingerprint);
	auto const plan = Access::conversion_and_classification();
	REQUIRE(general::valid_general_transition(
			general::GeneralAction::PrepareWorking, fingerprint, plan, retained,
			std::nullopt, next, std::nullopt));

	CHECK(next.work.coefficient_scans == 12);
	CHECK(next.work.native_recurrence_steps == 1);
	CHECK(next.work.interval_operations == 15);
	CHECK(next.work.total_work_units == 28);

	SECTION("A rejects altered conversion scans") {
		auto changed = next;
		++changed.work.coefficient_scans;
		++changed.work.adaptive_coefficient_scans;
		++changed.work.total_work_units;
		++changed.work.adaptive_work_units;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint, plan, retained,
				std::nullopt, changed, std::nullopt));
	}

	SECTION("A rejects altered conversion recurrence") {
		auto changed = next;
		++changed.work.native_recurrence_steps;
		++changed.work.adaptive_native_recurrence_steps;
		++changed.work.total_work_units;
		++changed.work.adaptive_work_units;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint, plan, retained,
				std::nullopt, changed, std::nullopt));
	}

	SECTION("A rejects altered classification intervals") {
		auto changed = next;
		++changed.work.interval_operations;
		++changed.work.adaptive_interval_operations;
		++changed.work.total_work_units;
		++changed.work.adaptive_work_units;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint, plan, retained,
				std::nullopt, changed, std::nullopt));
	}

	SECTION("A cannot use a caller-shaped trim plan") {
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint,
				Access::trim_execution(canonical_trim()), retained, std::nullopt, next,
				std::nullopt));
	}
}

TEST_CASE("General stage A binds work to the active ordinary source prefix",
          "[unit][supnorm][disc][general][evidence][prepare][active-support]") {
	constexpr auto allocated = std::size_t{1024};
	constexpr auto active_basis_count = std::size_t{2};
	constexpr auto sparse_source_bytes = allocated * sizeof(std::complex<Real>);
	constexpr auto sparse_working_bytes = allocated * rectangle_bytes;
	constexpr auto sparse_conversion_bytes = (4 * allocated) * rectangle_bytes;
	constexpr auto sparse_scans = std::size_t{3074};
	constexpr auto sparse_intervals = std::size_t{1030};
	constexpr auto sparse_total = sparse_scans + sparse_intervals;

	auto const sparse_support = polynomial::SupNormSupportEvidence<Real>{
			polynomial::Basis::Chebyshev,
			polynomial::Basis::Chebyshev,
			polynomial::BasisParams<Real>{},
			polynomial::ExponentRange{0, 1023},
			polynomial::CoefficientSupport{0, 1, active_basis_count},
			std::nullopt,
			polynomial::CoefficientSupport{0, 1, active_basis_count}};
	auto const sparse =
			Fingerprint{{0.25, -0.5},
	                1.25,
	                {},
	                sparse_support,
	                make_unapplied_tail(),
	                allocated,
	                allocated,
	                allocated,
	                general::GeneralPreparationScope::ConversionOnly,
	                sparse_source_bytes,
	                sparse_working_bytes,
	                sparse_conversion_bytes};
	REQUIRE(general::valid_general_fingerprint(sparse));

	auto const retained = baseline(sparse);
	auto const next = Snapshot{
			.work = {.total_work_units = sparse_total,
	             .adaptive_work_units = sparse_total,
	             .coefficient_scans = sparse_scans,
	             .adaptive_coefficient_scans = sparse_scans,
	             .interval_operations = sparse_intervals,
	             .adaptive_interval_operations = sparse_intervals},
			.memory = {.source_coefficient_payload_bytes = sparse_source_bytes,
	               .logical_workspace_peak_bytes = sparse_conversion_bytes,
	               .prepared_coefficient_bytes = sparse_conversion_bytes,
	               .transition_index_bytes = allocated},
			.stage = general::GeneralStage::ConversionReady,
			.working_storage_bytes = sparse_working_bytes,
			.historical_peak_bytes = sparse_conversion_bytes};
	auto const plan = Access::conversion_and_classification();
	REQUIRE(general::valid_general_snapshot(retained, sparse));
	REQUIRE(general::valid_general_snapshot(next, sparse));
	auto const canonical = general::implementation::expected_general_transition(
			general::GeneralAction::PrepareWorking, sparse, plan, retained);
	REQUIRE(canonical.has_value());
	REQUIRE(general::same_general_ledger(*canonical, next));
	CHECK(next.work.native_recurrence_steps == 0);
	CHECK(next.work.adaptive_native_recurrence_steps == 0);

	auto const widened_support = polynomial::SupNormSupportEvidence<Real>{
			polynomial::Basis::Chebyshev,
			polynomial::Basis::Chebyshev,
			polynomial::BasisParams<Real>{},
			polynomial::ExponentRange{0, 1023},
			polynomial::CoefficientSupport{0, 2, 3},
			std::nullopt,
			polynomial::CoefficientSupport{0, 2, 3}};
	auto const widened =
			Fingerprint{{0.25, -0.5},
	                1.25,
	                {},
	                widened_support,
	                make_unapplied_tail(),
	                allocated,
	                allocated,
	                allocated,
	                general::GeneralPreparationScope::ConversionOnly,
	                sparse_source_bytes,
	                sparse_working_bytes,
	                sparse_conversion_bytes};
	REQUIRE(general::valid_general_fingerprint(widened));
	auto const widened_canonical =
			general::implementation::expected_general_transition(
					general::GeneralAction::PrepareWorking, widened, plan,
					baseline(widened));
	REQUIRE(widened_canonical.has_value());
	CHECK_FALSE(general::same_general_ledger(*widened_canonical, next));
}

TEST_CASE("General Taylor origin work follows the signed-power kernel",
          "[unit][supnorm][disc][general][evidence][taylor][work]") {
	CHECK(general::working_taylor_origin_work(0) ==
	      std::optional{std::size_t{0}});
	CHECK(general::working_taylor_origin_work(1) ==
	      std::optional{std::size_t{0}});
	CHECK(general::working_taylor_origin_work(2) ==
	      std::optional{std::size_t{1}});
	CHECK(general::working_taylor_origin_work(3) ==
	      std::optional{std::size_t{2}});
	CHECK(general::working_taylor_origin_work(-1) ==
	      std::optional{std::size_t{2}});
	CHECK(general::working_taylor_origin_work(-2) ==
	      std::optional{std::size_t{3}});
}

TEST_CASE("General stage B consumes one sealed trim execution plan",
          "[unit][supnorm][disc][general][evidence][prepare]") {
	auto const fingerprint = chebyshev_full_fingerprint();
	auto const retained = conversion_ready(fingerprint);
	auto const next = prepared(fingerprint);
	auto const canonical = canonical_trim();
	REQUIRE(general::valid_general_transition(
			general::GeneralAction::PrepareWorking, fingerprint,
			Access::trim_execution(canonical), retained, std::nullopt, next,
			std::nullopt));

	SECTION("B scans exactly N coefficients") {
		auto changed = canonical;
		++changed.coefficient_scans;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint,
				Access::trim_execution(changed), retained, std::nullopt, next,
				std::nullopt));
	}

	SECTION("B accepts at most one completed geometry proof") {
		auto changed = canonical;
		changed.exact_geometry_proofs = 2;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint,
				Access::trim_execution(changed), retained, std::nullopt, next,
				std::nullopt));
	}

	SECTION("B seals the 2N plus K coefficient lifetime") {
		auto changed = canonical;
		--changed.coefficient_peak_slots;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint,
				Access::trim_execution(changed), retained, std::nullopt, next,
				std::nullopt));
	}

	SECTION("B seals the N-byte decision mask") {
		auto changed = canonical;
		--changed.transition_index_bytes;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint,
				Access::trim_execution(changed), retained, std::nullopt, next,
				std::nullopt));
	}

	SECTION("B report counters must equal the sealed execution") {
		auto changed = next;
		++changed.work.coefficient_scans;
		++changed.work.adaptive_coefficient_scans;
		++changed.work.total_work_units;
		++changed.work.adaptive_work_units;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::PrepareWorking, fingerprint,
				Access::trim_execution(canonical), retained, std::nullopt, changed,
				std::nullopt));
	}
}

TEST_CASE("General initial build replays the canonical G per-arc kernel",
          "[unit][supnorm][disc][general][evidence][initial]") {
	auto const fingerprint = chebyshev_full_fingerprint();
	auto const retained = prepared(fingerprint);
	auto const committed = live_cover(fingerprint);
	auto const delta = initial_delta();
	REQUIRE(general::valid_general_transition(
			general::GeneralAction::InitialBuild, fingerprint,
			Access::initial_build(delta, initial_projection()), retained,
			std::nullopt, committed, std::nullopt));

	CHECK(delta.native_recurrence_steps == 32);
	CHECK(delta.point_evaluations == 8);
	CHECK(delta.interval_operations == 8);
	CHECK(delta.gap_interval_operations == 3);
	CHECK(delta.arcs_constructed == 8);
	CHECK(delta.arcs_evaluated == 8);
	auto const adaptive_delta =
			delta.native_recurrence_steps + delta.point_evaluations +
			delta.interval_operations + delta.arcs_constructed + delta.arcs_evaluated;
	CHECK(adaptive_delta == 64);
	CHECK(adaptive_delta + delta.gap_interval_operations == 67);
	CHECK(committed.work.total_work_units == retained.work.total_work_units + 67);
	CHECK(committed.work.adaptive_work_units ==
	      retained.work.adaptive_work_units + 64);
	CHECK(committed.work.interval_operations ==
	      retained.work.interval_operations + 11);
	CHECK(committed.work.adaptive_interval_operations ==
	      retained.work.adaptive_interval_operations + 8);

	SECTION("recurrence") {
		check_bad_initial_delta(
				[](auto& changed) { ++changed.native_recurrence_steps; });
	}
	SECTION("point evaluation") {
		check_bad_initial_delta([](auto& changed) { ++changed.point_evaluations; });
	}
	SECTION("origin interval work") {
		check_bad_initial_delta(
				[](auto& changed) { ++changed.interval_operations; });
	}
	SECTION("initial build cannot omit the pending baseline gap") {
		check_bad_initial_delta(
				[](auto& changed) { changed.gap_interval_operations = 0; });
	}
	SECTION("initial build cannot duplicate the pending baseline gap") {
		check_bad_initial_delta(
				[](auto& changed) { ++changed.gap_interval_operations; });
	}
	SECTION("arc construction") {
		check_bad_initial_delta([](auto& changed) { ++changed.arcs_constructed; });
	}
	SECTION("arc evaluation") {
		check_bad_initial_delta([](auto& changed) { ++changed.arcs_evaluated; });
	}
	SECTION("initial build cannot consume a refinement") {
		check_bad_initial_delta([](auto& changed) { ++changed.arc_refinements; });
	}

	SECTION("G topology is exact") {
		auto changed = initial_projection();
		changed.current_live_arcs = initial_grid - 1;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::InitialBuild, fingerprint,
				Access::initial_build(delta, changed), retained, std::nullopt,
				committed, std::nullopt));
	}
}

TEST_CASE("General direct transition is one exact parent delta",
          "[unit][supnorm][disc][general][evidence][direct]") {
	auto const fingerprint = chebyshev_full_fingerprint();
	auto const retained = live_cover(fingerprint);
	auto const committed = after_direct(fingerprint);
	auto const delta = direct_delta();
	REQUIRE(general::valid_general_transition(
			general::GeneralAction::DirectBatch, fingerprint,
			Access::direct_batch(delta, direct_projection()), retained, std::nullopt,
			committed, std::nullopt));

	CHECK(delta.native_recurrence_steps == 8);
	CHECK(delta.point_evaluations == 2);
	CHECK(delta.interval_operations == 2);
	CHECK(delta.gap_interval_operations == 3);
	CHECK(delta.arcs_constructed == 2);
	CHECK(delta.arcs_evaluated == 2);
	CHECK(delta.arc_refinements == 1);
	auto const adaptive_delta =
			delta.native_recurrence_steps + delta.point_evaluations +
			delta.interval_operations + delta.arcs_constructed +
			delta.arcs_evaluated + delta.arc_refinements;
	CHECK(adaptive_delta == 17);
	CHECK(adaptive_delta + delta.gap_interval_operations == 20);
	CHECK(committed.work.total_work_units == retained.work.total_work_units + 20);
	CHECK(committed.work.adaptive_work_units ==
	      retained.work.adaptive_work_units + 17);
	CHECK(committed.work.interval_operations ==
	      retained.work.interval_operations + 5);
	CHECK(committed.work.adaptive_interval_operations ==
	      retained.work.adaptive_interval_operations + 2);

	SECTION("recurrence") {
		check_bad_direct_delta(
				[](auto& changed) { ++changed.native_recurrence_steps; });
	}
	SECTION("point evaluation") {
		check_bad_direct_delta([](auto& changed) { ++changed.point_evaluations; });
	}
	SECTION("origin interval work") {
		check_bad_direct_delta(
				[](auto& changed) { ++changed.interval_operations; });
	}
	SECTION("current gap work") {
		check_bad_direct_delta(
				[](auto& changed) { ++changed.gap_interval_operations; });
	}
	SECTION("children constructed") {
		check_bad_direct_delta([](auto& changed) { ++changed.arcs_constructed; });
	}
	SECTION("children evaluated") {
		check_bad_direct_delta([](auto& changed) { ++changed.arcs_evaluated; });
	}
	SECTION("exactly one parent is refined") {
		check_bad_direct_delta([](auto& changed) { ++changed.arc_refinements; });
	}

	SECTION("one parent commits one net live arc") {
		auto changed = direct_projection();
		++changed.current_live_arcs;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::DirectBatch, fingerprint,
				Access::direct_batch(delta, changed), retained, std::nullopt, committed,
				std::nullopt));
	}

	SECTION("both children are staged before commit") {
		auto changed = direct_projection();
		--changed.peak_live_arcs;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::DirectBatch, fingerprint,
				Access::direct_batch(delta, changed), retained, std::nullopt, committed,
				std::nullopt));
	}

	SECTION("storage admits the committed topology") {
		auto changed = direct_projection();
		changed.arc_pool_capacity = committed.current_live_arcs - 1;
		auto changed_committed = committed;
		changed_committed.arc_pool_capacity = committed.current_live_arcs - 1;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::DirectBatch, fingerprint,
				Access::direct_batch(delta, changed), retained, std::nullopt,
				changed_committed, std::nullopt));
	}

	SECTION("pending children do not force committed-capacity growth") {
		auto boundary_retained = retained;
		for (auto const [committed_live, staged_live] :
		     std::array{std::pair{std::size_t{9}, std::size_t{10}},
		                std::pair{std::size_t{10}, std::size_t{11}},
		                std::pair{std::size_t{11}, std::size_t{12}}}) {
			auto projection = direct_projection();
			projection.current_live_arcs = committed_live;
			projection.peak_live_arcs = staged_live;
			projection.arc_pool_capacity = 12;
			projection.heap_capacity = 12;
			auto next = general::implementation::expected_general_transition(
					general::GeneralAction::DirectBatch, fingerprint,
					Access::direct_batch(delta, projection), boundary_retained);
			REQUIRE(next.has_value());
			boundary_retained = *next;
		}
		REQUIRE(boundary_retained.current_live_arcs == 11);
		REQUIRE(boundary_retained.arc_pool_capacity == 12);
		REQUIRE(boundary_retained.heap_capacity == 12);

		auto projection = direct_projection();
		projection.current_live_arcs = 12;
		projection.peak_live_arcs = 13;
		projection.arc_pool_capacity = 12;
		projection.heap_capacity = 12;
		auto const plan = Access::direct_batch(delta, projection);
		auto next = general::implementation::expected_general_transition(
				general::GeneralAction::DirectBatch, fingerprint, plan,
				boundary_retained);
		REQUIRE(next.has_value());
		CHECK(next->current_live_arcs == 12);
		CHECK(next->work.peak_live_arcs == 13);
		CHECK(next->arc_pool_capacity == 12);
		CHECK(next->heap_capacity == 12);
		CHECK(general::valid_general_transition(
				general::GeneralAction::DirectBatch, fingerprint, plan,
				boundary_retained, std::nullopt, *next, std::nullopt));
	}
}

TEST_CASE("General transition shape makes commit and rejection exclusive",
          "[unit][supnorm][disc][general][evidence][typestate]") {
	auto const fingerprint = chebyshev_full_fingerprint();
	auto const retained = prepared(fingerprint);
	auto const next = live_cover(fingerprint);
	auto const resource = general::GeneralResourceSnapshot{
			.kind = polynomial::SupNormResourceKind::GridSize,
			.current = 0,
			.required_next_lower_bound = initial_grid,
			.required_next_upper_bound = initial_grid,
			.workspace_peak_bytes = general::GeneralResourceRequirement{2048, 2048},
			.live_arcs =
					general::GeneralResourceRequirement{initial_grid, initial_grid},
			.grid_size =
					general::GeneralResourceRequirement{initial_grid, initial_grid},
			.refinement_count = std::nullopt,
			.adaptive_work = general::GeneralResourceRequirement{
					retained.work.adaptive_work_units + 64,
					retained.work.adaptive_work_units + 64}};

	CHECK(general::valid_general_transition_shape(
			general::GeneralAction::InitialBuild, retained, std::nullopt, next,
			std::nullopt));
	CHECK(general::valid_general_transition_shape(
			general::GeneralAction::InitialBuild, retained, next, std::nullopt,
			resource));
	CHECK_FALSE(general::valid_general_transition_shape(
			general::GeneralAction::InitialBuild, retained, next, next, resource));
	CHECK_FALSE(general::valid_general_transition_shape(
			general::GeneralAction::InitialBuild, retained, next, std::nullopt,
			std::nullopt));
	CHECK_FALSE(general::valid_general_transition_shape(
			general::GeneralAction::InitialBuild, retained, std::nullopt, next,
			resource));

	auto direct_only = resource;
	direct_only.kind = polynomial::SupNormResourceKind::GridSize;
	CHECK_FALSE(general::valid_general_transition_shape(
			general::GeneralAction::DirectBatch, live_cover(fingerprint),
			after_direct(fingerprint), std::nullopt, direct_only));
}

TEST_CASE("General snapshots enforce all five cumulative resource caps",
          "[unit][supnorm][disc][general][evidence][resource]") {
	auto const snapshot = after_direct(chebyshev_full_fingerprint());
	REQUIRE(general::general_snapshot_within_caps(snapshot, config_with_caps()));

	SECTION("logical workspace") {
		CHECK_FALSE(general::general_snapshot_within_caps(
				snapshot, config_with_caps(snapshot.historical_peak_bytes - 1)));
	}
	SECTION("historical live-arc peak") {
		CHECK_FALSE(general::general_snapshot_within_caps(
				snapshot, config_with_caps(std::numeric_limits<std::size_t>::max(),
		                               snapshot.work.peak_live_arcs - 1)));
	}
	SECTION("largest grid") {
		CHECK_FALSE(general::general_snapshot_within_caps(
				snapshot, config_with_caps(std::numeric_limits<std::size_t>::max(),
		                               std::numeric_limits<std::size_t>::max(),
		                               snapshot.work.largest_grid_size - 1)));
	}
	SECTION("refinement count") {
		CHECK_FALSE(general::general_snapshot_within_caps(
				snapshot, config_with_caps(std::numeric_limits<std::size_t>::max(),
		                               std::numeric_limits<std::size_t>::max(),
		                               std::numeric_limits<std::size_t>::max(),
		                               snapshot.work.arc_refinements - 1)));
	}
	SECTION("adaptive work") {
		CHECK_FALSE(general::general_snapshot_within_caps(
				snapshot, config_with_caps(std::numeric_limits<std::size_t>::max(),
		                               std::numeric_limits<std::size_t>::max(),
		                               std::numeric_limits<std::size_t>::max(),
		                               std::numeric_limits<std::size_t>::max(),
		                               snapshot.work.adaptive_work_units - 1)));
	}
}

TEST_CASE("General initial resource evidence replays every ordered prefix",
          "[unit][supnorm][disc][general][evidence][resource]") {
	auto const fingerprint = chebyshev_full_fingerprint();
	auto const retained = prepared(fingerprint);
	auto const prospective = live_cover(fingerprint);

	SECTION("each applicable cap can reject independently") {
		auto const cases = std::array{
				std::pair{polynomial::SupNormResourceKind::WorkspacePeakBytes,
		              config_with_caps(prospective.historical_peak_bytes - 1)},
				std::pair{polynomial::SupNormResourceKind::LiveArcs,
		              config_with_caps(prospective.historical_peak_bytes,
		                               prospective.current_live_arcs - 1)},
				std::pair{polynomial::SupNormResourceKind::GridSize,
		              config_with_caps(prospective.historical_peak_bytes,
		                               prospective.current_live_arcs,
		                               prospective.work.final_grid_size - 1)},
				std::pair{polynomial::SupNormResourceKind::AdaptiveWork,
		              config_with_caps(prospective.historical_peak_bytes,
		                               prospective.current_live_arcs,
		                               prospective.work.final_grid_size,
		                               std::numeric_limits<std::size_t>::max(),
		                               prospective.work.adaptive_work_units - 1)}};
		for (auto const& [kind, config] : cases) {
			auto const resource = resource_for(general::GeneralAction::InitialBuild,
			                                   kind, retained, prospective);
			CAPTURE(kind);
			CHECK(general::valid_general_resource_transition(
					general::GeneralAction::InitialBuild, retained, prospective, resource,
					config));
		}
	}

	SECTION("a later limit cannot skip an earlier failed prefix") {
		auto const resource = resource_for(
				general::GeneralAction::InitialBuild,
				polynomial::SupNormResourceKind::LiveArcs, retained, prospective);
		CHECK_FALSE(general::valid_general_resource_transition(
				general::GeneralAction::InitialBuild, retained, prospective, resource,
				config_with_caps(prospective.historical_peak_bytes - 1,
		                     prospective.current_live_arcs - 1)));
	}

	SECTION("selected current lower and upper fields are exact") {
		auto const config = config_with_caps(prospective.historical_peak_bytes - 1);
		auto resource =
				resource_for(general::GeneralAction::InitialBuild,
		                 polynomial::SupNormResourceKind::WorkspacePeakBytes,
		                 retained, prospective);
		REQUIRE(general::valid_general_resource_transition(
				general::GeneralAction::InitialBuild, retained, prospective, resource,
				config));

		++resource.current;
		CHECK_FALSE(general::valid_general_resource_transition(
				general::GeneralAction::InitialBuild, retained, prospective, resource,
				config));
		--resource.current;
		++resource.required_next_lower_bound;
		CHECK_FALSE(general::valid_general_resource_transition(
				general::GeneralAction::InitialBuild, retained, prospective, resource,
				config));
		--resource.required_next_lower_bound;
		resource.required_next_upper_bound.reset();
		CHECK_FALSE(general::valid_general_resource_transition(
				general::GeneralAction::InitialBuild, retained, prospective, resource,
				config));
	}

	SECTION("all five requirement slots are exact") {
		auto const config = config_with_caps(prospective.historical_peak_bytes - 1);
		auto canonical =
				resource_for(general::GeneralAction::InitialBuild,
		                 polynomial::SupNormResourceKind::WorkspacePeakBytes,
		                 retained, prospective);
		for (auto field : {&general::GeneralResourceSnapshot::workspace_peak_bytes,
		                   &general::GeneralResourceSnapshot::live_arcs,
		                   &general::GeneralResourceSnapshot::grid_size,
		                   &general::GeneralResourceSnapshot::adaptive_work}) {
			auto changed = canonical;
			++(changed.*field)->lower_bound;
			CHECK_FALSE(general::valid_general_resource_transition(
					general::GeneralAction::InitialBuild, retained, prospective, changed,
					config));
		}
		auto changed = canonical;
		changed.refinement_count = exact_resource(1);
		CHECK_FALSE(general::valid_general_resource_transition(
				general::GeneralAction::InitialBuild, retained, prospective, changed,
				config));
	}

	SECTION("retained state must still be within every cap") {
		auto const resource = resource_for(
				general::GeneralAction::InitialBuild,
				polynomial::SupNormResourceKind::AdaptiveWork, retained, prospective);
		CHECK_FALSE(general::valid_general_resource_transition(
				general::GeneralAction::InitialBuild, retained, prospective, resource,
				config_with_caps(retained.historical_peak_bytes - 1,
		                     std::numeric_limits<std::size_t>::max(),
		                     std::numeric_limits<std::size_t>::max(),
		                     std::numeric_limits<std::size_t>::max(),
		                     prospective.work.adaptive_work_units - 1)));
	}
}

TEST_CASE(
		"General direct resource evidence binds staged live and refinement totals",
		"[unit][supnorm][disc][general][evidence][resource]") {
	auto const fingerprint = chebyshev_full_fingerprint();
	auto const retained = live_cover(fingerprint);
	auto const prospective = after_direct(fingerprint);
	auto const config = config_with_caps(
			prospective.historical_peak_bytes, prospective.work.peak_live_arcs,
			prospective.work.final_grid_size, prospective.work.arc_refinements - 1,
			prospective.work.adaptive_work_units);
	auto const refinement = resource_for(
			general::GeneralAction::DirectBatch,
			polynomial::SupNormResourceKind::RefinementCount, retained, prospective);
	REQUIRE(general::valid_general_resource_transition(
			general::GeneralAction::DirectBatch, retained, prospective, refinement,
			config));
	REQUIRE(refinement.live_arcs);
	CHECK(refinement.live_arcs->lower_bound == initial_grid + 2);
	REQUIRE(refinement.refinement_count);
	CHECK(refinement.refinement_count->lower_bound == 1);

	SECTION("staged live requirement is not the committed live count") {
		auto changed = refinement;
		changed.live_arcs = exact_resource(prospective.current_live_arcs);
		CHECK_FALSE(general::valid_general_resource_transition(
				general::GeneralAction::DirectBatch, retained, prospective, changed,
				config));
	}

	SECTION("direct transitions do not report a grid requirement") {
		auto changed = refinement;
		changed.grid_size = exact_resource(prospective.work.final_grid_size);
		CHECK_FALSE(general::valid_general_resource_transition(
				general::GeneralAction::DirectBatch, retained, prospective, changed,
				config));
	}
}

TEST_CASE(
		"General report finalization charges exactly three interval operations",
		"[unit][supnorm][disc][general][evidence][report]") {
	auto const report_base = after_direct(chebyshev_full_fingerprint());
	auto reported = report_base;
	reported.work.total_work_units += 3;
	reported.work.interval_operations += 3;
	REQUIRE(general::valid_general_report_snapshot(report_base, reported));

	SECTION("total charge") {
		auto changed = reported;
		++changed.work.total_work_units;
		CHECK_FALSE(general::valid_general_report_snapshot(report_base, changed));
	}
	SECTION("interval category") {
		auto changed = reported;
		++changed.work.interval_operations;
		++changed.work.total_work_units;
		CHECK_FALSE(general::valid_general_report_snapshot(report_base, changed));
	}
	SECTION("no memory or topology may change") {
		auto changed = reported;
		++changed.historical_peak_bytes;
		++changed.memory.logical_workspace_peak_bytes;
		CHECK_FALSE(general::valid_general_report_snapshot(report_base, changed));
	}
}

TEST_CASE("General certificate factories seal every action result",
          "[unit][supnorm][disc][general][evidence][certificate]") {
	SECTION("native baseline completion") {
		auto const fingerprint = make_native_fingerprint();
		auto const retained = baseline(fingerprint);
		auto certificate = Access::native_completion(fingerprint, retained);
		REQUIRE(certificate.has_value());
		CHECK(general::valid_general_certificate_transition(*certificate));
		CHECK(certificate->action() == general::GeneralAction::NativeCompletion);
		CHECK(certificate->action_plan().kind() ==
		      general::GeneralPlanKind::NativeCompletion);
		CHECK(general::same_general_ledger(certificate->retained_snapshot(),
		                                   retained));
		REQUIRE(certificate->committed_snapshot().has_value());
		CHECK(general::same_general_ledger(*certificate->committed_snapshot(),
		                                   retained));
		CHECK(general::same_general_ledger(certificate->report_base_snapshot(),
		                                   retained));
		CHECK_FALSE(certificate->prospective_snapshot().has_value());
		CHECK_FALSE(certificate->rejected_resource().has_value());

		auto changed = retained;
		++changed.work.coefficient_scans;
		++changed.work.total_work_units;
		CHECK_FALSE(general::valid_general_transition(
				general::GeneralAction::NativeCompletion, fingerprint,
				Access::native_completion_plan(), retained, std::nullopt, changed,
				std::nullopt));

		SECTION("the native action rejects every other sealed plan") {
			CHECK_FALSE(general::valid_general_transition(
					general::GeneralAction::NativeCompletion, fingerprint,
					Access::conversion_and_classification(), retained, std::nullopt,
					retained, std::nullopt));
		}

		SECTION("the native action has neither a prospective nor resource branch") {
			auto const conversion = chebyshev_conversion_fingerprint();
			auto const resource =
					resource_for(general::GeneralAction::PrepareWorking,
			                 polynomial::SupNormResourceKind::WorkspacePeakBytes,
			                 baseline(conversion), conversion_ready(conversion));
			CHECK_FALSE(general::valid_general_transition(
					general::GeneralAction::NativeCompletion, fingerprint,
					Access::native_completion_plan(), retained, retained, std::nullopt,
					resource));
			CHECK_FALSE(general::valid_general_transition(
					general::GeneralAction::NativeCompletion, fingerprint,
					Access::native_completion_plan(), retained, std::nullopt, retained,
					resource));
		}

		SECTION("the native action is an exact source-only baseline identity") {
			auto changed_stage = retained;
			changed_stage.stage = general::GeneralStage::ConversionReady;
			CHECK_FALSE(
					Access::native_completion(fingerprint, changed_stage).has_value());

			auto changed_memory = retained;
			changed_memory.memory.logical_workspace_peak_bytes = 1;
			changed_memory.historical_peak_bytes = 1;
			CHECK_FALSE(
					Access::native_completion(fingerprint, changed_memory).has_value());
		}
	}

	SECTION("committed preparation") {
		auto const fingerprint = chebyshev_conversion_fingerprint();
		auto certificate = Access::prepared_working(
				fingerprint, Access::conversion_and_classification(),
				baseline(fingerprint), conversion_ready(fingerprint));
		REQUIRE(certificate.has_value());
		CHECK(general::valid_general_certificate_transition(*certificate));
		CHECK(certificate->action() == general::GeneralAction::PrepareWorking);
		CHECK(certificate->committed_snapshot().has_value());
		CHECK_FALSE(certificate->prospective_snapshot().has_value());
		CHECK_FALSE(certificate->rejected_resource().has_value());
	}

	SECTION("rejected preparation") {
		auto const config =
				config_with_caps(chebyshev_conversion_logical_bytes - 1);
		auto const fingerprint = make_fingerprint(
				polynomial::Basis::Chebyshev,
				general::GeneralPreparationScope::ConversionOnly, source_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				chebyshev_conversion_bytes, config);
		auto const retained = baseline(fingerprint);
		auto const prospective = conversion_ready(fingerprint);
		auto const resource =
				resource_for(general::GeneralAction::PrepareWorking,
		                 polynomial::SupNormResourceKind::WorkspacePeakBytes,
		                 retained, prospective);
		auto certificate = Access::rejected_preparation(
				fingerprint, Access::conversion_and_classification(), retained,
				prospective, resource);
		REQUIRE(certificate.has_value());
		CHECK(general::valid_general_certificate_transition(*certificate));
		CHECK(certificate->prospective_snapshot().has_value());
		CHECK_FALSE(certificate->committed_snapshot().has_value());
		CHECK(certificate->rejected_resource() == resource);
	}

	SECTION("committed initial build") {
		auto const fingerprint = chebyshev_full_fingerprint();
		auto certificate = Access::committed_initial_build(
				fingerprint,
				Access::initial_build(initial_delta(), initial_projection()),
				prepared(fingerprint), live_cover(fingerprint));
		REQUIRE(certificate.has_value());
		CHECK(general::valid_general_certificate_transition(*certificate));
		CHECK(certificate->action() == general::GeneralAction::InitialBuild);
		CHECK(certificate->committed_snapshot().has_value());
	}

	SECTION("rejected initial build") {
		auto const config = config_with_caps(
				std::numeric_limits<std::size_t>::max(),
				std::numeric_limits<std::size_t>::max(), initial_grid - 1);
		auto const fingerprint = make_fingerprint(
				polynomial::Basis::Chebyshev,
				general::GeneralPreparationScope::ConversionAndTrim, active_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				chebyshev_preparation_bytes, config);
		auto const retained = prepared(fingerprint);
		auto const prospective = live_cover(fingerprint);
		auto const resource = resource_for(
				general::GeneralAction::InitialBuild,
				polynomial::SupNormResourceKind::GridSize, retained, prospective);
		auto certificate = Access::rejected_initial_build(
				fingerprint,
				Access::initial_build(initial_delta(), initial_projection()), retained,
				prospective, resource);
		REQUIRE(certificate.has_value());
		CHECK(general::valid_general_certificate_transition(*certificate));
		CHECK(certificate->rejected_resource() == resource);
	}

	SECTION("committed direct batch") {
		auto const fingerprint = chebyshev_full_fingerprint();
		auto certificate = Access::committed_direct_batch(
				fingerprint, Access::direct_batch(direct_delta(), direct_projection()),
				live_cover(fingerprint), after_direct(fingerprint));
		REQUIRE(certificate.has_value());
		CHECK(general::valid_general_certificate_transition(*certificate));
		CHECK(certificate->action() == general::GeneralAction::DirectBatch);
		CHECK(certificate->committed_snapshot().has_value());
	}

	SECTION("rejected direct batch") {
		auto const config =
				config_with_caps(std::numeric_limits<std::size_t>::max(),
		                     std::numeric_limits<std::size_t>::max(),
		                     std::numeric_limits<std::size_t>::max(), 0);
		auto const fingerprint = make_fingerprint(
				polynomial::Basis::Chebyshev,
				general::GeneralPreparationScope::ConversionAndTrim, active_count,
				source_count, source_count, source_payload_bytes, dense_working_bytes,
				chebyshev_preparation_bytes, config);
		auto const retained = live_cover(fingerprint);
		auto const prospective = after_direct(fingerprint);
		auto const resource =
				resource_for(general::GeneralAction::DirectBatch,
		                 polynomial::SupNormResourceKind::RefinementCount, retained,
		                 prospective);
		auto certificate = Access::rejected_direct_batch(
				fingerprint, Access::direct_batch(direct_delta(), direct_projection()),
				retained, prospective, resource);
		REQUIRE(certificate.has_value());
		CHECK(general::valid_general_certificate_transition(*certificate));
		CHECK(certificate->rejected_resource() == resource);
	}

	SECTION("a malformed action result never receives a certificate") {
		auto const fingerprint = chebyshev_full_fingerprint();
		auto changed = after_direct(fingerprint);
		++changed.current_live_arcs;
		auto certificate = Access::committed_direct_batch(
				fingerprint, Access::direct_batch(direct_delta(), direct_projection()),
				live_cover(fingerprint), changed);
		REQUIRE_FALSE(certificate.has_value());
		CHECK(certificate.error() == polynomial::SupNormFailure::InvalidEnclosure);
	}
}

TEST_CASE("Native completion seals only a certified center-point baseline",
          "[unit][supnorm][disc][general][evidence][native][report]") {
	using Interval = quest_qsvt::intervals::interval<Real>;

	auto const fingerprint = make_native_fingerprint();
	auto certificate =
			Access::native_completion(fingerprint, baseline(fingerprint));
	REQUIRE(certificate.has_value());
	auto const center = fingerprint.center();
	auto witness = polynomial::SupNormWitness<Real>::center_point(
			Rectangle{Interval::point(center.real()), Interval::point(center.imag())},
			center, 1.0);
	auto gap = polynomial::SupNormGapCertificate<Real>::create(
			1.0, 1.0, fingerprint.config());
	REQUIRE(gap.has_value());
	REQUIRE(gap->certified());
	auto const report = general::GeneralReportView<Real>{
			.lower_bound = 1.0,
			.upper_bound = 1.0,
			.rigor = polynomial::SupNormRigor::OutwardRounded,
			.termination = polynomial::SupNormTermination::CertifiedTolerance,
			.witness = &witness,
			.gap_certificate = &*gap};
	auto reported = certificate->report_base_snapshot();
	reported.work.total_work_units += 3;
	reported.work.interval_operations += 3;
	auto finalized = Access::finalize(*certificate, reported, report);
	REQUIRE(finalized.has_value());

	SECTION("finalization admits only the exact three-operation report charge") {
		auto plus_two = certificate->report_base_snapshot();
		plus_two.work.total_work_units += 2;
		plus_two.work.interval_operations += 2;
		CHECK_FALSE(Access::finalize(*certificate, plus_two, report).has_value());

		auto plus_four = certificate->report_base_snapshot();
		plus_four.work.total_work_units += 4;
		plus_four.work.interval_operations += 4;
		CHECK_FALSE(Access::finalize(*certificate, plus_four, report).has_value());

		auto wrong_category = certificate->report_base_snapshot();
		wrong_category.work.total_work_units += 3;
		wrong_category.work.coefficient_scans += 3;
		CHECK_FALSE(
				Access::finalize(*certificate, wrong_category, report).has_value());
	}

	SECTION("finalization seals rigor termination witness and certified gap") {
		auto changed = report;
		changed.rigor = polynomial::SupNormRigor::Exact;
		CHECK_FALSE(Access::finalize(*certificate, reported, changed).has_value());

		changed = report;
		changed.termination = polynomial::SupNormTermination::PrecisionStall;
		CHECK_FALSE(Access::finalize(*certificate, reported, changed).has_value());

		changed = report;
		changed.witness = nullptr;
		CHECK_FALSE(Access::finalize(*certificate, reported, changed).has_value());

		auto boundary = polynomial::SupNormWitness<Real>::dyadic_boundary(
				polynomial::DyadicAngleProvenance{0, 0, 0},
				Rectangle{Interval::point(center.real()),
		              Interval::point(center.imag())},
				center, 1.0);
		changed = report;
		changed.witness = &boundary;
		CHECK_FALSE(Access::finalize(*certificate, reported, changed).has_value());

		changed = report;
		changed.gap_certificate = nullptr;
		CHECK_FALSE(Access::finalize(*certificate, reported, changed).has_value());

		auto uncertified_gap = polynomial::SupNormGapCertificate<Real>::create(
				1.0, 2.0, fingerprint.config());
		REQUIRE(uncertified_gap.has_value());
		REQUIRE_FALSE(uncertified_gap->certified());
		changed = report;
		changed.gap_certificate = &*uncertified_gap;
		CHECK_FALSE(Access::finalize(*certificate, reported, changed).has_value());
	}

	auto const work = polynomial::SupNormWork{finalized->snapshot().work};
	auto const memory =
			polynomial::SupNormMemoryEvidence{finalized->snapshot().memory};
	auto replay = general::GeneralReplayView<Real>{
			.center = center,
			.radius = fingerprint.radius(),
			.report = report,
			.analytic_method = std::nullopt,
			.config = fingerprint.config(),
			.support = fingerprint.support(),
			.tail = fingerprint.tail(),
			.work = work,
			.memory = memory,
			.source_coefficient_capacity = fingerprint.source_coefficient_capacity(),
			.working_coefficient_capacity = 0,
			.working_active_span = 0,
			.preparation_scope = general::GeneralPreparationScope::NativeOnly,
			.source_coefficient_payload_bytes =
					fingerprint.source_coefficient_payload_bytes(),
			.working_coefficient_payload_bytes = 0,
			.prepared_coefficient_peak_bytes = 0,
			.resource_evidence = nullptr};
	REQUIRE(general::valid_general_evidence(*finalized, replay));
	auto make_native_replay = [&](auto const& candidate_support,
	                              auto const& candidate_tail) {
		return general::GeneralReplayView<Real>{
				.center = replay.center,
				.radius = replay.radius,
				.report = replay.report,
				.analytic_method = replay.analytic_method,
				.config = replay.config,
				.support = candidate_support,
				.tail = candidate_tail,
				.work = replay.work,
				.memory = replay.memory,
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
				.resource_evidence = replay.resource_evidence};
	};

	SECTION("precision stall cannot masquerade as native completion") {
		replay.report.termination = polynomial::SupNormTermination::PrecisionStall;
		CHECK_FALSE(general::valid_general_evidence(*finalized, replay));
	}

	SECTION("a boundary witness cannot masquerade as the native center") {
		auto boundary = polynomial::SupNormWitness<Real>::dyadic_boundary(
				polynomial::DyadicAngleProvenance{0, 0, 0},
				Rectangle{Interval::point(center.real()),
		              Interval::point(center.imag())},
				center, 1.0);
		replay.report.witness = &boundary;
		CHECK_FALSE(general::valid_general_evidence(*finalized, replay));
	}

	SECTION(
			"native replay seals support tail resource and analytic exclusivity") {
		auto const changed_support =
				make_support(polynomial::Basis::Chebyshev, active_count);
		auto support_replay =
				make_native_replay(changed_support, fingerprint.tail());
		CHECK_FALSE(general::valid_general_evidence(*finalized, support_replay));

		auto const changed_tail = make_tail(source_count);
		auto tail_replay = make_native_replay(fingerprint.support(), changed_tail);
		CHECK_FALSE(general::valid_general_evidence(*finalized, tail_replay));

		auto analytic_replay = replay;
		analytic_replay.analytic_method =
				polynomial::SupNormAnalyticMethod::Constant;
		CHECK_FALSE(general::valid_general_evidence(*finalized, analytic_replay));

		auto resource_replay = replay;
		resource_replay.resource_evidence =
				static_cast<polynomial::SupNormResourceEvidence const*>(
						static_cast<void const*>(&fingerprint));
		CHECK_FALSE(general::valid_general_evidence(*finalized, resource_replay));
	}

	SECTION("native replay seals every absent working-lifetime field") {
		auto rejects = [&](auto mutation) {
			auto changed = replay;
			mutation(changed);
			CHECK_FALSE(general::valid_general_evidence(*finalized, changed));
		};
		rejects([](auto& changed) { ++changed.source_coefficient_capacity; });
		rejects([](auto& changed) { ++changed.working_coefficient_capacity; });
		rejects([](auto& changed) { ++changed.working_active_span; });
		rejects([](auto& changed) {
			changed.preparation_scope =
					general::GeneralPreparationScope::ConversionOnly;
		});
		rejects([](auto& changed) { ++changed.source_coefficient_payload_bytes; });
		rejects([](auto& changed) { ++changed.working_coefficient_payload_bytes; });
		rejects([](auto& changed) { ++changed.prepared_coefficient_peak_bytes; });
	}

	SECTION("native replay seals every center witness field") {
		auto changed_point = polynomial::SupNormWitness<Real>::center_point(
				Rectangle{Interval{center.real(), center.real() + 0.25},
		              Interval::point(center.imag())},
				center, 1.0);
		auto point_replay = replay;
		point_replay.report.witness = &changed_point;
		CHECK_FALSE(general::valid_general_evidence(*finalized, point_replay));

		auto changed_display = polynomial::SupNormWitness<Real>::center_point(
				Rectangle{Interval::point(center.real()),
		              Interval::point(center.imag())},
				center + std::complex<Real>{0.25, 0.0}, 1.0);
		auto display_replay = replay;
		display_replay.report.witness = &changed_display;
		CHECK_FALSE(general::valid_general_evidence(*finalized, display_replay));

		auto changed_magnitude = polynomial::SupNormWitness<Real>::center_point(
				Rectangle{Interval::point(center.real()),
		              Interval::point(center.imag())},
				center, 0.5);
		auto magnitude_replay = replay;
		magnitude_replay.report.witness = &changed_magnitude;
		CHECK_FALSE(general::valid_general_evidence(*finalized, magnitude_replay));
	}
}

TEST_CASE(
		"General report finalization seals numerical evidence and full replay",
		"[unit][supnorm][disc][general][evidence][report][replay]") {
	using Interval = quest_qsvt::intervals::interval<Real>;

	auto const fingerprint = chebyshev_full_fingerprint();
	auto certificate = Access::committed_initial_build(
			fingerprint, Access::initial_build(initial_delta(), initial_projection()),
			prepared(fingerprint), live_cover(fingerprint));
	REQUIRE(certificate.has_value());
	REQUIRE_FALSE(certificate->finalized());

	auto witness = polynomial::SupNormWitness<Real>::dyadic_boundary(
			polynomial::DyadicAngleProvenance{1, 3, 7},
			Rectangle{Interval::point(1.0), Interval::point(0.0)}, {1.0, 0.0}, 1.0);
	auto gap = polynomial::SupNormGapCertificate<Real>::create(
			1.0, 1.0, certificate->fingerprint().config());
	REQUIRE(gap.has_value());
	auto const report = general::GeneralReportView<Real>{
			.lower_bound = 1.0,
			.upper_bound = 1.0,
			.rigor = polynomial::SupNormRigor::OutwardRounded,
			.termination = polynomial::SupNormTermination::CertifiedTolerance,
			.witness = &witness,
			.gap_certificate = &*gap};
	auto reported = certificate->report_base_snapshot();
	reported.work.total_work_units += 3;
	reported.work.interval_operations += 3;
	auto finalized = Access::finalize(*certificate, reported, report);
	REQUIRE(finalized.has_value());
	REQUIRE(finalized->finalized());
	REQUIRE(finalized->report_seal().has_value());
	CHECK(general::valid_general_certificate_transition(*finalized));

	auto const work = polynomial::SupNormWork{finalized->snapshot().work};
	auto const memory =
			polynomial::SupNormMemoryEvidence{finalized->snapshot().memory};
	auto make_replay =
			[&](general::GeneralReportView<Real> candidate_report,
	        polynomial::SupNormWork const& candidate_work,
	        polynomial::SupNormMemoryEvidence const& candidate_memory) {
				auto const& sealed = finalized->fingerprint();
				return general::GeneralReplayView<Real>{
						.center = sealed.center(),
						.radius = sealed.radius(),
						.report = candidate_report,
						.analytic_method = std::nullopt,
						.config = sealed.config(),
						.support = sealed.support(),
						.tail = sealed.tail(),
						.work = candidate_work,
						.memory = candidate_memory,
						.source_coefficient_capacity = sealed.source_coefficient_capacity(),
						.working_coefficient_capacity =
								sealed.working_coefficient_capacity(),
						.working_active_span = sealed.working_active_span(),
						.preparation_scope = sealed.preparation_scope(),
						.source_coefficient_payload_bytes =
								sealed.source_coefficient_payload_bytes(),
						.working_coefficient_payload_bytes =
								sealed.working_coefficient_payload_bytes(),
						.prepared_coefficient_peak_bytes =
								sealed.prepared_coefficient_peak_bytes(),
						.resource_evidence = nullptr};
			};
	auto const replay = make_replay(report, work, memory);
	REQUIRE(general::valid_general_evidence(*finalized, replay));
	auto rejects_replay = [&](auto mutation) {
		auto changed = replay;
		mutation(changed);
		CHECK_FALSE(general::valid_general_evidence(*finalized, changed));
	};

	SECTION(
			"an intermediate conversion-only certificate cannot become a report") {
		auto const conversion = chebyshev_conversion_fingerprint();
		auto intermediate = Access::prepared_working(
				conversion, Access::conversion_and_classification(),
				baseline(conversion), conversion_ready(conversion));
		REQUIRE(intermediate.has_value());
		auto intermediate_reported = intermediate->report_base_snapshot();
		intermediate_reported.work.total_work_units += 3;
		intermediate_reported.work.interval_operations += 3;
		CHECK_FALSE(Access::finalize(*intermediate, intermediate_reported, report)
		                .has_value());
	}

	SECTION("finalization happens exactly once") {
		CHECK_FALSE(Access::finalize(*finalized, reported, report).has_value());
	}

	SECTION("finalization rejects any charge other than exact plus three") {
		auto changed = reported;
		++changed.work.total_work_units;
		CHECK_FALSE(Access::finalize(*certificate, changed, report).has_value());
	}

	SECTION("an unfinalized transition is not candidate evidence") {
		CHECK_FALSE(general::valid_general_evidence(*certificate, replay));
	}

	SECTION("bounds rigor and termination are sealed") {
		rejects_replay([](auto& changed) { changed.report.lower_bound = 0.5; });
		rejects_replay([](auto& changed) { changed.report.upper_bound = 1.5; });
		rejects_replay([](auto& changed) {
			changed.report.rigor = polynomial::SupNormRigor::Exact;
		});
		rejects_replay([](auto& changed) {
			changed.report.termination = polynomial::SupNormTermination::WorkLimit;
		});
	}

	SECTION("analytic completion cannot masquerade as general evidence") {
		rejects_replay([](auto& changed) {
			changed.analytic_method = polynomial::SupNormAnalyticMethod::Constant;
			changed.report.termination =
					polynomial::SupNormTermination::AnalyticCompletion;
		});
	}

	SECTION(
			"witness kind dyadic lineage rectangle display and magnitude are "
			"sealed") {
		auto center = polynomial::SupNormWitness<Real>::center_point(
				Rectangle{Interval::point(1.0), Interval::point(0.0)}, {1.0, 0.0}, 1.0);
		rejects_replay([&](auto& changed) { changed.report.witness = &center; });

		auto lineage = polynomial::SupNormWitness<Real>::dyadic_boundary(
				polynomial::DyadicAngleProvenance{1, 3, 6},
				Rectangle{Interval::point(1.0), Interval::point(0.0)}, {1.0, 0.0}, 1.0);
		rejects_replay([&](auto& changed) { changed.report.witness = &lineage; });

		auto rectangle = polynomial::SupNormWitness<Real>::dyadic_boundary(
				polynomial::DyadicAngleProvenance{1, 3, 7},
				Rectangle{Interval{0.5, 1.0}, Interval::point(0.0)}, {1.0, 0.0}, 1.0);
		rejects_replay([&](auto& changed) { changed.report.witness = &rectangle; });

		auto display = polynomial::SupNormWitness<Real>::dyadic_boundary(
				polynomial::DyadicAngleProvenance{1, 3, 7},
				Rectangle{Interval::point(1.0), Interval::point(0.0)}, {0.5, 0.0}, 1.0);
		rejects_replay([&](auto& changed) { changed.report.witness = &display; });

		auto magnitude = polynomial::SupNormWitness<Real>::dyadic_boundary(
				polynomial::DyadicAngleProvenance{1, 3, 7},
				Rectangle{Interval::point(1.0), Interval::point(0.0)}, {1.0, 0.0}, 0.5);
		rejects_replay([&](auto& changed) { changed.report.witness = &magnitude; });
	}

	SECTION("both stored gap fields are sealed") {
		auto changed_gap = polynomial::SupNormGapCertificate<Real>::create(
				1.0, 1.5, finalized->fingerprint().config());
		REQUIRE(changed_gap.has_value());
		rejects_replay(
				[&](auto& changed) { changed.report.gap_certificate = &*changed_gap; });
	}

	SECTION("fingerprint scalar and capacity fields replay exactly") {
		rejects_replay(
				[](auto& changed) { changed.center += std::complex<Real>{0.25, 0.0}; });
		rejects_replay([](auto& changed) { changed.radius += 0.25; });
		rejects_replay(
				[](auto& changed) { ++changed.source_coefficient_capacity; });
		rejects_replay(
				[](auto& changed) { ++changed.working_coefficient_capacity; });
		rejects_replay([](auto& changed) { --changed.working_active_span; });
		rejects_replay([](auto& changed) {
			changed.preparation_scope =
					general::GeneralPreparationScope::ConversionOnly;
		});
		rejects_replay(
				[](auto& changed) { ++changed.source_coefficient_payload_bytes; });
		rejects_replay(
				[](auto& changed) { ++changed.working_coefficient_payload_bytes; });
		rejects_replay(
				[](auto& changed) { ++changed.prepared_coefficient_peak_bytes; });
	}

	SECTION("reported work and memory replay exactly") {
		auto bad_work_counters = finalized->snapshot().work;
		++bad_work_counters.interval_operations;
		++bad_work_counters.total_work_units;
		auto const bad_work = polynomial::SupNormWork{bad_work_counters};
		CHECK_FALSE(general::valid_general_evidence(
				*finalized, make_replay(report, bad_work, memory)));

		auto bad_memory_counters = finalized->snapshot().memory;
		++bad_memory_counters.transition_index_bytes;
		auto const bad_memory =
				polynomial::SupNormMemoryEvidence{bad_memory_counters};
		CHECK_FALSE(general::valid_general_evidence(
				*finalized, make_replay(report, work, bad_memory)));
	}
}

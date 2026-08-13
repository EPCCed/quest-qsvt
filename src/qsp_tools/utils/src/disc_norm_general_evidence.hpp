//
// Source-private typestate evidence for the direct general-disc engine.
//
#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <optional>
#include <utility>

#include "polynomial/disc_norm.hpp"

namespace qsp_tools::polynomial::detail::general_disc {

enum class GeneralAction : std::uint8_t {
	NativeCompletion,
	PrepareWorking,
	InitialBuild,
	DirectBatch
};

enum class GeneralStage : std::uint8_t {
	NativeBaseline,
	ConversionReady,
	PreparedOnly,
	LiveCover
};

enum class GeneralPreparationScope : std::uint8_t {
	NativeOnly,
	ConversionOnly,
	ConversionAndTrim
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
class GeneralWorkingFactory;

template <quest_qsvt::intervals::production_interval_endpoint Real>
class GeneralCoverCommitter;

template <quest_qsvt::intervals::production_interval_endpoint Real>
class GeneralReportFinalizer;

template <quest_qsvt::intervals::production_interval_endpoint Real>
class GeneralEvidenceCertificate;

template <quest_qsvt::intervals::production_interval_endpoint Real>
class GeneralEvidenceTestAccess;

template <quest_qsvt::intervals::production_interval_endpoint Real>
struct GeneralReportView {
	Real lower_bound;
	Real upper_bound;
	SupNormRigor rigor;
	SupNormTermination termination;
	SupNormWitness<Real> const* witness{};
	SupNormGapCertificate<Real> const* gap_certificate{};
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto same_general_interval(
		quest_qsvt::intervals::interval<Real> const& left,
		quest_qsvt::intervals::interval<Real> const& right) noexcept -> bool {
	if (left.is_empty() || right.is_empty()) {
		return left.is_empty() == right.is_empty();
	}
	return left.lower_unchecked() == right.lower_unchecked() &&
	       left.upper_unchecked() == right.upper_unchecked();
}

[[nodiscard]] constexpr auto same_general_angle(
		std::optional<DyadicAngleProvenance> const& left,
		std::optional<DyadicAngleProvenance> const& right) noexcept -> bool {
	return left.has_value() == right.has_value() &&
	       (!left || (left->numerator() == right->numerator() &&
	                  left->denominator_power() == right->denominator_power() &&
	                  left->lineage() == right->lineage()));
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto same_general_witness(
		SupNormWitness<Real> const& left,
		SupNormWitness<Real> const& right) noexcept -> bool {
	return left.kind() == right.kind() &&
	       same_general_angle(left.angle(), right.angle()) &&
	       same_general_interval(left.point().real(), right.point().real()) &&
	       same_general_interval(left.point().imaginary(),
	                             right.point().imaginary()) &&
	       left.display_point() == right.display_point() &&
	       left.magnitude_lower_bound() == right.magnitude_lower_bound();
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto same_general_gap(
		SupNormGapCertificate<Real> const& left,
		SupNormGapCertificate<Real> const& right) noexcept -> bool {
	return left.gap_upper_bound() == right.gap_upper_bound() &&
	       left.tolerance_lower_bound() == right.tolerance_lower_bound();
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
class GeneralReportSeal {
 public:
	[[nodiscard]] auto view() const noexcept -> GeneralReportView<Real> {
		return {.lower_bound = lower_bound_,
		        .upper_bound = upper_bound_,
		        .rigor = rigor_,
		        .termination = termination_,
		        .witness = witness_ ? &*witness_ : nullptr,
		        .gap_certificate = gap_certificate_ ? &*gap_certificate_ : nullptr};
	}

 private:
	explicit GeneralReportSeal(GeneralReportView<Real> const& report)
			: lower_bound_{report.lower_bound},
				upper_bound_{report.upper_bound},
				rigor_{report.rigor},
				termination_{report.termination},
				witness_{report.witness ? std::optional{*report.witness}
	                              : std::nullopt},
				gap_certificate_{report.gap_certificate
	                           ? std::optional{*report.gap_certificate}
	                           : std::nullopt} {}

	Real lower_bound_{};
	Real upper_bound_{};
	SupNormRigor rigor_{};
	SupNormTermination termination_{};
	std::optional<SupNormWitness<Real>> witness_;
	std::optional<SupNormGapCertificate<Real>> gap_certificate_;

	friend class GeneralReportFinalizer<Real>;
	friend class GeneralEvidenceTestAccess<Real>;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto same_general_report(GeneralReportSeal<Real> const& sealed,
                                       GeneralReportView<Real> const& reported)
		-> bool {
	auto const expected = sealed.view();
	if (expected.lower_bound != reported.lower_bound ||
	    expected.upper_bound != reported.upper_bound ||
	    expected.rigor != reported.rigor ||
	    expected.termination != reported.termination ||
	    (expected.witness != nullptr) != (reported.witness != nullptr) ||
	    (expected.gap_certificate != nullptr) !=
	        (reported.gap_certificate != nullptr)) {
		return false;
	}
	return (!expected.witness ||
	        same_general_witness(*expected.witness, *reported.witness)) &&
	       (!expected.gap_certificate ||
	        same_general_gap(*expected.gap_certificate,
	                         *reported.gap_certificate));
}

struct GeneralResourceRequirement {
	std::size_t lower_bound{};
	std::optional<std::size_t> upper_bound;

	[[nodiscard]] friend constexpr auto operator==(
			GeneralResourceRequirement const&,
			GeneralResourceRequirement const&) -> bool = default;
};

struct GeneralResourceSnapshot {
	SupNormResourceKind kind{};
	std::size_t current{};
	std::size_t required_next_lower_bound{};
	std::optional<std::size_t> required_next_upper_bound;
	std::optional<GeneralResourceRequirement> workspace_peak_bytes;
	std::optional<GeneralResourceRequirement> live_arcs;
	std::optional<GeneralResourceRequirement> grid_size;
	std::optional<GeneralResourceRequirement> refinement_count;
	std::optional<GeneralResourceRequirement> adaptive_work;

	[[nodiscard]] friend constexpr auto operator==(GeneralResourceSnapshot const&,
	                                               GeneralResourceSnapshot const&)
			-> bool = default;
};

[[nodiscard]] constexpr auto snapshot_general_requirement(
		std::optional<SupNormResourceRequirement> const& requirement)
		-> std::optional<GeneralResourceRequirement> {
	return requirement
	           ? std::optional{GeneralResourceRequirement{
									 requirement->lower_bound(), requirement->upper_bound()}}
	           : std::nullopt;
}

[[nodiscard]] constexpr auto snapshot_general_resource(
		SupNormResourceEvidence const& evidence) -> GeneralResourceSnapshot {
	return {
			.kind = evidence.kind(),
			.current = evidence.current(),
			.required_next_lower_bound = evidence.required_next_lower_bound(),
			.required_next_upper_bound = evidence.required_next_upper_bound(),
			.workspace_peak_bytes = snapshot_general_requirement(
					evidence.workspace_peak_bytes_requirement()),
			.live_arcs =
					snapshot_general_requirement(evidence.live_arcs_requirement()),
			.grid_size =
					snapshot_general_requirement(evidence.grid_size_requirement()),
			.refinement_count =
					snapshot_general_requirement(evidence.refinement_count_requirement()),
			.adaptive_work =
					snapshot_general_requirement(evidence.adaptive_work_requirement())};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
class GeneralFingerprint {
 public:
	GeneralFingerprint(std::complex<Real> center,
	                   Real radius,
	                   SupNormConfig<Real> config,
	                   SupNormSupportEvidence<Real> support,
	                   SupNormTailEvidence<Real> tail,
	                   std::size_t source_coefficient_capacity,
	                   std::size_t working_coefficient_capacity,
	                   std::size_t working_active_span,
	                   GeneralPreparationScope preparation_scope,
	                   std::size_t source_coefficient_payload_bytes,
	                   std::size_t working_coefficient_payload_bytes,
	                   std::size_t prepared_coefficient_peak_bytes)
			: center_{center},
				radius_{radius},
				config_{std::move(config)},
				support_{std::move(support)},
				tail_{std::move(tail)},
				source_coefficient_capacity_{source_coefficient_capacity},
				working_coefficient_capacity_{working_coefficient_capacity},
				working_active_span_{working_active_span},
				preparation_scope_{preparation_scope},
				source_coefficient_payload_bytes_{source_coefficient_payload_bytes},
				working_coefficient_payload_bytes_{working_coefficient_payload_bytes},
				prepared_coefficient_peak_bytes_{prepared_coefficient_peak_bytes} {}

	[[nodiscard]] constexpr auto center() const noexcept -> std::complex<Real> {
		return center_;
	}
	[[nodiscard]] constexpr auto radius() const noexcept -> Real {
		return radius_;
	}
	[[nodiscard]] constexpr auto config() const noexcept
			-> SupNormConfig<Real> const& {
		return config_;
	}
	[[nodiscard]] constexpr auto support() const noexcept
			-> SupNormSupportEvidence<Real> const& {
		return support_;
	}
	[[nodiscard]] constexpr auto tail() const noexcept
			-> SupNormTailEvidence<Real> const& {
		return tail_;
	}
	[[nodiscard]] constexpr auto source_coefficient_capacity() const noexcept
			-> std::size_t {
		return source_coefficient_capacity_;
	}
	[[nodiscard]] constexpr auto working_coefficient_capacity() const noexcept
			-> std::size_t {
		return working_coefficient_capacity_;
	}
	[[nodiscard]] constexpr auto working_active_span() const noexcept
			-> std::size_t {
		return working_active_span_;
	}
	[[nodiscard]] constexpr auto preparation_scope() const noexcept
			-> GeneralPreparationScope {
		return preparation_scope_;
	}
	[[nodiscard]] constexpr auto source_coefficient_payload_bytes() const noexcept
			-> std::size_t {
		return source_coefficient_payload_bytes_;
	}
	[[nodiscard]] constexpr auto working_coefficient_payload_bytes()
			const noexcept -> std::size_t {
		return working_coefficient_payload_bytes_;
	}
	[[nodiscard]] constexpr auto prepared_coefficient_peak_bytes() const noexcept
			-> std::size_t {
		return prepared_coefficient_peak_bytes_;
	}

 private:
	std::complex<Real> center_{};
	Real radius_{};
	SupNormConfig<Real> config_{};
	SupNormSupportEvidence<Real> support_;
	SupNormTailEvidence<Real> tail_;
	std::size_t source_coefficient_capacity_{};
	std::size_t working_coefficient_capacity_{};
	std::size_t working_active_span_{};
	GeneralPreparationScope preparation_scope_{};
	std::size_t source_coefficient_payload_bytes_{};
	std::size_t working_coefficient_payload_bytes_{};
	std::size_t prepared_coefficient_peak_bytes_{};
};

struct GeneralLedgerSnapshot {
	SupNormWorkCounters work{};
	SupNormMemoryCounters memory{};
	GeneralStage stage{GeneralStage::NativeBaseline};
	std::size_t current_live_arcs{};
	std::size_t arc_pool_capacity{};
	std::size_t heap_capacity{};
	std::size_t working_storage_bytes{};
	std::size_t historical_peak_bytes{};
};

struct GeneralWorkDelta {
	std::size_t coefficient_scans{};
	std::size_t native_recurrence_steps{};
	std::size_t point_evaluations{};
	std::size_t interval_operations{};
	std::size_t gap_interval_operations{};
	std::size_t exact_geometry_proofs{};
	std::size_t arcs_constructed{};
	std::size_t arcs_evaluated{};
	std::size_t arc_refinements{};
};

struct GeneralTrimExecutionPlan {
	std::size_t coefficient_scans{};
	std::size_t interval_operations{};
	std::size_t exact_geometry_proofs{};
	std::size_t coefficient_peak_slots{};
	std::size_t transition_index_bytes{};
};

struct GeneralCoverProjection {
	std::size_t initial_grid_size{};
	std::size_t final_grid_size{};
	std::size_t largest_grid_size{};
	std::size_t current_live_arcs{};
	std::size_t peak_live_arcs{};
	std::size_t arc_pool_capacity{};
	std::size_t heap_capacity{};
	std::size_t logical_workspace_peak_bytes{};
	std::size_t arc_pool_bytes{};
	std::size_t heap_id_bytes{};
	std::size_t pending_child_bytes{};
	std::size_t transition_index_bytes{};
};

enum class GeneralPlanKind : std::uint8_t {
	NativeCompletion,
	ConversionAndClassification,
	TrimExecution,
	InitialBuild,
	DirectBatch
};

class GeneralActionPlan {
 public:
	[[nodiscard]] constexpr auto kind() const noexcept -> GeneralPlanKind {
		return kind_;
	}
	[[nodiscard]] constexpr auto work() const noexcept
			-> GeneralWorkDelta const& {
		return work_;
	}
	[[nodiscard]] constexpr auto trim() const noexcept
			-> GeneralTrimExecutionPlan const& {
		return trim_;
	}
	[[nodiscard]] constexpr auto cover() const noexcept
			-> std::optional<GeneralCoverProjection> const& {
		return cover_;
	}

 private:
	[[nodiscard]] static constexpr auto native_completion() -> GeneralActionPlan {
		return GeneralActionPlan{
				GeneralPlanKind::NativeCompletion, {}, {}, std::nullopt};
	}
	[[nodiscard]] static constexpr auto conversion_and_classification()
			-> GeneralActionPlan {
		return GeneralActionPlan{
				GeneralPlanKind::ConversionAndClassification, {}, {}, std::nullopt};
	}
	[[nodiscard]] static constexpr auto trim_execution(
			GeneralTrimExecutionPlan trim) -> GeneralActionPlan {
		return GeneralActionPlan{
				GeneralPlanKind::TrimExecution,
				{.coefficient_scans = trim.coefficient_scans,
		     .interval_operations = trim.interval_operations,
		     .exact_geometry_proofs = trim.exact_geometry_proofs},
				trim,
				std::nullopt};
	}
	[[nodiscard]] static constexpr auto initial_build(
			GeneralWorkDelta work,
			GeneralCoverProjection projection) -> GeneralActionPlan {
		return GeneralActionPlan{
				GeneralPlanKind::InitialBuild, work, {}, projection};
	}
	[[nodiscard]] static constexpr auto direct_batch(
			GeneralWorkDelta work,
			GeneralCoverProjection projection) -> GeneralActionPlan {
		return GeneralActionPlan{
				GeneralPlanKind::DirectBatch, work, {}, projection};
	}

	constexpr GeneralActionPlan(GeneralPlanKind kind,
	                            GeneralWorkDelta work,
	                            GeneralTrimExecutionPlan trim,
	                            std::optional<GeneralCoverProjection> cover)
			: kind_{kind}, work_{work}, trim_{trim}, cover_{cover} {}

	GeneralPlanKind kind_;
	GeneralWorkDelta work_;
	GeneralTrimExecutionPlan trim_;
	std::optional<GeneralCoverProjection> cover_;

	template <quest_qsvt::intervals::production_interval_endpoint Real>
	friend class GeneralWorkingFactory;
	template <quest_qsvt::intervals::production_interval_endpoint Real>
	friend class GeneralCoverCommitter;
	template <quest_qsvt::intervals::production_interval_endpoint Real>
	friend class GeneralEvidenceCertificate;
	template <quest_qsvt::intervals::production_interval_endpoint Real>
	friend class GeneralEvidenceTestAccess;
};

[[nodiscard]] constexpr auto same_general_work(
		SupNormWorkCounters const& left,
		SupNormWorkCounters const& right) noexcept -> bool {
	return left.total_work_units == right.total_work_units &&
	       left.adaptive_work_units == right.adaptive_work_units &&
	       left.coefficient_scans == right.coefficient_scans &&
	       left.adaptive_coefficient_scans == right.adaptive_coefficient_scans &&
	       left.native_recurrence_steps == right.native_recurrence_steps &&
	       left.adaptive_native_recurrence_steps ==
	           right.adaptive_native_recurrence_steps &&
	       left.point_evaluations == right.point_evaluations &&
	       left.adaptive_point_evaluations == right.adaptive_point_evaluations &&
	       left.interval_operations == right.interval_operations &&
	       left.adaptive_interval_operations ==
	           right.adaptive_interval_operations &&
	       left.exact_geometry_proofs == right.exact_geometry_proofs &&
	       left.fft_twiddles == right.fft_twiddles &&
	       left.fft_butterflies == right.fft_butterflies &&
	       left.arcs_constructed == right.arcs_constructed &&
	       left.arcs_evaluated == right.arcs_evaluated &&
	       left.arc_refinements == right.arc_refinements &&
	       left.uniform_rebuilds == right.uniform_rebuilds &&
	       left.initial_grid_size == right.initial_grid_size &&
	       left.final_grid_size == right.final_grid_size &&
	       left.largest_grid_size == right.largest_grid_size &&
	       left.current_live_arcs == right.current_live_arcs &&
	       left.peak_live_arcs == right.peak_live_arcs;
}

[[nodiscard]] constexpr auto same_general_memory(
		SupNormMemoryCounters const& left,
		SupNormMemoryCounters const& right) noexcept -> bool {
	return left.source_coefficient_payload_bytes ==
	           right.source_coefficient_payload_bytes &&
	       left.logical_workspace_peak_bytes ==
	           right.logical_workspace_peak_bytes &&
	       left.prepared_coefficient_bytes == right.prepared_coefficient_bytes &&
	       left.fft_buffer_bytes == right.fft_buffer_bytes &&
	       left.fft_scratch_bytes == right.fft_scratch_bytes &&
	       left.twiddle_table_bytes == right.twiddle_table_bytes &&
	       left.arc_pool_bytes == right.arc_pool_bytes &&
	       left.heap_id_bytes == right.heap_id_bytes &&
	       left.pending_child_bytes == right.pending_child_bytes &&
	       left.transition_index_bytes == right.transition_index_bytes;
}

[[nodiscard]] constexpr auto same_general_ledger(
		GeneralLedgerSnapshot const& left,
		GeneralLedgerSnapshot const& right) noexcept -> bool {
	return same_general_work(left.work, right.work) &&
	       same_general_memory(left.memory, right.memory) &&
	       left.stage == right.stage &&
	       left.current_live_arcs == right.current_live_arcs &&
	       left.arc_pool_capacity == right.arc_pool_capacity &&
	       left.heap_capacity == right.heap_capacity &&
	       left.working_storage_bytes == right.working_storage_bytes &&
	       left.historical_peak_bytes == right.historical_peak_bytes;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto same_general_config(
		SupNormConfig<Real> const& left,
		SupNormConfig<Real> const& right) noexcept -> bool {
	return left.absolute_tolerance() == right.absolute_tolerance() &&
	       left.relative_tolerance() == right.relative_tolerance() &&
	       left.tail_policy() == right.tail_policy() &&
	       left.coefficient_threshold() == right.coefficient_threshold() &&
	       left.minimum_grid_size() == right.minimum_grid_size() &&
	       left.maximum_grid_size() == right.maximum_grid_size() &&
	       left.maximum_arc_count() == right.maximum_arc_count() &&
	       left.maximum_refinements() == right.maximum_refinements() &&
	       left.maximum_adaptive_work() == right.maximum_adaptive_work() &&
	       left.maximum_workspace_bytes() == right.maximum_workspace_bytes();
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto same_general_parameters(
		BasisParams<Real> const& left,
		BasisParams<Real> const& right) noexcept -> bool {
	return left.hermite_convention() == right.hermite_convention() &&
	       left.laguerre_alpha() == right.laguerre_alpha() &&
	       left.jacobi_alpha() == right.jacobi_alpha() &&
	       left.jacobi_beta() == right.jacobi_beta();
}

[[nodiscard]] constexpr auto same_general_range(
		std::optional<ExponentRange> const& left,
		std::optional<ExponentRange> const& right) noexcept -> bool {
	return left.has_value() == right.has_value() &&
	       (!left || (left->first_exponent() == right->first_exponent() &&
	                  left->last_exponent() == right->last_exponent()));
}

[[nodiscard]] constexpr auto same_general_support_range(
		std::optional<CoefficientSupport> const& left,
		std::optional<CoefficientSupport> const& right) noexcept -> bool {
	return left.has_value() == right.has_value() &&
	       (!left || (left->first_exponent() == right->first_exponent() &&
	                  left->last_exponent() == right->last_exponent() &&
	                  left->nonzero_count() == right->nonzero_count()));
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto same_general_support(
		SupNormSupportEvidence<Real> const& left,
		SupNormSupportEvidence<Real> const& right) noexcept -> bool {
	return left.source_basis() == right.source_basis() &&
	       left.working_basis() == right.working_basis() &&
	       same_general_parameters(left.source_parameters(),
	                               right.source_parameters()) &&
	       same_general_range(left.source_allocated_range(),
	                          right.source_allocated_range()) &&
	       same_general_support_range(left.source_nonzero_support(),
	                                  right.source_nonzero_support()) &&
	       same_general_support_range(left.converted_nonzero_support(),
	                                  right.converted_nonzero_support()) &&
	       same_general_support_range(left.retained_nonzero_support(),
	                                  right.retained_nonzero_support());
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto same_general_tail(
		SupNormTailEvidence<Real> const& left,
		SupNormTailEvidence<Real> const& right) noexcept -> bool {
	return left.policy() == right.policy() &&
	       left.requested_threshold() == right.requested_threshold() &&
	       left.applied() == right.applied() &&
	       left.discarded_coefficient_count() ==
	           right.discarded_coefficient_count() &&
	       left.discarded_l1_upper_bound() == right.discarded_l1_upper_bound() &&
	       left.disc_weighted_upper_bound() == right.disc_weighted_upper_bound();
}

namespace implementation {

[[nodiscard]] constexpr auto checked_add(std::size_t left, std::size_t right)
		-> std::optional<std::size_t> {
	if (right > std::numeric_limits<std::size_t>::max() - left) {
		return std::nullopt;
	}
	return left + right;
}

[[nodiscard]] constexpr auto checked_multiply(std::size_t left,
                                              std::size_t right)
		-> std::optional<std::size_t> {
	if (left != 0 && right > std::numeric_limits<std::size_t>::max() / left) {
		return std::nullopt;
	}
	return left * right;
}

template <std::size_t Size>
[[nodiscard]] constexpr auto checked_sum(
		std::array<std::size_t, Size> const& values) -> std::optional<std::size_t> {
	auto result = std::size_t{};
	for (auto value : values) {
		auto const next = checked_add(result, value);
		if (!next) {
			return std::nullopt;
		}
		result = *next;
	}
	return result;
}

[[nodiscard]] constexpr auto valid_basis(Basis basis) noexcept -> bool {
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

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto reserved_centered_unit_route(
		GeneralFingerprint<Real> const& fingerprint) noexcept -> bool {
	auto const basis = fingerprint.support().source_basis();
	return (basis == Basis::Monomial || basis == Basis::Laurent) &&
	       fingerprint.center() == std::complex<Real>{} &&
	       fingerprint.radius() == Real{1};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto analytic_native_route(
		GeneralFingerprint<Real> const& fingerprint) noexcept -> bool {
	auto const& source = fingerprint.support().source_nonzero_support();
	auto const basis = fingerprint.support().source_basis();
	return !source || fingerprint.radius() == Real{} ||
	       (source->first_exponent() == 0 && source->last_exponent() == 0) ||
	       ((basis == Basis::Monomial || basis == Basis::Laurent) &&
	        source->nonzero_count() == 1);
}

[[nodiscard]] constexpr auto allocated_count(
		std::optional<ExponentRange> const& range) -> std::optional<std::size_t> {
	if (!range) {
		return std::size_t{};
	}
	auto const difference = static_cast<std::int64_t>(range->last_exponent()) -
	                        static_cast<std::int64_t>(range->first_exponent());
	if (difference < 0 || static_cast<std::uint64_t>(difference) >=
	                          std::numeric_limits<std::size_t>::max()) {
		return std::nullopt;
	}
	return static_cast<std::size_t>(difference) + 1;
}

[[nodiscard]] constexpr auto active_span(
		std::optional<CoefficientSupport> const& support)
		-> std::optional<std::size_t> {
	if (!support) {
		return std::size_t{};
	}
	auto const difference = static_cast<std::int64_t>(support->last_exponent()) -
	                        static_cast<std::int64_t>(support->first_exponent());
	if (difference < 0 || static_cast<std::uint64_t>(difference) >=
	                          std::numeric_limits<std::size_t>::max()) {
		return std::nullopt;
	}
	return static_cast<std::size_t>(difference) + 1;
}

[[nodiscard]] constexpr auto valid_support_item(
		CoefficientSupport const& support) -> bool {
	auto const span = active_span(std::optional{support});
	return span && support.nonzero_count() != 0 &&
	       support.nonzero_count() <= *span;
}

[[nodiscard]] constexpr auto contains_support(ExponentRange const& outer,
                                              CoefficientSupport const& inner)
		-> bool {
	return outer.first_exponent() <= inner.first_exponent() &&
	       inner.last_exponent() <= outer.last_exponent();
}

[[nodiscard]] constexpr auto contains_support(CoefficientSupport const& outer,
                                              CoefficientSupport const& inner)
		-> bool {
	return outer.first_exponent() <= inner.first_exponent() &&
	       inner.last_exponent() <= outer.last_exponent() &&
	       inner.nonzero_count() <= outer.nonzero_count();
}

[[nodiscard]] constexpr auto same_support_item(CoefficientSupport const& left,
                                               CoefficientSupport const& right)
		-> bool {
	return left.first_exponent() == right.first_exponent() &&
	       left.last_exponent() == right.last_exponent() &&
	       left.nonzero_count() == right.nonzero_count();
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto valid_support_provenance(
		GeneralFingerprint<Real> const& fingerprint) -> bool {
	auto const& evidence = fingerprint.support();
	auto const& allocated = evidence.source_allocated_range();
	auto const& source = evidence.source_nonzero_support();
	auto const& converted = evidence.converted_nonzero_support();
	auto const& retained = evidence.retained_nonzero_support();
	if (!allocated || allocated->first_exponent() > allocated->last_exponent() ||
	    (source && (!valid_support_item(*source) ||
	                !contains_support(*allocated, *source))) ||
	    (converted && (!valid_support_item(*converted) ||
	                   !contains_support(*allocated, *converted))) ||
	    (retained && (!valid_support_item(*retained) ||
	                  !contains_support(*allocated, *retained))) ||
	    (!source && (converted || retained))) {
		return false;
	}
	auto const final_working = evidence.source_basis() == Basis::Laurent
	                               ? Basis::Laurent
	                               : Basis::Monomial;
	auto const working_is_source =
			evidence.working_basis() == evidence.source_basis();
	if (!working_is_source && evidence.working_basis() != final_working) {
		return false;
	}
	if (!working_is_source && source && !converted) {
		return false;
	}
	if (working_is_source && converted &&
	    (!source || !same_support_item(*source, *converted))) {
		return false;
	}
	if (retained) {
		auto const* outer = converted ? &*converted : source ? &*source : nullptr;
		if (!outer || !contains_support(*outer, *retained)) {
			return false;
		}
	}
	if (fingerprint.preparation_scope() ==
	    GeneralPreparationScope::ConversionAndTrim) {
		auto const span = active_span(retained);
		if (!span || *span != fingerprint.working_active_span() ||
		    evidence.working_basis() != final_working || (source && !converted)) {
			return false;
		}
	}
	return true;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto conversion_active_basis_count(
		GeneralFingerprint<Real> const& fingerprint) -> std::optional<std::size_t> {
	auto const basis = fingerprint.support().source_basis();
	auto const capacity = fingerprint.source_coefficient_capacity();
	if (basis == Basis::Monomial || basis == Basis::Laurent) {
		return capacity;
	}
	if (basis != Basis::Chebyshev && basis != Basis::Hermite &&
	    basis != Basis::Laguerre && basis != Basis::Jacobi) {
		return std::nullopt;
	}
	auto const& allocated = fingerprint.support().source_allocated_range();
	if (!allocated || allocated->first_exponent() != 0 || capacity == 0 ||
	    capacity - 1 >
	        static_cast<std::size_t>(std::numeric_limits<int>::max()) ||
	    allocated->last_exponent() != static_cast<int>(capacity - 1)) {
		return std::nullopt;
	}
	auto const& support = fingerprint.support().source_nonzero_support();
	if (!support) {
		return std::size_t{};
	}
	if (support->last_exponent() < 0) {
		return std::nullopt;
	}
	auto const active =
			static_cast<std::size_t>(support->last_exponent()) + std::size_t{1};
	return active <= capacity ? std::optional{active} : std::nullopt;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto valid_tail_provenance(
		GeneralFingerprint<Real> const& fingerprint) -> bool {
	auto const& tail = fingerprint.tail();
	if (!std::isfinite(tail.requested_threshold()) ||
	    tail.requested_threshold() < Real{} ||
	    !std::isfinite(tail.discarded_l1_upper_bound()) ||
	    tail.discarded_l1_upper_bound() < Real{} ||
	    !std::isfinite(tail.disc_weighted_upper_bound()) ||
	    tail.disc_weighted_upper_bound() < Real{} ||
	    tail.discarded_coefficient_count() >
	        fingerprint.working_coefficient_capacity()) {
		return false;
	}
	if (!tail.applied()) {
		return tail.discarded_coefficient_count() == 0 &&
		       tail.discarded_l1_upper_bound() == Real{} &&
		       tail.disc_weighted_upper_bound() == Real{};
	}
	auto const retained_count =
			fingerprint.support().retained_nonzero_support()
					? fingerprint.support().retained_nonzero_support()->nonzero_count()
					: std::size_t{};
	if (retained_count > fingerprint.source_coefficient_capacity() ||
	    tail.discarded_coefficient_count() !=
	        fingerprint.source_coefficient_capacity() - retained_count) {
		return false;
	}
	auto const& working = fingerprint.support().converted_nonzero_support()
	                          ? fingerprint.support().converted_nonzero_support()
	                          : fingerprint.support().source_nonzero_support();
	if (tail.policy() == CoefficientTailPolicy::ExactZero) {
		return tail.requested_threshold() == Real{} &&
		       tail.discarded_l1_upper_bound() == Real{} &&
		       tail.disc_weighted_upper_bound() == Real{} &&
		       working.has_value() ==
		           fingerprint.support().retained_nonzero_support().has_value() &&
		       (!working ||
		        same_support_item(
								*working, *fingerprint.support().retained_nonzero_support()));
	}
	if (tail.policy() != CoefficientTailPolicy::Threshold) {
		return false;
	}
	auto const working_count = working ? working->nonzero_count() : std::size_t{};
	if (retained_count > working_count ||
	    (retained_count < working_count &&
	     tail.discarded_l1_upper_bound() == Real{})) {
		return false;
	}
	return retained_count != working_count ||
	       (working.has_value() ==
	            fingerprint.support().retained_nonzero_support().has_value() &&
	        (!working ||
	         same_support_item(
							 *working, *fingerprint.support().retained_nonzero_support())));
}

struct ConversionPlan {
	std::size_t coefficient_scans{};
	std::size_t native_recurrence_steps{};
	std::size_t interval_operations{};
	std::size_t coefficient_peak_slots{};
};

[[nodiscard]] constexpr auto conversion_plan(Basis basis,
                                             std::size_t count,
                                             std::size_t active_basis_count)
		-> std::optional<ConversionPlan> {
	if (active_basis_count > count) {
		return std::nullopt;
	}
	if (basis == Basis::Monomial || basis == Basis::Laurent) {
		return ConversionPlan{.coefficient_scans = count,
		                      .coefficient_peak_slots = count};
	}
	if (basis != Basis::Chebyshev && basis != Basis::Hermite &&
	    basis != Basis::Laguerre && basis != Basis::Jacobi) {
		return std::nullopt;
	}
	auto const validation_and_support_scans =
			checked_multiply(count, std::size_t{2});
	auto const scans =
			validation_and_support_scans
					? checked_add(*validation_and_support_scans, active_basis_count)
					: std::nullopt;
	auto const peak = checked_multiply(count, std::size_t{4});
	auto const next_count = checked_add(active_basis_count, std::size_t{1});
	auto const accumulation =
			next_count ? checked_multiply(active_basis_count, *next_count)
								 : std::nullopt;
	if (!scans || !peak || !accumulation) {
		return std::nullopt;
	}
	auto const initialization =
			active_basis_count > 1 && basis == Basis::Laguerre ? std::size_t{2}
			: active_basis_count > 1 && basis == Basis::Jacobi ? std::size_t{7}
																												 : std::size_t{};
	auto const intervals = checked_add(*accumulation, initialization);
	if (!intervals) {
		return std::nullopt;
	}
	return ConversionPlan{.coefficient_scans = *scans,
	                      .native_recurrence_steps = active_basis_count > 2
	                                                     ? active_basis_count - 2
	                                                     : std::size_t{},
	                      .interval_operations = *intervals,
	                      .coefficient_peak_slots = *peak};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto conversion_peak_bytes(Basis basis,
                                                   std::size_t count)
		-> std::optional<std::size_t> {
	auto const slots = basis == Basis::Monomial || basis == Basis::Laurent
	                       ? std::optional{count}
	                   : basis == Basis::Chebyshev || basis == Basis::Hermite ||
	                           basis == Basis::Laguerre || basis == Basis::Jacobi
	                       ? checked_multiply(count, std::size_t{4})
	                       : std::nullopt;
	return slots ? checked_multiply(*slots, sizeof(ComplexRectangle<Real>))
	             : std::nullopt;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto preparation_peak_bytes(
		Basis basis,
		std::size_t count,
		std::size_t active,
		GeneralPreparationScope scope) -> std::optional<std::size_t> {
	if (scope == GeneralPreparationScope::NativeOnly) {
		return std::size_t{};
	}
	auto const conversion = conversion_peak_bytes<Real>(basis, count);
	if (!conversion) {
		return std::nullopt;
	}
	if (scope == GeneralPreparationScope::ConversionOnly) {
		return conversion;
	}
	if (scope != GeneralPreparationScope::ConversionAndTrim) {
		return std::nullopt;
	}
	auto const twice = checked_multiply(count, std::size_t{2});
	auto const slots = twice ? checked_add(*twice, active) : std::nullopt;
	auto const trim =
			slots ? checked_multiply(*slots, sizeof(ComplexRectangle<Real>))
						: std::nullopt;
	return trim ? std::optional{std::max(*conversion, *trim)} : std::nullopt;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto conversion_logical_peak_bytes(Basis basis,
                                                           std::size_t count)
		-> std::optional<std::size_t> {
	auto const conversion = conversion_peak_bytes<Real>(basis, count);
	auto const dense = checked_multiply(count, sizeof(ComplexRectangle<Real>));
	auto const classified = dense ? checked_add(*dense, count) : std::nullopt;
	return conversion && classified
	           ? std::optional{std::max(*conversion, *classified)}
	           : std::nullopt;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto preparation_logical_peak_bytes(
		Basis basis,
		std::size_t count,
		std::size_t active,
		GeneralPreparationScope scope) -> std::optional<std::size_t> {
	if (scope == GeneralPreparationScope::NativeOnly) {
		return std::size_t{};
	}
	auto const conversion = conversion_logical_peak_bytes<Real>(basis, count);
	if (!conversion || scope == GeneralPreparationScope::ConversionOnly) {
		return scope == GeneralPreparationScope::ConversionOnly ? conversion
		                                                        : std::nullopt;
	}
	if (scope != GeneralPreparationScope::ConversionAndTrim) {
		return std::nullopt;
	}
	auto const twice = checked_multiply(count, std::size_t{2});
	auto const slots = twice ? checked_add(*twice, active) : std::nullopt;
	auto const rectangles =
			slots ? checked_multiply(*slots, sizeof(ComplexRectangle<Real>))
						: std::nullopt;
	auto const trim = rectangles ? checked_add(*rectangles, count) : std::nullopt;
	return trim ? std::optional{std::max(*conversion, *trim)} : std::nullopt;
}

[[nodiscard]] constexpr auto valid_work_summaries(
		SupNormWorkCounters const& work) -> bool {
	auto const total = checked_sum(std::array{
			work.coefficient_scans, work.native_recurrence_steps,
			work.point_evaluations, work.interval_operations,
			work.exact_geometry_proofs, work.fft_twiddles, work.fft_butterflies,
			work.arcs_constructed, work.arcs_evaluated, work.arc_refinements,
			work.uniform_rebuilds});
	auto const adaptive = checked_sum(std::array{
			work.adaptive_coefficient_scans, work.adaptive_native_recurrence_steps,
			work.adaptive_point_evaluations, work.adaptive_interval_operations,
			work.fft_twiddles, work.fft_butterflies, work.arcs_constructed,
			work.arcs_evaluated, work.arc_refinements, work.uniform_rebuilds,
			std::size_t{}});
	return total && adaptive && *total == work.total_work_units &&
	       *adaptive == work.adaptive_work_units &&
	       work.adaptive_coefficient_scans <= work.coefficient_scans &&
	       work.adaptive_native_recurrence_steps <=
	           work.native_recurrence_steps &&
	       work.adaptive_point_evaluations <= work.point_evaluations &&
	       work.adaptive_interval_operations <= work.interval_operations;
}

[[nodiscard]] constexpr auto zero_general_topology(
		GeneralLedgerSnapshot const& snapshot) -> bool {
	auto const& work = snapshot.work;
	auto const& memory = snapshot.memory;
	return work.fft_twiddles == 0 && work.fft_butterflies == 0 &&
	       work.arcs_constructed == 0 && work.arcs_evaluated == 0 &&
	       work.arc_refinements == 0 && work.uniform_rebuilds == 0 &&
	       work.initial_grid_size == 0 && work.final_grid_size == 0 &&
	       work.largest_grid_size == 0 && work.current_live_arcs == 0 &&
	       work.peak_live_arcs == 0 && snapshot.current_live_arcs == 0 &&
	       snapshot.arc_pool_capacity == 0 && snapshot.heap_capacity == 0 &&
	       memory.fft_buffer_bytes == 0 && memory.fft_scratch_bytes == 0 &&
	       memory.twiddle_table_bytes == 0 && memory.arc_pool_bytes == 0 &&
	       memory.heap_id_bytes == 0 && memory.pending_child_bytes == 0;
}

}  // namespace implementation

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto valid_general_fingerprint(
		GeneralFingerprint<Real> const& fingerprint) -> bool {
	auto const count = implementation::allocated_count(
			fingerprint.support().source_allocated_range());
	auto const source_bytes = implementation::checked_multiply(
			fingerprint.source_coefficient_capacity(), sizeof(std::complex<Real>));
	auto const common =
			count && source_bytes &&
			implementation::valid_basis(fingerprint.support().source_basis()) &&
			implementation::valid_basis(fingerprint.support().working_basis()) &&
			!implementation::reserved_centered_unit_route(fingerprint) &&
			implementation::valid_support_provenance(fingerprint) &&
			implementation::conversion_active_basis_count(fingerprint).has_value() &&
			implementation::valid_tail_provenance(fingerprint) &&
			fingerprint.source_coefficient_capacity() != 0 &&
			*count == fingerprint.source_coefficient_capacity() &&
			*source_bytes == fingerprint.source_coefficient_payload_bytes() &&
			fingerprint.tail().policy() == fingerprint.config().tail_policy() &&
			fingerprint.tail().requested_threshold() ==
					fingerprint.config().coefficient_threshold() &&
			std::isfinite(fingerprint.center().real()) &&
			std::isfinite(fingerprint.center().imag()) &&
			std::isfinite(fingerprint.radius()) && fingerprint.radius() >= Real{};
	if (!common) {
		return false;
	}
	if (fingerprint.preparation_scope() == GeneralPreparationScope::NativeOnly) {
		auto const& source = fingerprint.support().source_nonzero_support();
		auto const& retained = fingerprint.support().retained_nonzero_support();
		return fingerprint.working_coefficient_capacity() == 0 &&
		       fingerprint.working_active_span() == 0 &&
		       fingerprint.working_coefficient_payload_bytes() == 0 &&
		       fingerprint.prepared_coefficient_peak_bytes() == 0 &&
		       fingerprint.support().working_basis() ==
		           fingerprint.support().source_basis() &&
		       !fingerprint.support().converted_nonzero_support() &&
		       source.has_value() == retained.has_value() &&
		       (!source || implementation::same_support_item(*source, *retained)) &&
		       !fingerprint.tail().applied();
	}
	auto const working_bytes = implementation::checked_multiply(
			fingerprint.working_coefficient_capacity(),
			sizeof(ComplexRectangle<Real>));
	auto const prepared = implementation::preparation_peak_bytes<Real>(
			fingerprint.support().source_basis(),
			fingerprint.source_coefficient_capacity(),
			fingerprint.working_active_span(), fingerprint.preparation_scope());
	auto const logical = implementation::preparation_logical_peak_bytes<Real>(
			fingerprint.support().source_basis(),
			fingerprint.source_coefficient_capacity(),
			fingerprint.working_active_span(), fingerprint.preparation_scope());
	return working_bytes && prepared && logical &&
	       fingerprint.source_coefficient_capacity() ==
	           fingerprint.working_coefficient_capacity() &&
	       fingerprint.working_active_span() <=
	           fingerprint.working_coefficient_capacity() &&
	       (fingerprint.preparation_scope() !=
	            GeneralPreparationScope::ConversionOnly ||
	        fingerprint.working_active_span() ==
	            fingerprint.source_coefficient_capacity()) &&
	       *working_bytes == fingerprint.working_coefficient_payload_bytes() &&
	       *prepared == fingerprint.prepared_coefficient_peak_bytes();
}

[[nodiscard]] constexpr auto valid_general_snapshot(
		GeneralLedgerSnapshot const& snapshot) -> bool {
	auto const largest_component = std::ranges::max(std::array{
			snapshot.memory.prepared_coefficient_bytes,
			snapshot.memory.fft_buffer_bytes, snapshot.memory.fft_scratch_bytes,
			snapshot.memory.twiddle_table_bytes, snapshot.memory.arc_pool_bytes,
			snapshot.memory.heap_id_bytes, snapshot.memory.pending_child_bytes,
			snapshot.memory.transition_index_bytes});
	if (!implementation::valid_work_summaries(snapshot.work) ||
	    snapshot.current_live_arcs != snapshot.work.current_live_arcs ||
	    snapshot.historical_peak_bytes !=
	        snapshot.memory.logical_workspace_peak_bytes ||
	    largest_component > snapshot.memory.logical_workspace_peak_bytes ||
	    snapshot.working_storage_bytes >
	        snapshot.memory.prepared_coefficient_bytes) {
		return false;
	}
	switch (snapshot.stage) {
		case GeneralStage::NativeBaseline:
			return snapshot.working_storage_bytes == 0 &&
			       snapshot.memory.prepared_coefficient_bytes == 0 &&
			       snapshot.memory.transition_index_bytes == 0 &&
			       implementation::zero_general_topology(snapshot);
		case GeneralStage::ConversionReady:
		case GeneralStage::PreparedOnly:
			return implementation::zero_general_topology(snapshot);
		case GeneralStage::LiveCover:
			return snapshot.work.fft_twiddles == 0 &&
			       snapshot.work.fft_butterflies == 0 &&
			       snapshot.work.uniform_rebuilds == 0 &&
			       snapshot.memory.fft_buffer_bytes == 0 &&
			       snapshot.memory.fft_scratch_bytes == 0 &&
			       snapshot.memory.twiddle_table_bytes == 0 &&
			       snapshot.work.initial_grid_size != 0 &&
			       std::has_single_bit(snapshot.work.initial_grid_size) &&
			       std::has_single_bit(snapshot.work.final_grid_size) &&
			       std::has_single_bit(snapshot.work.largest_grid_size) &&
			       snapshot.work.initial_grid_size <= snapshot.work.final_grid_size &&
			       snapshot.work.final_grid_size <= snapshot.work.largest_grid_size &&
			       snapshot.current_live_arcs != 0 &&
			       snapshot.current_live_arcs <= snapshot.work.peak_live_arcs &&
			       snapshot.current_live_arcs <= snapshot.arc_pool_capacity &&
			       snapshot.current_live_arcs <= snapshot.heap_capacity &&
			       snapshot.work.arcs_constructed >= snapshot.current_live_arcs;
	}
	return false;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto valid_general_snapshot(
		GeneralLedgerSnapshot const& snapshot,
		GeneralFingerprint<Real> const& fingerprint) -> bool {
	if (!valid_general_snapshot(snapshot) ||
	    snapshot.memory.source_coefficient_payload_bytes !=
	        fingerprint.source_coefficient_payload_bytes()) {
		return false;
	}
	if (snapshot.stage == GeneralStage::NativeBaseline) {
		return snapshot.working_storage_bytes == 0 &&
		       snapshot.memory.prepared_coefficient_bytes == 0 &&
		       snapshot.memory.transition_index_bytes == 0;
	}
	if (snapshot.stage == GeneralStage::ConversionReady) {
		auto const prepared = implementation::conversion_peak_bytes<Real>(
				fingerprint.support().source_basis(),
				fingerprint.source_coefficient_capacity());
		auto const logical = implementation::conversion_logical_peak_bytes<Real>(
				fingerprint.support().source_basis(),
				fingerprint.source_coefficient_capacity());
		return prepared && logical &&
		       snapshot.working_storage_bytes ==
		           fingerprint.working_coefficient_payload_bytes() &&
		       snapshot.memory.prepared_coefficient_bytes == *prepared &&
		       snapshot.memory.transition_index_bytes ==
		           fingerprint.source_coefficient_capacity() &&
		       snapshot.memory.logical_workspace_peak_bytes == *logical;
	}
	auto const active_bytes = implementation::checked_multiply(
			fingerprint.working_active_span(), sizeof(ComplexRectangle<Real>));
	auto const logical = implementation::preparation_logical_peak_bytes<Real>(
			fingerprint.support().source_basis(),
			fingerprint.source_coefficient_capacity(),
			fingerprint.working_active_span(),
			GeneralPreparationScope::ConversionAndTrim);
	return active_bytes && logical &&
	       snapshot.working_storage_bytes == *active_bytes &&
	       snapshot.memory.prepared_coefficient_bytes ==
	           fingerprint.prepared_coefficient_peak_bytes() &&
	       snapshot.memory.transition_index_bytes >=
	           fingerprint.source_coefficient_capacity() &&
	       (snapshot.stage == GeneralStage::PreparedOnly
	            ? snapshot.memory.transition_index_bytes ==
	                      fingerprint.source_coefficient_capacity() &&
	                  snapshot.memory.logical_workspace_peak_bytes == *logical
	            : snapshot.memory.logical_workspace_peak_bytes >= *logical);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto general_snapshot_within_caps(
		GeneralLedgerSnapshot const& snapshot,
		SupNormConfig<Real> const& config) noexcept -> bool {
	return snapshot.historical_peak_bytes <= config.maximum_workspace_bytes() &&
	       snapshot.work.peak_live_arcs <= config.maximum_arc_count() &&
	       snapshot.work.largest_grid_size <= config.maximum_grid_size() &&
	       snapshot.work.arc_refinements <= config.maximum_refinements() &&
	       snapshot.work.adaptive_work_units <= config.maximum_adaptive_work();
}

namespace implementation {

[[nodiscard]] constexpr auto same_general_delta(
		GeneralWorkDelta const& left,
		GeneralWorkDelta const& right) noexcept -> bool {
	return left.coefficient_scans == right.coefficient_scans &&
	       left.native_recurrence_steps == right.native_recurrence_steps &&
	       left.point_evaluations == right.point_evaluations &&
	       left.interval_operations == right.interval_operations &&
	       left.gap_interval_operations == right.gap_interval_operations &&
	       left.exact_geometry_proofs == right.exact_geometry_proofs &&
	       left.arcs_constructed == right.arcs_constructed &&
	       left.arcs_evaluated == right.arcs_evaluated &&
	       left.arc_refinements == right.arc_refinements;
}

[[nodiscard]] constexpr auto apply_general_delta(SupNormWorkCounters& work,
                                                 GeneralWorkDelta const& delta)
		-> bool {
	auto add = [](std::size_t& target, std::size_t increment) {
		if (increment > std::numeric_limits<std::size_t>::max() - target) {
			return false;
		}
		target += increment;
		return true;
	};
	for (auto [target, increment] :
	     std::array<std::pair<std::size_t*, std::size_t>, 8>{
					 {{&work.coefficient_scans, delta.coefficient_scans},
	          {&work.native_recurrence_steps, delta.native_recurrence_steps},
	          {&work.point_evaluations, delta.point_evaluations},
	          {&work.interval_operations, delta.interval_operations},
	          {&work.exact_geometry_proofs, delta.exact_geometry_proofs},
	          {&work.arcs_constructed, delta.arcs_constructed},
	          {&work.arcs_evaluated, delta.arcs_evaluated},
	          {&work.arc_refinements, delta.arc_refinements}}}) {
		if (!add(*target, increment)) {
			return false;
		}
	}
	if (!add(work.interval_operations, delta.gap_interval_operations)) {
		return false;
	}
	for (auto [target, increment] :
	     std::array<std::pair<std::size_t*, std::size_t>, 4>{
					 {{&work.adaptive_coefficient_scans, delta.coefficient_scans},
	          {&work.adaptive_native_recurrence_steps,
	           delta.native_recurrence_steps},
	          {&work.adaptive_point_evaluations, delta.point_evaluations},
	          {&work.adaptive_interval_operations, delta.interval_operations}}}) {
		if (!add(*target, increment)) {
			return false;
		}
	}
	auto const total = checked_sum(std::array{
			work.coefficient_scans, work.native_recurrence_steps,
			work.point_evaluations, work.interval_operations,
			work.exact_geometry_proofs, work.fft_twiddles, work.fft_butterflies,
			work.arcs_constructed, work.arcs_evaluated, work.arc_refinements,
			work.uniform_rebuilds});
	auto const adaptive = checked_sum(std::array{
			work.adaptive_coefficient_scans, work.adaptive_native_recurrence_steps,
			work.adaptive_point_evaluations, work.adaptive_interval_operations,
			work.fft_twiddles, work.fft_butterflies, work.arcs_constructed,
			work.arcs_evaluated, work.arc_refinements, work.uniform_rebuilds,
			std::size_t{}});
	if (!total || !adaptive) {
		return false;
	}
	work.total_work_units = *total;
	work.adaptive_work_units = *adaptive;
	return true;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto conversion_and_classification_delta(
		GeneralFingerprint<Real> const& fingerprint)
		-> std::optional<GeneralWorkDelta> {
	auto const active_basis_count = conversion_active_basis_count(fingerprint);
	auto const conversion =
			active_basis_count
					? conversion_plan(fingerprint.support().source_basis(),
	                          fingerprint.source_coefficient_capacity(),
	                          *active_basis_count)
					: std::nullopt;
	if (!active_basis_count || !conversion) {
		return std::nullopt;
	}
	auto const scans = checked_add(conversion->coefficient_scans,
	                               fingerprint.source_coefficient_capacity());
	auto const intervals = checked_add(conversion->interval_operations,
	                                   fingerprint.source_coefficient_capacity());
	return scans && intervals ? std::optional{GeneralWorkDelta{
																	.coefficient_scans = *scans,
																	.native_recurrence_steps =
																			conversion->native_recurrence_steps,
																	.interval_operations = *intervals}}
	                          : std::nullopt;
}

[[nodiscard]] constexpr auto binary_power_work(std::uint64_t exponent)
		-> std::size_t {
	return exponent == 0 ? std::size_t{}
	                     : static_cast<std::size_t>(std::popcount(exponent) +
	                                                std::bit_width(exponent) - 1);
}

[[nodiscard]] constexpr auto origin_power_work(int exponent)
		-> std::optional<std::size_t> {
	if (exponent == 0) {
		return std::size_t{};
	}
	auto const magnitude = exponent > 0
	                           ? static_cast<std::uint64_t>(exponent)
	                           : static_cast<std::uint64_t>(
																	 -(static_cast<std::int64_t>(exponent) + 1)) +
	                                 1;
	auto const work = binary_power_work(magnitude);
	return exponent < 0 ? checked_add(work, std::size_t{1}) : std::optional{work};
}

[[nodiscard]] constexpr auto working_taylor_origin_work(int first_exponent)
		-> std::optional<std::size_t> {
	if (first_exponent == 0 || first_exponent == 1) {
		return std::size_t{};
	}
	if (first_exponent > 1) {
		return binary_power_work(static_cast<std::uint64_t>(first_exponent - 1));
	}
	auto const magnitude = static_cast<std::uint64_t>(
														 -(static_cast<std::int64_t>(first_exponent) + 1)) +
	                       1;
	return checked_add(binary_power_work(magnitude), std::size_t{1});
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto canonical_arc_delta(
		GeneralFingerprint<Real> const& fingerprint)
		-> std::optional<GeneralWorkDelta> {
	auto const& source = fingerprint.support().source_nonzero_support();
	auto const& retained = fingerprint.support().retained_nonzero_support();
	if (!source || !retained || fingerprint.working_active_span() == 0) {
		return std::nullopt;
	}
	auto const source_difference =
			static_cast<std::int64_t>(source->last_exponent()) -
			static_cast<std::int64_t>(source->first_exponent());
	if (source_difference < 0) {
		return std::nullopt;
	}
	auto source_recurrence = std::size_t{};
	if (fingerprint.support().source_basis() == Basis::Monomial ||
	    fingerprint.support().source_basis() == Basis::Laurent) {
		source_recurrence = static_cast<std::size_t>(source_difference);
	} else {
		if (source->first_exponent() < 0) {
			return std::nullopt;
		}
		source_recurrence = static_cast<std::size_t>(source->last_exponent());
	}
	auto const working_recurrence =
			checked_multiply(fingerprint.working_active_span() - 1, std::size_t{2});
	auto const recurrence =
			working_recurrence ? checked_add(source_recurrence, *working_recurrence)
												 : std::nullopt;
	auto const working_origin =
			working_taylor_origin_work(retained->first_exponent());
	auto intervals = working_origin ? checked_add(*working_origin, std::size_t{1})
	                                : std::nullopt;
	if (!recurrence || !intervals) {
		return std::nullopt;
	}
	if (fingerprint.support().source_basis() == Basis::Monomial ||
	    fingerprint.support().source_basis() == Basis::Laurent) {
		auto const source_origin = origin_power_work(source->first_exponent());
		intervals =
				source_origin ? checked_add(*intervals, *source_origin) : std::nullopt;
		if (!intervals) {
			return std::nullopt;
		}
	}
	return GeneralWorkDelta{.native_recurrence_steps = *recurrence,
	                        .point_evaluations = 1,
	                        .interval_operations = *intervals,
	                        .arcs_constructed = 1,
	                        .arcs_evaluated = 1};
}

[[nodiscard]] constexpr auto multiply_general_delta(GeneralWorkDelta delta,
                                                    std::size_t count)
		-> std::optional<GeneralWorkDelta> {
	for (auto field :
	     std::array{&delta.coefficient_scans, &delta.native_recurrence_steps,
	                &delta.point_evaluations, &delta.interval_operations,
	                &delta.gap_interval_operations, &delta.exact_geometry_proofs,
	                &delta.arcs_constructed, &delta.arcs_evaluated,
	                &delta.arc_refinements}) {
		auto const product = checked_multiply(*field, count);
		if (!product) {
			return std::nullopt;
		}
		*field = *product;
	}
	return delta;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto canonical_cover_delta(
		GeneralAction action,
		GeneralFingerprint<Real> const& fingerprint,
		GeneralCoverProjection const& projection)
		-> std::optional<GeneralWorkDelta> {
	auto const arc = canonical_arc_delta(fingerprint);
	if (!arc) {
		return std::nullopt;
	}
	if (action == GeneralAction::InitialBuild) {
		auto result = multiply_general_delta(*arc, projection.initial_grid_size);
		if (result) {
			result->gap_interval_operations = 3;
		}
		return result;
	}
	if (action != GeneralAction::DirectBatch) {
		return std::nullopt;
	}
	auto result = multiply_general_delta(*arc, std::size_t{2});
	if (result) {
		result->gap_interval_operations = 3;
		result->arc_refinements = 1;
	}
	return result;
}

constexpr auto apply_cover_projection(GeneralLedgerSnapshot& snapshot,
                                      GeneralCoverProjection const& projection)
		-> void {
	snapshot.stage = GeneralStage::LiveCover;
	snapshot.work.initial_grid_size = projection.initial_grid_size;
	snapshot.work.final_grid_size = projection.final_grid_size;
	snapshot.work.largest_grid_size = projection.largest_grid_size;
	snapshot.work.current_live_arcs = projection.current_live_arcs;
	snapshot.work.peak_live_arcs = projection.peak_live_arcs;
	snapshot.memory.logical_workspace_peak_bytes =
			projection.logical_workspace_peak_bytes;
	snapshot.memory.arc_pool_bytes = projection.arc_pool_bytes;
	snapshot.memory.heap_id_bytes = projection.heap_id_bytes;
	snapshot.memory.pending_child_bytes = projection.pending_child_bytes;
	snapshot.memory.transition_index_bytes = projection.transition_index_bytes;
	snapshot.current_live_arcs = projection.current_live_arcs;
	snapshot.arc_pool_capacity = projection.arc_pool_capacity;
	snapshot.heap_capacity = projection.heap_capacity;
	snapshot.historical_peak_bytes = projection.logical_workspace_peak_bytes;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto expected_general_transition(
		GeneralAction action,
		GeneralFingerprint<Real> const& fingerprint,
		GeneralActionPlan const& plan,
		GeneralLedgerSnapshot const& retained)
		-> std::optional<GeneralLedgerSnapshot> {
	auto expected = retained;
	auto const count = fingerprint.source_coefficient_capacity();
	if (action == GeneralAction::NativeCompletion) {
		auto const& trim = plan.trim();
		if (retained.stage != GeneralStage::NativeBaseline ||
		    analytic_native_route(fingerprint) ||
		    fingerprint.preparation_scope() !=
		        GeneralPreparationScope::NativeOnly ||
		    retained.memory.logical_workspace_peak_bytes != 0 ||
		    retained.memory.prepared_coefficient_bytes != 0 ||
		    retained.memory.transition_index_bytes != 0 ||
		    retained.working_storage_bytes != 0 ||
		    retained.historical_peak_bytes != 0 ||
		    plan.kind() != GeneralPlanKind::NativeCompletion || plan.cover() ||
		    !same_general_delta(plan.work(), {}) || trim.coefficient_scans != 0 ||
		    trim.interval_operations != 0 || trim.exact_geometry_proofs != 0 ||
		    trim.coefficient_peak_slots != 0 || trim.transition_index_bytes != 0) {
			return std::nullopt;
		}
		return expected;
	}
	if (action == GeneralAction::PrepareWorking) {
		if (fingerprint.preparation_scope() ==
		    GeneralPreparationScope::ConversionOnly) {
			if (plan.kind() != GeneralPlanKind::ConversionAndClassification) {
				return std::nullopt;
			}
			auto const delta = conversion_and_classification_delta(fingerprint);
			auto const prepared = conversion_peak_bytes<Real>(
					fingerprint.support().source_basis(), count);
			auto const logical = conversion_logical_peak_bytes<Real>(
					fingerprint.support().source_basis(), count);
			if (!delta || !prepared || !logical ||
			    !apply_general_delta(expected.work, *delta)) {
				return std::nullopt;
			}
			expected.stage = GeneralStage::ConversionReady;
			expected.memory.logical_workspace_peak_bytes = *logical;
			expected.memory.prepared_coefficient_bytes = *prepared;
			expected.memory.transition_index_bytes = count;
			expected.working_storage_bytes =
					fingerprint.working_coefficient_payload_bytes();
			expected.historical_peak_bytes = *logical;
			return expected;
		}
		if (fingerprint.preparation_scope() !=
		        GeneralPreparationScope::ConversionAndTrim ||
		    plan.kind() != GeneralPlanKind::TrimExecution) {
			return std::nullopt;
		}
		auto const& trim = plan.trim();
		auto const twice = checked_multiply(count, std::size_t{2});
		auto const slots =
				twice ? checked_add(*twice, fingerprint.working_active_span())
							: std::nullopt;
		if (!slots || trim.coefficient_scans != count ||
		    trim.exact_geometry_proofs > 1 ||
		    trim.coefficient_peak_slots != *slots ||
		    trim.transition_index_bytes != count ||
		    !apply_general_delta(expected.work, plan.work())) {
			return std::nullopt;
		}
		auto const active_bytes = checked_multiply(
				fingerprint.working_active_span(), sizeof(ComplexRectangle<Real>));
		auto const logical = preparation_logical_peak_bytes<Real>(
				fingerprint.support().source_basis(), count,
				fingerprint.working_active_span(),
				GeneralPreparationScope::ConversionAndTrim);
		if (!active_bytes || !logical) {
			return std::nullopt;
		}
		expected.stage = GeneralStage::PreparedOnly;
		expected.memory.logical_workspace_peak_bytes = *logical;
		expected.memory.prepared_coefficient_bytes =
				fingerprint.prepared_coefficient_peak_bytes();
		expected.memory.transition_index_bytes = count;
		expected.working_storage_bytes = *active_bytes;
		expected.historical_peak_bytes = *logical;
		return expected;
	}

	if ((action == GeneralAction::InitialBuild &&
	     plan.kind() != GeneralPlanKind::InitialBuild) ||
	    (action == GeneralAction::DirectBatch &&
	     plan.kind() != GeneralPlanKind::DirectBatch) ||
	    !plan.cover()) {
		return std::nullopt;
	}
	auto const& projection = *plan.cover();
	auto const canonical = canonical_cover_delta(action, fingerprint, projection);
	if (!canonical || !same_general_delta(plan.work(), *canonical) ||
	    !apply_general_delta(expected.work, plan.work())) {
		return std::nullopt;
	}
	if (action == GeneralAction::InitialBuild) {
		if (projection.initial_grid_size == 0 ||
		    !std::has_single_bit(projection.initial_grid_size) ||
		    projection.final_grid_size != projection.initial_grid_size ||
		    projection.largest_grid_size != projection.initial_grid_size ||
		    projection.current_live_arcs != projection.initial_grid_size ||
		    projection.peak_live_arcs != projection.current_live_arcs ||
		    plan.work().arc_refinements != 0) {
			return std::nullopt;
		}
	} else {
		if (plan.work().arc_refinements != 1 ||
		    projection.initial_grid_size != retained.work.initial_grid_size ||
		    projection.final_grid_size != retained.work.final_grid_size ||
		    projection.largest_grid_size != retained.work.largest_grid_size) {
			return std::nullopt;
		}
		auto const committed = checked_add(retained.current_live_arcs, 1);
		auto const staged = checked_add(retained.current_live_arcs, 2);
		if (!committed || !staged || projection.current_live_arcs != *committed ||
		    projection.peak_live_arcs !=
		        std::max(retained.work.peak_live_arcs, *staged) ||
		    projection.arc_pool_capacity < *committed ||
		    projection.heap_capacity < *committed) {
			return std::nullopt;
		}
	}
	if (projection.arc_pool_capacity < projection.current_live_arcs ||
	    projection.heap_capacity < projection.current_live_arcs ||
	    projection.transition_index_bytes < count) {
		return std::nullopt;
	}
	apply_cover_projection(expected, projection);
	return expected;
}

}  // namespace implementation

[[nodiscard]] constexpr auto working_taylor_origin_work(int first_exponent)
		-> std::optional<std::size_t> {
	return implementation::working_taylor_origin_work(first_exponent);
}

[[nodiscard]] constexpr auto valid_general_transition_shape(
		GeneralAction action,
		GeneralLedgerSnapshot const& retained,
		std::optional<GeneralLedgerSnapshot> const& prospective,
		std::optional<GeneralLedgerSnapshot> const& committed,
		std::optional<GeneralResourceSnapshot> const& rejected_resource) -> bool {
	if (!valid_general_snapshot(retained) ||
	    prospective.has_value() == committed.has_value() ||
	    prospective.has_value() != rejected_resource.has_value() ||
	    (prospective && !valid_general_snapshot(*prospective)) ||
	    (committed && !valid_general_snapshot(*committed))) {
		return false;
	}
	auto const next_stage = prospective ? prospective->stage : committed->stage;
	auto const stages_valid = [&] {
		switch (action) {
			case GeneralAction::NativeCompletion:
				return retained.stage == GeneralStage::NativeBaseline &&
				       next_stage == GeneralStage::NativeBaseline && committed &&
				       !prospective;
			case GeneralAction::PrepareWorking:
				return (retained.stage == GeneralStage::NativeBaseline &&
				        next_stage == GeneralStage::ConversionReady) ||
				       (retained.stage == GeneralStage::ConversionReady &&
				        next_stage == GeneralStage::PreparedOnly);
			case GeneralAction::InitialBuild:
				return retained.stage == GeneralStage::PreparedOnly &&
				       next_stage == GeneralStage::LiveCover;
			case GeneralAction::DirectBatch:
				return retained.stage == GeneralStage::LiveCover &&
				       next_stage == GeneralStage::LiveCover;
		}
		return false;
	}();
	if (!stages_valid || !rejected_resource) {
		return stages_valid;
	}
	switch (action) {
		case GeneralAction::NativeCompletion:
			return false;
		case GeneralAction::PrepareWorking:
			return rejected_resource->kind ==
			           SupNormResourceKind::WorkspacePeakBytes ||
			       rejected_resource->kind == SupNormResourceKind::AdaptiveWork;
		case GeneralAction::InitialBuild:
			return rejected_resource->kind != SupNormResourceKind::RefinementCount;
		case GeneralAction::DirectBatch:
			return rejected_resource->kind != SupNormResourceKind::GridSize;
	}
	return false;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto valid_general_transition_provenance(
		GeneralAction action,
		GeneralFingerprint<Real> const& fingerprint,
		GeneralLedgerSnapshot const& retained,
		std::optional<GeneralLedgerSnapshot> const& prospective,
		std::optional<GeneralLedgerSnapshot> const& committed) -> bool {
	auto const& support = fingerprint.support();
	auto const final_working = support.source_basis() == Basis::Laurent
	                               ? Basis::Laurent
	                               : Basis::Monomial;
	if (action == GeneralAction::NativeCompletion) {
		auto const& source = support.source_nonzero_support();
		auto const& retained_support = support.retained_nonzero_support();
		return !fingerprint.tail().applied() && !prospective && committed &&
		       retained.stage == GeneralStage::NativeBaseline &&
		       fingerprint.preparation_scope() ==
		           GeneralPreparationScope::NativeOnly &&
		       support.working_basis() == support.source_basis() &&
		       !support.converted_nonzero_support() &&
		       source.has_value() == retained_support.has_value() &&
		       (!source ||
		        implementation::same_support_item(*source, *retained_support));
	}
	if (!fingerprint.tail().applied()) {
		if (action != GeneralAction::PrepareWorking || !prospective || committed) {
			return false;
		}
		if (retained.stage == GeneralStage::NativeBaseline) {
			return fingerprint.preparation_scope() ==
			           GeneralPreparationScope::ConversionOnly &&
			       fingerprint.working_active_span() ==
			           fingerprint.source_coefficient_capacity() &&
			       support.working_basis() == support.source_basis() &&
			       !support.converted_nonzero_support();
		}
		return retained.stage == GeneralStage::ConversionReady &&
		       fingerprint.preparation_scope() ==
		           GeneralPreparationScope::ConversionAndTrim;
	}
	return support.working_basis() == final_working &&
	       (!support.source_nonzero_support() ||
	        support.converted_nonzero_support());
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto valid_general_preparation_transition(
		GeneralAction action,
		GeneralFingerprint<Real> const& fingerprint,
		GeneralActionPlan const& plan,
		GeneralLedgerSnapshot const& retained,
		std::optional<GeneralLedgerSnapshot> const& prospective,
		std::optional<GeneralLedgerSnapshot> const& committed) -> bool {
	if (action == GeneralAction::NativeCompletion) {
		auto const expected = implementation::expected_general_transition(
				action, fingerprint, plan, retained);
		return !prospective && committed && expected &&
		       same_general_ledger(*committed, *expected);
	}
	if (action != GeneralAction::PrepareWorking) {
		return fingerprint.preparation_scope() ==
		       GeneralPreparationScope::ConversionAndTrim;
	}
	auto const* next = prospective ? &*prospective
	                   : committed ? &*committed
	                               : nullptr;
	auto const expected = implementation::expected_general_transition(
			action, fingerprint, plan, retained);
	return next && expected && same_general_ledger(*next, *expected);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto valid_general_transition(
		GeneralAction action,
		GeneralFingerprint<Real> const& fingerprint,
		GeneralActionPlan const& plan,
		GeneralLedgerSnapshot const& retained,
		std::optional<GeneralLedgerSnapshot> const& prospective,
		std::optional<GeneralLedgerSnapshot> const& committed,
		std::optional<GeneralResourceSnapshot> const& rejected_resource) -> bool {
	if (!valid_general_transition_shape(action, retained, prospective, committed,
	                                    rejected_resource) ||
	    !valid_general_snapshot(retained, fingerprint) ||
	    (prospective && !valid_general_snapshot(*prospective, fingerprint)) ||
	    (committed && !valid_general_snapshot(*committed, fingerprint)) ||
	    !valid_general_transition_provenance(action, fingerprint, retained,
	                                         prospective, committed) ||
	    !valid_general_preparation_transition(action, fingerprint, plan, retained,
	                                          prospective, committed)) {
		return false;
	}
	if (action == GeneralAction::PrepareWorking) {
		return true;
	}
	auto const* next = prospective ? &*prospective : &*committed;
	auto const expected = implementation::expected_general_transition(
			action, fingerprint, plan, retained);
	return expected && same_general_ledger(*next, *expected);
}

namespace implementation {

[[nodiscard]] constexpr auto exact_requirement(std::size_t value)
		-> GeneralResourceRequirement {
	return {value, value};
}

[[nodiscard]] constexpr auto requirement_for(
		GeneralResourceSnapshot const& resource,
		SupNormResourceKind kind)
		-> std::optional<GeneralResourceRequirement> const* {
	switch (kind) {
		case SupNormResourceKind::WorkspacePeakBytes:
			return &resource.workspace_peak_bytes;
		case SupNormResourceKind::LiveArcs:
			return &resource.live_arcs;
		case SupNormResourceKind::GridSize:
			return &resource.grid_size;
		case SupNormResourceKind::RefinementCount:
			return &resource.refinement_count;
		case SupNormResourceKind::AdaptiveWork:
			return &resource.adaptive_work;
	}
	return nullptr;
}

[[nodiscard]] constexpr auto resource_value(
		GeneralLedgerSnapshot const& snapshot,
		SupNormResourceKind kind) -> std::size_t {
	switch (kind) {
		case SupNormResourceKind::WorkspacePeakBytes:
			return snapshot.historical_peak_bytes;
		case SupNormResourceKind::LiveArcs:
			return snapshot.current_live_arcs;
		case SupNormResourceKind::GridSize:
			return snapshot.work.final_grid_size;
		case SupNormResourceKind::RefinementCount:
			return snapshot.work.arc_refinements;
		case SupNormResourceKind::AdaptiveWork:
			return snapshot.work.adaptive_work_units;
	}
	return {};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto resource_cap(SupNormConfig<Real> const& config,
                                          SupNormResourceKind kind)
		-> std::size_t {
	switch (kind) {
		case SupNormResourceKind::WorkspacePeakBytes:
			return config.maximum_workspace_bytes();
		case SupNormResourceKind::LiveArcs:
			return config.maximum_arc_count();
		case SupNormResourceKind::GridSize:
			return config.maximum_grid_size();
		case SupNormResourceKind::RefinementCount:
			return config.maximum_refinements();
		case SupNormResourceKind::AdaptiveWork:
			return config.maximum_adaptive_work();
	}
	return {};
}

[[nodiscard]] constexpr auto canonical_resource_requirements(
		GeneralAction action,
		GeneralLedgerSnapshot const& retained,
		GeneralLedgerSnapshot const& prospective)
		-> std::optional<std::array<std::optional<GeneralResourceRequirement>, 5>> {
	if (action == GeneralAction::NativeCompletion) {
		return std::nullopt;
	}
	auto requirements =
			std::array<std::optional<GeneralResourceRequirement>, 5>{};
	requirements[0] = exact_requirement(prospective.historical_peak_bytes);
	if (action == GeneralAction::InitialBuild) {
		requirements[1] = exact_requirement(prospective.current_live_arcs);
		requirements[2] = exact_requirement(prospective.work.final_grid_size);
	} else if (action == GeneralAction::DirectBatch) {
		if (prospective.current_live_arcs <= retained.current_live_arcs) {
			return std::nullopt;
		}
		auto const growth =
				prospective.current_live_arcs - retained.current_live_arcs;
		auto const staged_growth = checked_multiply(growth, std::size_t{2});
		auto const staged =
				staged_growth ? checked_add(retained.current_live_arcs, *staged_growth)
											: std::nullopt;
		if (!staged || prospective.work.peak_live_arcs < *staged) {
			return std::nullopt;
		}
		requirements[1] = exact_requirement(*staged);
		requirements[3] = exact_requirement(prospective.work.arc_refinements);
	}
	requirements[4] = exact_requirement(prospective.work.adaptive_work_units);
	return requirements;
}

[[nodiscard]] constexpr auto requirement_at(
		GeneralResourceSnapshot const& resource,
		std::size_t index) -> std::optional<GeneralResourceRequirement> const& {
	switch (index) {
		case 0:
			return resource.workspace_peak_bytes;
		case 1:
			return resource.live_arcs;
		case 2:
			return resource.grid_size;
		case 3:
			return resource.refinement_count;
		default:
			return resource.adaptive_work;
	}
}

[[nodiscard]] constexpr auto resource_index(SupNormResourceKind kind)
		-> std::size_t {
	switch (kind) {
		case SupNormResourceKind::WorkspacePeakBytes:
			return 0;
		case SupNormResourceKind::LiveArcs:
			return 1;
		case SupNormResourceKind::GridSize:
			return 2;
		case SupNormResourceKind::RefinementCount:
			return 3;
		case SupNormResourceKind::AdaptiveWork:
			return 4;
	}
	return 5;
}

}  // namespace implementation

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto valid_general_resource_transition(
		GeneralAction action,
		GeneralLedgerSnapshot const& retained,
		GeneralLedgerSnapshot const& prospective,
		GeneralResourceSnapshot const& resource,
		SupNormConfig<Real> const& config) -> bool {
	if (!valid_general_snapshot(retained) ||
	    !valid_general_snapshot(prospective) ||
	    !general_snapshot_within_caps(retained, config)) {
		return false;
	}
	auto const canonical = implementation::canonical_resource_requirements(
			action, retained, prospective);
	if (!canonical) {
		return false;
	}
	for (auto index = std::size_t{}; index < canonical->size(); ++index) {
		if (implementation::requirement_at(resource, index) !=
		    (*canonical)[index]) {
			return false;
		}
	}
	auto const selected_index = implementation::resource_index(resource.kind);
	if (selected_index >= canonical->size() || !(*canonical)[selected_index]) {
		return false;
	}
	auto const& selected = *(*canonical)[selected_index];
	if (resource.current !=
	        implementation::resource_value(retained, resource.kind) ||
	    resource.required_next_lower_bound != selected.lower_bound ||
	    resource.required_next_upper_bound != selected.upper_bound ||
	    selected.lower_bound <=
	        implementation::resource_cap(config, resource.kind)) {
		return false;
	}
	for (auto index = std::size_t{}; index < selected_index; ++index) {
		if (!(*canonical)[index]) {
			continue;
		}
		auto const prior_kind = index == 0 ? SupNormResourceKind::WorkspacePeakBytes
		                        : index == 1 ? SupNormResourceKind::LiveArcs
		                        : index == 2 ? SupNormResourceKind::GridSize
		                        : index == 3 ? SupNormResourceKind::RefinementCount
		                                     : SupNormResourceKind::AdaptiveWork;
		if (!(*canonical)[index]->upper_bound ||
		    *(*canonical)[index]->upper_bound >
		        implementation::resource_cap(config, prior_kind)) {
			return false;
		}
	}
	return true;
}

[[nodiscard]] constexpr auto valid_general_report_snapshot(
		GeneralLedgerSnapshot const& report_base,
		GeneralLedgerSnapshot const& reported) -> bool {
	if (report_base.work.total_work_units >
	        std::numeric_limits<std::size_t>::max() - 3 ||
	    report_base.work.interval_operations >
	        std::numeric_limits<std::size_t>::max() - 3) {
		return false;
	}
	auto expected = report_base;
	expected.work.total_work_units += 3;
	expected.work.interval_operations += 3;
	return same_general_ledger(expected, reported);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
class GeneralEvidenceCertificate {
 public:
	GeneralEvidenceCertificate() = delete;

	[[nodiscard]] constexpr auto action() const noexcept -> GeneralAction {
		return action_;
	}
	[[nodiscard]] constexpr auto fingerprint() const noexcept
			-> GeneralFingerprint<Real> const& {
		return fingerprint_;
	}
	[[nodiscard]] constexpr auto action_plan() const noexcept
			-> GeneralActionPlan const& {
		return action_plan_;
	}
	[[nodiscard]] constexpr auto snapshot() const noexcept
			-> GeneralLedgerSnapshot const& {
		return snapshot_;
	}
	[[nodiscard]] constexpr auto retained_snapshot() const noexcept
			-> GeneralLedgerSnapshot const& {
		return retained_snapshot_;
	}
	[[nodiscard]] constexpr auto prospective_snapshot() const noexcept
			-> std::optional<GeneralLedgerSnapshot> const& {
		return prospective_snapshot_;
	}
	[[nodiscard]] constexpr auto committed_snapshot() const noexcept
			-> std::optional<GeneralLedgerSnapshot> const& {
		return committed_snapshot_;
	}
	[[nodiscard]] constexpr auto report_base_snapshot() const noexcept
			-> GeneralLedgerSnapshot const& {
		return report_base_snapshot_;
	}
	[[nodiscard]] constexpr auto rejected_resource() const noexcept
			-> std::optional<GeneralResourceSnapshot> const& {
		return rejected_resource_;
	}
	[[nodiscard]] constexpr auto report_seal() const noexcept
			-> std::optional<GeneralReportSeal<Real>> const& {
		return report_seal_;
	}
	[[nodiscard]] constexpr auto finalized() const noexcept -> bool {
		return report_seal_.has_value();
	}

 private:
	[[nodiscard]] static constexpr auto make_transition(
			GeneralAction action,
			GeneralFingerprint<Real> fingerprint,
			GeneralActionPlan action_plan,
			GeneralLedgerSnapshot retained,
			std::optional<GeneralLedgerSnapshot> prospective,
			std::optional<GeneralLedgerSnapshot> committed,
			std::optional<GeneralResourceSnapshot> rejected_resource)
			-> std::expected<GeneralEvidenceCertificate, SupNormFailure> {
		if (!valid_general_fingerprint(fingerprint) ||
		    !valid_general_transition(action, fingerprint, action_plan, retained,
		                              prospective, committed, rejected_resource) ||
		    !general_snapshot_within_caps(retained, fingerprint.config()) ||
		    (committed &&
		     !general_snapshot_within_caps(*committed, fingerprint.config())) ||
		    (prospective && (!rejected_resource ||
		                     !valid_general_resource_transition(
														 action, retained, *prospective, *rejected_resource,
														 fingerprint.config())))) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto const report_base = committed ? *committed : retained;
		return GeneralEvidenceCertificate{
				action,      std::move(fingerprint),      std::move(action_plan),
				retained,    std::move(prospective),      std::move(committed),
				report_base, std::move(rejected_resource)};
	}

	[[nodiscard]] static constexpr auto native_completion(
			GeneralFingerprint<Real> fingerprint,
			GeneralLedgerSnapshot retained)
			-> std::expected<GeneralEvidenceCertificate, SupNormFailure> {
		return make_transition(GeneralAction::NativeCompletion,
		                       std::move(fingerprint),
		                       GeneralActionPlan::native_completion(), retained,
		                       std::nullopt, retained, std::nullopt);
	}

	[[nodiscard]] static constexpr auto prepared_working(
			GeneralFingerprint<Real> fingerprint,
			GeneralActionPlan action_plan,
			GeneralLedgerSnapshot retained,
			GeneralLedgerSnapshot committed)
			-> std::expected<GeneralEvidenceCertificate, SupNormFailure> {
		return make_transition(GeneralAction::PrepareWorking,
		                       std::move(fingerprint), std::move(action_plan),
		                       retained, std::nullopt, committed, std::nullopt);
	}

	[[nodiscard]] static constexpr auto rejected_preparation(
			GeneralFingerprint<Real> fingerprint,
			GeneralActionPlan action_plan,
			GeneralLedgerSnapshot retained,
			GeneralLedgerSnapshot prospective,
			GeneralResourceSnapshot rejected_resource)
			-> std::expected<GeneralEvidenceCertificate, SupNormFailure> {
		return make_transition(GeneralAction::PrepareWorking,
		                       std::move(fingerprint), std::move(action_plan),
		                       retained, prospective, std::nullopt,
		                       std::move(rejected_resource));
	}

	[[nodiscard]] static constexpr auto committed_initial_build(
			GeneralFingerprint<Real> fingerprint,
			GeneralActionPlan action_plan,
			GeneralLedgerSnapshot retained,
			GeneralLedgerSnapshot committed)
			-> std::expected<GeneralEvidenceCertificate, SupNormFailure> {
		return make_transition(GeneralAction::InitialBuild, std::move(fingerprint),
		                       std::move(action_plan), retained, std::nullopt,
		                       committed, std::nullopt);
	}

	[[nodiscard]] static constexpr auto rejected_initial_build(
			GeneralFingerprint<Real> fingerprint,
			GeneralActionPlan action_plan,
			GeneralLedgerSnapshot retained,
			GeneralLedgerSnapshot prospective,
			GeneralResourceSnapshot rejected_resource)
			-> std::expected<GeneralEvidenceCertificate, SupNormFailure> {
		return make_transition(GeneralAction::InitialBuild, std::move(fingerprint),
		                       std::move(action_plan), retained, prospective,
		                       std::nullopt, std::move(rejected_resource));
	}

	[[nodiscard]] static constexpr auto committed_direct_batch(
			GeneralFingerprint<Real> fingerprint,
			GeneralActionPlan action_plan,
			GeneralLedgerSnapshot retained,
			GeneralLedgerSnapshot committed)
			-> std::expected<GeneralEvidenceCertificate, SupNormFailure> {
		return make_transition(GeneralAction::DirectBatch, std::move(fingerprint),
		                       std::move(action_plan), retained, std::nullopt,
		                       committed, std::nullopt);
	}

	[[nodiscard]] static constexpr auto rejected_direct_batch(
			GeneralFingerprint<Real> fingerprint,
			GeneralActionPlan action_plan,
			GeneralLedgerSnapshot retained,
			GeneralLedgerSnapshot prospective,
			GeneralResourceSnapshot rejected_resource)
			-> std::expected<GeneralEvidenceCertificate, SupNormFailure> {
		return make_transition(GeneralAction::DirectBatch, std::move(fingerprint),
		                       std::move(action_plan), retained, prospective,
		                       std::nullopt, std::move(rejected_resource));
	}

	[[nodiscard]] constexpr auto finalized_for_report(
			GeneralLedgerSnapshot reported,
			GeneralReportSeal<Real> report_seal) const
			-> std::expected<GeneralEvidenceCertificate, SupNormFailure> {
		if (finalized() ||
		    (action_ == GeneralAction::PrepareWorking && committed_snapshot_ &&
		     fingerprint_.preparation_scope() ==
		         GeneralPreparationScope::ConversionOnly)) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto const report = report_seal.view();
		if (action_ == GeneralAction::NativeCompletion &&
		    (report.rigor != SupNormRigor::OutwardRounded ||
		     report.termination != SupNormTermination::CertifiedTolerance ||
		     !report.witness ||
		     report.witness->kind() != SupNormWitnessKind::CenterPoint ||
		     !report.gap_certificate || !report.gap_certificate->certified() ||
		     rejected_resource_)) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		if (report_base_snapshot_.work.total_work_units >
		        std::numeric_limits<std::size_t>::max() - 3 ||
		    report_base_snapshot_.work.interval_operations >
		        std::numeric_limits<std::size_t>::max() - 3) {
			return std::unexpected(SupNormFailure::AccountingOverflow);
		}
		if (!valid_general_report_snapshot(report_base_snapshot_, reported) ||
		    !valid_general_snapshot(reported, fingerprint_) ||
		    !general_snapshot_within_caps(reported, fingerprint_.config())) {
			return std::unexpected(SupNormFailure::InvalidEnclosure);
		}
		auto result = *this;
		result.snapshot_ = reported;
		result.report_seal_ = std::move(report_seal);
		return result;
	}

	constexpr GeneralEvidenceCertificate(
			GeneralAction action,
			GeneralFingerprint<Real> fingerprint,
			GeneralActionPlan action_plan,
			GeneralLedgerSnapshot retained,
			std::optional<GeneralLedgerSnapshot> prospective,
			std::optional<GeneralLedgerSnapshot> committed,
			GeneralLedgerSnapshot report_base,
			std::optional<GeneralResourceSnapshot> rejected_resource)
			: action_{action},
				fingerprint_{std::move(fingerprint)},
				action_plan_{std::move(action_plan)},
				snapshot_{report_base},
				retained_snapshot_{retained},
				prospective_snapshot_{std::move(prospective)},
				committed_snapshot_{std::move(committed)},
				report_base_snapshot_{report_base},
				rejected_resource_{std::move(rejected_resource)} {}

	GeneralAction action_{};
	GeneralFingerprint<Real> fingerprint_;
	GeneralActionPlan action_plan_;
	GeneralLedgerSnapshot snapshot_{};
	GeneralLedgerSnapshot retained_snapshot_{};
	std::optional<GeneralLedgerSnapshot> prospective_snapshot_;
	std::optional<GeneralLedgerSnapshot> committed_snapshot_;
	GeneralLedgerSnapshot report_base_snapshot_{};
	std::optional<GeneralResourceSnapshot> rejected_resource_;
	std::optional<GeneralReportSeal<Real>> report_seal_;

	friend class GeneralWorkingFactory<Real>;
	friend class GeneralCoverCommitter<Real>;
	friend class GeneralReportFinalizer<Real>;
	friend class GeneralEvidenceTestAccess<Real>;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto valid_general_certificate_transition(
		GeneralEvidenceCertificate<Real> const& certificate) -> bool {
	if (!valid_general_fingerprint(certificate.fingerprint()) ||
	    !valid_general_transition(
					certificate.action(), certificate.fingerprint(),
					certificate.action_plan(), certificate.retained_snapshot(),
					certificate.prospective_snapshot(), certificate.committed_snapshot(),
					certificate.rejected_resource()) ||
	    !general_snapshot_within_caps(certificate.retained_snapshot(),
	                                  certificate.fingerprint().config()) ||
	    (certificate.committed_snapshot() &&
	     !general_snapshot_within_caps(*certificate.committed_snapshot(),
	                                   certificate.fingerprint().config()))) {
		return false;
	}
	return certificate.prospective_snapshot()
	           ? certificate.rejected_resource() &&
	                 valid_general_resource_transition(
											 certificate.action(), certificate.retained_snapshot(),
											 *certificate.prospective_snapshot(),
											 *certificate.rejected_resource(),
											 certificate.fingerprint().config())
	           : !certificate.rejected_resource();
}

[[nodiscard]] constexpr auto same_general_work(
		SupNormWork const& candidate,
		SupNormWorkCounters const& sealed) noexcept -> bool {
	return candidate.total_work_units() == sealed.total_work_units &&
	       candidate.adaptive_work_units() == sealed.adaptive_work_units &&
	       candidate.coefficient_scans() == sealed.coefficient_scans &&
	       candidate.adaptive_coefficient_scans() ==
	           sealed.adaptive_coefficient_scans &&
	       candidate.native_recurrence_steps() ==
	           sealed.native_recurrence_steps &&
	       candidate.adaptive_native_recurrence_steps() ==
	           sealed.adaptive_native_recurrence_steps &&
	       candidate.point_evaluations() == sealed.point_evaluations &&
	       candidate.adaptive_point_evaluations() ==
	           sealed.adaptive_point_evaluations &&
	       candidate.interval_operations() == sealed.interval_operations &&
	       candidate.adaptive_interval_operations() ==
	           sealed.adaptive_interval_operations &&
	       candidate.exact_geometry_proofs() == sealed.exact_geometry_proofs &&
	       candidate.fft_twiddles() == sealed.fft_twiddles &&
	       candidate.fft_butterflies() == sealed.fft_butterflies &&
	       candidate.arcs_constructed() == sealed.arcs_constructed &&
	       candidate.arcs_evaluated() == sealed.arcs_evaluated &&
	       candidate.arc_refinements() == sealed.arc_refinements &&
	       candidate.uniform_rebuilds() == sealed.uniform_rebuilds &&
	       candidate.initial_grid_size() == sealed.initial_grid_size &&
	       candidate.final_grid_size() == sealed.final_grid_size &&
	       candidate.largest_grid_size() == sealed.largest_grid_size &&
	       candidate.current_live_arcs() == sealed.current_live_arcs &&
	       candidate.peak_live_arcs() == sealed.peak_live_arcs;
}

[[nodiscard]] constexpr auto same_general_memory(
		SupNormMemoryEvidence const& candidate,
		SupNormMemoryCounters const& sealed) noexcept -> bool {
	return candidate.source_coefficient_payload_bytes() ==
	           sealed.source_coefficient_payload_bytes &&
	       candidate.logical_workspace_peak_bytes() ==
	           sealed.logical_workspace_peak_bytes &&
	       candidate.prepared_coefficient_bytes() ==
	           sealed.prepared_coefficient_bytes &&
	       candidate.fft_buffer_bytes() == sealed.fft_buffer_bytes &&
	       candidate.fft_scratch_bytes() == sealed.fft_scratch_bytes &&
	       candidate.twiddle_table_bytes() == sealed.twiddle_table_bytes &&
	       candidate.arc_pool_bytes() == sealed.arc_pool_bytes &&
	       candidate.heap_id_bytes() == sealed.heap_id_bytes &&
	       candidate.pending_child_bytes() == sealed.pending_child_bytes &&
	       candidate.transition_index_bytes() == sealed.transition_index_bytes;
}

[[nodiscard]] constexpr auto same_general_resource(
		SupNormResourceEvidence const& candidate,
		GeneralResourceSnapshot const& sealed) noexcept -> bool {
	return snapshot_general_resource(candidate) == sealed;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
struct GeneralReplayView {
	std::complex<Real> center;
	Real radius;
	GeneralReportView<Real> report;
	std::optional<SupNormAnalyticMethod> analytic_method;
	SupNormConfig<Real> const& config;
	SupNormSupportEvidence<Real> const& support;
	SupNormTailEvidence<Real> const& tail;
	SupNormWork const& work;
	SupNormMemoryEvidence const& memory;
	std::size_t source_coefficient_capacity;
	std::size_t working_coefficient_capacity;
	std::size_t working_active_span;
	GeneralPreparationScope preparation_scope;
	std::size_t source_coefficient_payload_bytes;
	std::size_t working_coefficient_payload_bytes;
	std::size_t prepared_coefficient_peak_bytes;
	SupNormResourceEvidence const* resource_evidence{};
};

[[nodiscard]] constexpr auto general_resource_termination(
		SupNormResourceKind kind) noexcept -> SupNormTermination {
	switch (kind) {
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
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto valid_general_report_semantics(
		GeneralEvidenceCertificate<Real> const& certificate,
		GeneralReplayView<Real> const& candidate) -> bool {
	if (candidate.analytic_method ||
	    candidate.report.rigor != SupNormRigor::OutwardRounded ||
	    !std::isfinite(candidate.report.lower_bound) ||
	    !std::isfinite(candidate.report.upper_bound) ||
	    candidate.report.lower_bound < Real{} ||
	    candidate.report.lower_bound > candidate.report.upper_bound ||
	    !candidate.report.witness || !candidate.report.gap_certificate) {
		return false;
	}
	auto const angle = candidate.report.witness->angle();
	if (angle &&
	    angle->lineage() >= certificate.snapshot().work.arcs_constructed) {
		return false;
	}
	if (certificate.action() == GeneralAction::NativeCompletion) {
		return !certificate.rejected_resource() && !angle &&
		       candidate.report.witness->kind() ==
		           SupNormWitnessKind::CenterPoint &&
		       candidate.report.termination ==
		           SupNormTermination::CertifiedTolerance &&
		       candidate.report.gap_certificate->certified();
	}
	if (certificate.rejected_resource()) {
		return candidate.report.termination ==
		       general_resource_termination(certificate.rejected_resource()->kind);
	}
	return candidate.report.termination ==
	           SupNormTermination::CertifiedTolerance ||
	       candidate.report.termination == SupNormTermination::PrecisionStall;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto same_general_fingerprint(
		GeneralFingerprint<Real> const& sealed,
		GeneralReplayView<Real> const& candidate) noexcept -> bool {
	return sealed.center() == candidate.center &&
	       sealed.radius() == candidate.radius &&
	       same_general_config(sealed.config(), candidate.config) &&
	       same_general_support(sealed.support(), candidate.support) &&
	       same_general_tail(sealed.tail(), candidate.tail) &&
	       sealed.source_coefficient_capacity() ==
	           candidate.source_coefficient_capacity &&
	       sealed.working_coefficient_capacity() ==
	           candidate.working_coefficient_capacity &&
	       sealed.working_active_span() == candidate.working_active_span &&
	       sealed.preparation_scope() == candidate.preparation_scope &&
	       sealed.source_coefficient_payload_bytes() ==
	           candidate.source_coefficient_payload_bytes &&
	       sealed.working_coefficient_payload_bytes() ==
	           candidate.working_coefficient_payload_bytes &&
	       sealed.prepared_coefficient_peak_bytes() ==
	           candidate.prepared_coefficient_peak_bytes;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto valid_general_evidence(
		GeneralEvidenceCertificate<Real> const& certificate,
		GeneralReplayView<Real> const& candidate) -> bool {
	if (!certificate.finalized() || !certificate.report_seal() ||
	    !valid_general_certificate_transition(certificate) ||
	    !same_general_report(*certificate.report_seal(), candidate.report) ||
	    !valid_general_report_semantics(certificate, candidate) ||
	    !same_general_fingerprint(certificate.fingerprint(), candidate) ||
	    !same_general_work(candidate.work, certificate.snapshot().work) ||
	    !same_general_memory(candidate.memory, certificate.snapshot().memory) ||
	    !valid_general_snapshot(certificate.snapshot(),
	                            certificate.fingerprint()) ||
	    !valid_general_report_snapshot(certificate.report_base_snapshot(),
	                                   certificate.snapshot()) ||
	    !general_snapshot_within_caps(certificate.snapshot(), candidate.config)) {
		return false;
	}
	auto const& expected_base = certificate.committed_snapshot()
	                                ? *certificate.committed_snapshot()
	                                : certificate.retained_snapshot();
	if (!same_general_ledger(certificate.report_base_snapshot(), expected_base)) {
		return false;
	}
	if (certificate.rejected_resource()) {
		return candidate.resource_evidence &&
		       same_general_resource(*candidate.resource_evidence,
		                             *certificate.rejected_resource());
	}
	return candidate.resource_evidence == nullptr;
}

}  // namespace qsp_tools::polynomial::detail::general_disc

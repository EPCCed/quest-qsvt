#pragma once

#include <optional>
#include <tuple>

#include "polynomial/disc_norm.hpp"

namespace qsp_tools::test::disc_norm_report {
namespace polynomial = qsp_tools::polynomial;

inline auto same_range(std::optional<polynomial::ExponentRange> const& left,
                       std::optional<polynomial::ExponentRange> const& right)
		-> bool {
	return left.has_value() == right.has_value() &&
	       (!left || (left->first_exponent() == right->first_exponent() &&
	                  left->last_exponent() == right->last_exponent()));
}

inline auto same_support(
		std::optional<polynomial::CoefficientSupport> const& left,
		std::optional<polynomial::CoefficientSupport> const& right) -> bool {
	return left.has_value() == right.has_value() &&
	       (!left || (left->first_exponent() == right->first_exponent() &&
	                  left->last_exponent() == right->last_exponent() &&
	                  left->nonzero_count() == right->nonzero_count()));
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
auto same_support_evidence(
		polynomial::SupNormSupportEvidence<Real> const& left,
		polynomial::SupNormSupportEvidence<Real> const& right) -> bool {
	auto const& lp = left.source_parameters();
	auto const& rp = right.source_parameters();
	return left.source_basis() == right.source_basis() &&
	       left.working_basis() == right.working_basis() &&
	       lp.hermite_convention() == rp.hermite_convention() &&
	       lp.laguerre_alpha() == rp.laguerre_alpha() &&
	       lp.jacobi_alpha() == rp.jacobi_alpha() &&
	       lp.jacobi_beta() == rp.jacobi_beta() &&
	       same_range(left.source_allocated_range(),
	                  right.source_allocated_range()) &&
	       same_support(left.source_nonzero_support(),
	                    right.source_nonzero_support()) &&
	       same_support(left.converted_nonzero_support(),
	                    right.converted_nonzero_support()) &&
	       same_support(left.retained_nonzero_support(),
	                    right.retained_nonzero_support());
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
auto same_tail(polynomial::SupNormTailEvidence<Real> const& left,
               polynomial::SupNormTailEvidence<Real> const& right) -> bool {
	return std::tuple{left.policy(),
	                  left.requested_threshold(),
	                  left.applied(),
	                  left.discarded_coefficient_count(),
	                  left.discarded_l1_upper_bound(),
	                  left.disc_weighted_upper_bound()} ==
	       std::tuple{right.policy(),
	                  right.requested_threshold(),
	                  right.applied(),
	                  right.discarded_coefficient_count(),
	                  right.discarded_l1_upper_bound(),
	                  right.disc_weighted_upper_bound()};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
auto same_witness(std::optional<polynomial::SupNormWitness<Real>> const& left,
                  std::optional<polynomial::SupNormWitness<Real>> const& right)
		-> bool {
	if (left.has_value() != right.has_value())
		return false;
	if (!left)
		return true;
	auto const left_angle = left->angle();
	auto const right_angle = right->angle();
	auto const same_angle =
			left_angle.has_value() == right_angle.has_value() &&
			(!left_angle ||
	     (std::tuple{left_angle->numerator(), left_angle->denominator_power(),
	                 left_angle->lineage()} ==
	      std::tuple{right_angle->numerator(), right_angle->denominator_power(),
	                 right_angle->lineage()}));
	auto const& lp = left->point();
	auto const& rp = right->point();
	return left->kind() == right->kind() && same_angle &&
	       lp.real().lower_unchecked() == rp.real().lower_unchecked() &&
	       lp.real().upper_unchecked() == rp.real().upper_unchecked() &&
	       lp.imaginary().lower_unchecked() == rp.imaginary().lower_unchecked() &&
	       lp.imaginary().upper_unchecked() == rp.imaginary().upper_unchecked() &&
	       left->display_point() == right->display_point() &&
	       left->magnitude_lower_bound() == right->magnitude_lower_bound();
}

inline auto same_work(polynomial::SupNormWork const& left,
                      polynomial::SupNormWork const& right) -> bool {
	return std::tuple{left.total_work_units(),
	                  left.adaptive_work_units(),
	                  left.coefficient_scans(),
	                  left.adaptive_coefficient_scans(),
	                  left.native_recurrence_steps(),
	                  left.adaptive_native_recurrence_steps(),
	                  left.point_evaluations(),
	                  left.adaptive_point_evaluations(),
	                  left.interval_operations(),
	                  left.adaptive_interval_operations(),
	                  left.exact_geometry_proofs(),
	                  left.fft_twiddles(),
	                  left.fft_butterflies(),
	                  left.arcs_constructed(),
	                  left.arcs_evaluated(),
	                  left.arc_refinements(),
	                  left.uniform_rebuilds(),
	                  left.initial_grid_size(),
	                  left.final_grid_size(),
	                  left.largest_grid_size(),
	                  left.current_live_arcs(),
	                  left.peak_live_arcs()} ==
	       std::tuple{right.total_work_units(),
	                  right.adaptive_work_units(),
	                  right.coefficient_scans(),
	                  right.adaptive_coefficient_scans(),
	                  right.native_recurrence_steps(),
	                  right.adaptive_native_recurrence_steps(),
	                  right.point_evaluations(),
	                  right.adaptive_point_evaluations(),
	                  right.interval_operations(),
	                  right.adaptive_interval_operations(),
	                  right.exact_geometry_proofs(),
	                  right.fft_twiddles(),
	                  right.fft_butterflies(),
	                  right.arcs_constructed(),
	                  right.arcs_evaluated(),
	                  right.arc_refinements(),
	                  right.uniform_rebuilds(),
	                  right.initial_grid_size(),
	                  right.final_grid_size(),
	                  right.largest_grid_size(),
	                  right.current_live_arcs(),
	                  right.peak_live_arcs()};
}

inline auto same_memory(polynomial::SupNormMemoryEvidence const& left,
                        polynomial::SupNormMemoryEvidence const& right)
		-> bool {
	return std::tuple{left.source_coefficient_payload_bytes(),
	                  left.logical_workspace_peak_bytes(),
	                  left.prepared_coefficient_bytes(),
	                  left.fft_buffer_bytes(),
	                  left.fft_scratch_bytes(),
	                  left.twiddle_table_bytes(),
	                  left.arc_pool_bytes(),
	                  left.heap_id_bytes(),
	                  left.pending_child_bytes(),
	                  left.transition_index_bytes()} ==
	       std::tuple{right.source_coefficient_payload_bytes(),
	                  right.logical_workspace_peak_bytes(),
	                  right.prepared_coefficient_bytes(),
	                  right.fft_buffer_bytes(),
	                  right.fft_scratch_bytes(),
	                  right.twiddle_table_bytes(),
	                  right.arc_pool_bytes(),
	                  right.heap_id_bytes(),
	                  right.pending_child_bytes(),
	                  right.transition_index_bytes()};
}

inline auto same_requirement(
		std::optional<polynomial::SupNormResourceRequirement> const& left,
		std::optional<polynomial::SupNormResourceRequirement> const& right)
		-> bool {
	return left.has_value() == right.has_value() &&
	       (!left || (left->lower_bound() == right->lower_bound() &&
	                  left->upper_bound() == right->upper_bound()));
}

inline auto same_resource(
		std::optional<polynomial::SupNormResourceEvidence> const& left,
		std::optional<polynomial::SupNormResourceEvidence> const& right) -> bool {
	return left.has_value() == right.has_value() &&
	       (!left ||
	        (left->kind() == right->kind() &&
	         left->current() == right->current() &&
	         left->required_next_lower_bound() ==
	             right->required_next_lower_bound() &&
	         left->required_next_upper_bound() ==
	             right->required_next_upper_bound() &&
	         same_requirement(left->workspace_peak_bytes_requirement(),
	                          right->workspace_peak_bytes_requirement()) &&
	         same_requirement(left->live_arcs_requirement(),
	                          right->live_arcs_requirement()) &&
	         same_requirement(left->grid_size_requirement(),
	                          right->grid_size_requirement()) &&
	         same_requirement(left->refinement_count_requirement(),
	                          right->refinement_count_requirement()) &&
	         same_requirement(left->adaptive_work_requirement(),
	                          right->adaptive_work_requirement())));
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
auto same_gap(
		std::optional<polynomial::SupNormGapCertificate<Real>> const& left,
		std::optional<polynomial::SupNormGapCertificate<Real>> const& right)
		-> bool {
	return left.has_value() == right.has_value() &&
	       (!left ||
	        (left->gap_upper_bound() == right->gap_upper_bound() &&
	         left->tolerance_lower_bound() == right->tolerance_lower_bound() &&
	         left->certified() == right->certified()));
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
auto same_config(polynomial::SupNormConfig<Real> const& left,
                 polynomial::SupNormConfig<Real> const& right) -> bool {
	return std::tuple{
						 left.absolute_tolerance(),    left.relative_tolerance(),
						 left.tail_policy(),           left.coefficient_threshold(),
						 left.minimum_grid_size(),     left.maximum_grid_size(),
						 left.maximum_arc_count(),     left.maximum_refinements(),
						 left.maximum_adaptive_work(), left.maximum_workspace_bytes()} ==
	       std::tuple{
						 right.absolute_tolerance(),    right.relative_tolerance(),
						 right.tail_policy(),           right.coefficient_threshold(),
						 right.minimum_grid_size(),     right.maximum_grid_size(),
						 right.maximum_arc_count(),     right.maximum_refinements(),
						 right.maximum_adaptive_work(), right.maximum_workspace_bytes()};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
auto same_report(polynomial::SupNormEnclosure<Real> const& left,
                 polynomial::SupNormEnclosure<Real> const& right) -> bool {
	return left.lower_bound() == right.lower_bound() &&
	       left.upper_bound() == right.upper_bound() &&
	       left.center() == right.center() && left.radius() == right.radius() &&
	       left.rigor() == right.rigor() &&
	       left.termination() == right.termination() &&
	       left.analytic_method() == right.analytic_method() &&
	       same_support_evidence(left.support(), right.support()) &&
	       same_tail(left.tail(), right.tail()) &&
	       same_witness(left.witness(), right.witness()) &&
	       same_work(left.work(), right.work()) &&
	       same_memory(left.memory(), right.memory()) &&
	       same_resource(left.resource_evidence(), right.resource_evidence()) &&
	       same_gap(left.gap_certificate(), right.gap_certificate()) &&
	       same_config(left.config(), right.config());
}
}  // namespace qsp_tools::test::disc_norm_report

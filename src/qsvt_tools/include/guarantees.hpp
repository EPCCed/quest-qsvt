#pragma once

#include <optional>
#include <string>
#include <vector>

namespace qsvt_tools::analysis {

/**
 * Recorded theorem premises, finite observations, assumptions, and provenance.
 *
 * Boolean fields state which named premises admission established. Optional
 * defects record observed finite calculations and do not by themselves prove
 * the corresponding theorem premise. `assumptions` identify facts supplied by
 * the caller or construction; `provenance` records how evidence was obtained.
 * Composition combines these fields explicitly rather than inferring missing
 * evidence.
 */
struct ValidationEvidence {
	bool normalization_semantics = false;
	bool absolute_block_error_semantics = false;
	bool finite_matrices = false;
	bool power_of_two_dimensions = false;
	bool unitary_controls = false;
	bool controls_disjoint = false;
	bool normalized_isometries = false;
	bool route_contract = false;
	bool postselection_layout = false;
	bool polynomial_has_required_parity = false;
	bool qsvt_bounded = false;
	bool reference_contractive = false;
	bool encoding_contractive = false;
	bool projected_unitary_subspaces = false;
	bool standard_route_and_extraction = false;
	bool degree_matches_phase_sequence = false;
	bool phase_response_linked = false;
	bool qsp_completion = false;
	bool finite_certificate_data = false;
	std::optional<double> observed_unitarity_defect{};
	std::optional<double> observed_isometry_defect{};
	std::optional<double> observed_oracle_hermiticity_defect{};
	std::optional<double> hermiticity_tolerance{};
	std::vector<std::string> assumptions{};
	std::vector<std::string> provenance{};
};

/**
 * Conditional block-encoding guarantee for a logical block approximating the
 * represented operator divided by `alpha`.
 *
 * `alpha` is finite and positive. `block_error` is the nonnegative absolute
 * projected-block error, not a relative percentage. `full_oracle_error`, when
 * present, is a separate full-unitary bound. The guarantee is meaningful only
 * under its validation premises, assumptions, and provenance; a default or
 * partially populated value is not automatically certified.
 */
struct BlockEncodingGuarantee {
	double alpha = 1.0;
	double block_error = 0.0;
	std::optional<double> full_oracle_error{};
	std::string provenance{};
	ValidationEvidence validation{};
};

}  // namespace qsvt_tools::analysis

#pragma once

#include <optional>
#include <string>
#include <vector>

namespace qsvt_tools::analysis {

/** Recorded theorem premises and observed numerical defects. */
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

/** Conditional (alpha, epsilon) block-encoding guarantee. */
struct BlockEncodingGuarantee {
	double alpha = 1.0;
	double block_error = 0.0;
	std::optional<double> full_oracle_error{};
	std::string provenance{};
	ValidationEvidence validation{};
};

}  // namespace qsvt_tools::analysis

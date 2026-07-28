#pragma once

#include <optional>
#include <string>
#include <vector>

namespace qsvt_tools::analysis {

/** Recorded theorem premises and observed numerical defects. */
struct ValidationEvidence {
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

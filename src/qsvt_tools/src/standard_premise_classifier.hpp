#pragma once

#include <error_analysis.hpp>

#include <vector>

namespace qsvt_tools::analysis::detail {

// Shared by the public estimator and source-private contract tests. This
// header is intentionally not installed or exposed by qsvt_analysis.
[[nodiscard]] auto missing_standard_premises(ValidationEvidence const& evidence)
		-> std::vector<StandardPremise>;

}  // namespace qsvt_tools::analysis::detail

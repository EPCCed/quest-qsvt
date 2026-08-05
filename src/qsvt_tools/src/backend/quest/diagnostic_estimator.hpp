#pragma once

#include <error_analysis.hpp>

#include <Eigen/Core>
#include <expected>
#include <functional>

namespace qsvt_tools::analysis::detail {

using ErrorAction =
		std::function<std::expected<Eigen::VectorXcd, GuaranteeError>(
				Eigen::VectorXcd const&)>;

struct OperatorErrorAction final {
	Eigen::Index input_dimension{};
	Eigen::Index output_dimension{};
	ErrorAction forward;
	ErrorAction adjoint;
};

// Matrix-free randomized estimator shared with source-private independent
// operator tests. This header is intentionally not installed.
[[nodiscard]] auto estimate_randomized_operator_error(
		OperatorErrorAction const& error,
		ErrorEstimationOptions const& options,
		TransformRoute route)
		-> std::expected<EmpiricalTransformEvidence, GuaranteeError>;

}  // namespace qsvt_tools::analysis::detail

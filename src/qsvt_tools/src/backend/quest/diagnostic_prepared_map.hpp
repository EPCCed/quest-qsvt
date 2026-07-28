#pragma once

#include <backend/quest_executor.hpp>
#include <error_analysis.hpp>
#include <gqsvt.hpp>

#include <cstdint>
#include <Eigen/Core>
#include <expected>

namespace qsvt_tools::analysis::detail {

enum class LogicalMapOrientation : std::uint8_t { Forward, Adjoint };

// Source-private direct action used to verify complete prepared stage order.
[[nodiscard]] auto apply_prepared_logical_map(
		GQSVTTransform const& transform,
		backend::quest::QuESTExecutor const& executor,
		Eigen::VectorXcd const& input,
		LogicalMapOrientation orientation)
		-> std::expected<Eigen::VectorXcd, GuaranteeError>;

}  // namespace qsvt_tools::analysis::detail

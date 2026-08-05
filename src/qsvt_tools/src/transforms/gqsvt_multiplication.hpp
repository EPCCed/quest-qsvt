#pragma once

#include <gqsvt.hpp>

#include <expected>

namespace qsvt_tools::detail {

[[nodiscard]] auto build_multiplication_gqsvt_transform(
		encoding::ProjectedUnitaryEncodingCircuit const&,
		GQSVTControls const&,
		GQSVTPostselection) -> std::expected<GQSVTTransform, TransformBuildError>;

}  // namespace qsvt_tools::detail

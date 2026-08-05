#pragma once

#include <gqsvt.hpp>

#include <expected>

namespace qsvt_tools::detail {

[[nodiscard]] auto build_hermitianized_gqsvt_transform(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		GQSVTControls const& controls,
		GQSVTPostselection postselection)
		-> std::expected<GQSVTTransform, TransformBuildError>;

}  // namespace qsvt_tools::detail

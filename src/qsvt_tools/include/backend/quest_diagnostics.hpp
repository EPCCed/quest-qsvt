#pragma once

#include <backend/quest_executor.hpp>
#include <error_analysis.hpp>
#include <gqsvt.hpp>
#include <standard_qsvt.hpp>

#include <expected>

namespace qsvt_tools::analysis {

[[nodiscard]] auto estimate_empirical_transform(
		QSVTTransform const& transform,
		backend::quest::QuESTExecutor const& executor,
		TransformReference const& reference,
		ErrorEstimationOptions const& options)
		-> std::expected<EmpiricalTransformEvidence, GuaranteeError>;

[[nodiscard]] auto estimate_empirical_transform(
		GQSVTTransform const& transform,
		backend::quest::QuESTExecutor const& executor,
		TransformReference const& reference,
		ErrorEstimationOptions const& options)
		-> std::expected<EmpiricalTransformEvidence, GuaranteeError>;

}  // namespace qsvt_tools::analysis

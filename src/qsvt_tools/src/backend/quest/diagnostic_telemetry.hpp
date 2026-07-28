#pragma once

#include <backend/quest_diagnostics.hpp>

#include <cstddef>

namespace qsvt_tools::analysis::detail {

enum class DiagnosticFailurePoint {
	None,
	Preparation,
	BridgePreparation,
	MainForward,
	BridgeForward,
	ContinuationForward,
	ContinuationAdjoint,
	BridgeAdjoint,
	MainAdjoint,
	ReferenceForward,
	ReferenceAdjoint,
};

struct DiagnosticTelemetry final {
	std::size_t maps_created{};
	std::size_t maps_destroyed{};
	std::size_t programs_prepared{};
	std::size_t bridges_prepared{};
	std::size_t quregs_created{};
	std::size_t quregs_destroyed{};
	std::size_t forward_applications{};
	std::size_t adjoint_applications{};
	std::size_t main_forward_executions{};
	std::size_t continuation_forward_executions{};
	std::size_t continuation_adjoint_executions{};
	std::size_t main_adjoint_executions{};
	std::size_t bridge_forward_executions{};
	std::size_t bridge_adjoint_executions{};
};

[[nodiscard]] auto estimate_empirical_transform_observed(
		GQSVTTransform const& transform,
		backend::quest::QuESTExecutor const& executor,
		TransformReference const& reference,
		ErrorEstimationOptions const& options,
		DiagnosticTelemetry& telemetry,
		DiagnosticFailurePoint failure = DiagnosticFailurePoint::None)
		-> std::expected<EmpiricalTransformEvidence, GuaranteeError>;

}  // namespace qsvt_tools::analysis::detail

#pragma once

#include <encoding/projected_unitary_encoding.hpp>

#include <cstdint>
#include <expected>
#include <memory>
#include <utility>
#include <vector>

namespace qsvt_tools::encoding::detail {

class ProjectedEncodingFactoryAccess final {
 public:
	[[nodiscard]] static auto layout(circuit::Controls controls,
	                                 std::vector<circuit::Qubit> query,
	                                 circuit::IsometryHandle isometry,
	                                 circuit::ProjectorHandle projector)
			-> std::shared_ptr<LogicalSubspaceLayout const> {
		return std::shared_ptr<LogicalSubspaceLayout const>(
				new LogicalSubspaceLayout{std::move(controls), std::move(query),
		                              std::move(isometry), std::move(projector)});
	}

	[[nodiscard]] static auto subspace(
			std::shared_ptr<LogicalSubspaceLayout const> layout,
			circuit::ProjectorHandle projector) -> ProjectedSubspace {
		return ProjectedSubspace{std::move(layout), std::move(projector)};
	}

	[[nodiscard]] static auto encoding(
			circuit::UnitaryCircuit unitary,
			ProjectedSubspace left,
			ProjectedSubspace right,
			double alpha,
			std::uint32_t num_qubits,
			bool is_projected_hermitian,
			double observed_oracle_hermiticity_defect,
			double hermiticity_tolerance,
			std::shared_ptr<analysis::BlockEncodingGuarantee const> source_guarantee)
			-> ProjectedUnitaryEncodingCircuit {
		return ProjectedUnitaryEncodingCircuit{std::move(unitary),
		                                       std::move(left),
		                                       std::move(right),
		                                       alpha,
		                                       num_qubits,
		                                       is_projected_hermitian,
		                                       observed_oracle_hermiticity_defect,
		                                       hermiticity_tolerance,
		                                       std::move(source_guarantee)};
	}

	[[nodiscard]] static auto with_source_guarantee(
			ProjectedUnitaryEncodingCircuit const& admitted,
			std::shared_ptr<analysis::BlockEncodingGuarantee const> source_guarantee)
			-> ProjectedUnitaryEncodingCircuit {
		return ProjectedUnitaryEncodingCircuit{
				admitted.unitary_,
				admitted.left_,
				admitted.right_,
				admitted.alpha_,
				admitted.num_qubits_,
				admitted.projected_hermitian_,
				admitted.observed_oracle_hermiticity_defect_,
				admitted.hermiticity_tolerance_,
				std::move(source_guarantee)};
	}
};

/** Replace only certificate metadata on an already admitted encoding. */
[[nodiscard]] auto replace_source_guarantee(
		ProjectedUnitaryEncodingCircuit const& admitted,
		analysis::BlockEncodingGuarantee source_guarantee)
		-> std::expected<ProjectedUnitaryEncodingCircuit, TransformBuildError>;

}  // namespace qsvt_tools::encoding::detail

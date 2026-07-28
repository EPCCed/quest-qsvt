#pragma once

#include <encoding/projected_unitary_encoding.hpp>

#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace qsvt_tools::encoding::detail {

class ProjectedEncodingFactoryAccess final {
 public:
	[[nodiscard]] static auto layout(circuit::Controls controls,
	                                 std::vector<circuit::Qubit> query,
	                                 circuit::IsometryHandle isometry)
			-> std::shared_ptr<LogicalSubspaceLayout const> {
		return std::shared_ptr<LogicalSubspaceLayout const>(
				new LogicalSubspaceLayout{std::move(controls), std::move(query),
		                              std::move(isometry)});
	}

	[[nodiscard]] static auto subspace(
			std::shared_ptr<LogicalSubspaceLayout const> layout,
			circuit::ProjectorHandle projector) -> ProjectedSubspace {
		return ProjectedSubspace{std::move(layout), std::move(projector)};
	}

	[[nodiscard]] static auto encoding(circuit::UnitaryCircuit unitary,
	                                   ProjectedSubspace left,
	                                   ProjectedSubspace right,
	                                   double alpha,
	                                   std::uint32_t num_qubits,
	                                   bool is_projected_hermitian)
			-> ProjectedUnitaryEncodingCircuit {
		return ProjectedUnitaryEncodingCircuit{
				std::move(unitary), std::move(left),       std::move(right), alpha,
				num_qubits,         is_projected_hermitian};
	}
};

}  // namespace qsvt_tools::encoding::detail

module;
#include "config/eigen.hpp"

#include <optional>
#include <span>
#include <vector>

#include <Eigen/Dense>
export module qsvt.tools.circuit:utils;

export namespace qsvt_tools::circuit {

[[nodiscard]] auto projector_from_isometry(Eigen::MatrixXcd const& isometry)
		-> Eigen::MatrixXcd;

[[nodiscard]] auto projector_phase_unitary(Eigen::MatrixXcd const& projector,
                                           double phase) -> Eigen::MatrixXcd;

[[nodiscard]] auto qubits_for_dimension(Eigen::Index dimension)
		-> std::optional<int>;

[[nodiscard]] auto contiguous_qubit_range(int start, int count)
		-> std::vector<int>;

[[nodiscard]] auto shifted_qubits(std::span<int const> qubits, int offset)
		-> std::vector<int>;

}  // namespace qsvt_tools::circuit

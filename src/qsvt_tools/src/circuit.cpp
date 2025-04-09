#include "circuit.hpp"
#include "gates.hpp"
#include "conversion.hpp"
#include "encoding.hpp"
#include "hermitianisation.hpp"

#include "config/eigen.hpp"

#include <spdlog/spdlog.h>
#include <cmath>
#include <complex>
#include <Eigen/Eigen>
#include <format>
#include <memory>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

namespace qsvt_tools::circuit {

// Implement RGateOperation
void RGateOperation::apply_impl(Qureg& qureg) const {
  auto r_matrix = gates::qubit_r_gate_matrix(theta_, phi_, lambda_);
  auto quest_matrix = conversion::eigen_to_compmatr1(r_matrix);
  applyCompMatr1(qureg, qubit_, quest_matrix);
}

std::string RGateOperation::to_string_impl() const {
  return std::format("R(θ={:.4f}, φ={:.4f}, λ={:.4f}) @ q{}",
                    theta_, phi_, lambda_, qubit_);
}

// Implement PauliXOperation
void PauliXOperation::apply_impl(Qureg& qureg) const {
  applyPauliX(qureg, qubit_);
}

std::string PauliXOperation::to_string_impl() const {
  return std::format("X @ q{}", qubit_);
}

// Implement MultiStateControlledReflectionOperation
void MultiStateControlledReflectionOperation::apply_impl(Qureg& qureg) const {
  // Compute the reflection matrix based on the isometry
  auto reflection = gates::reflection_matrix<Eigen::MatrixXcd, gates::reflection_convention::Negative>(isometry_);

  // Convert Eigen matrix to QuEST matrix
  auto quest_matrix = conversion::eigen_to_compmatr(reflection);


  // Apply multi-state controlled operation
  applyMultiStateControlledCompMatr(qureg,
                                   const_cast<int*>(control_qubits_.data()),
                                   const_cast<int*>(control_states_.data()),
                                   static_cast<int>(control_qubits_.size()),
                                   const_cast<int*>(target_qubits_.data()),
                                   static_cast<int>(target_qubits_.size()),
                                   quest_matrix);

  // Clean up
  destroyCompMatr(quest_matrix);
}

std::string MultiStateControlledReflectionOperation::to_string_impl() const {
  std::stringstream ss;
  ss << "Reflection([" << isometry_.rows() << " x " << isometry_.cols() << "]) ";

  ss << "controlled by [";
  for (size_t i = 0; i < control_qubits_.size(); ++i) {
    if (i > 0) ss << ", ";
    ss << "q" << control_qubits_[i] << "=" << control_states_[i];
  }
  ss << "] → ";

  ss << "[";
  for (size_t i = 0; i < target_qubits_.size(); ++i) {
    if (i > 0) ss << ", ";
    ss << "q" << target_qubits_[i];
  }
  ss << "]";

  return ss.str();
}

// Implement MultiStateControlledUnitaryOperation
void MultiStateControlledUnitaryOperation::apply_impl(Qureg& qureg) const {
  // Use the unitary matrix directly or its conjugate transpose
  Eigen::MatrixXcd matrix_to_apply = conjugate_transpose_ ? unitary_.adjoint() : unitary_;

  // Convert Eigen matrix to QuEST matrix
  auto quest_matrix = conversion::eigen_to_compmatr(matrix_to_apply);

  // Apply multi-state controlled operation
  applyMultiStateControlledCompMatr(qureg,
                                   const_cast<int*>(control_qubits_.data()),
                                   const_cast<int*>(control_states_.data()),
                                   static_cast<int>(control_qubits_.size()),
                                   const_cast<int*>(target_qubits_.data()),
                                   static_cast<int>(target_qubits_.size()),
                                   quest_matrix);

  // Clean up
  destroyCompMatr(quest_matrix);
}

std::string MultiStateControlledUnitaryOperation::to_string_impl() const {
  std::stringstream ss;
  ss << (conjugate_transpose_ ? "U†" : "U") << "([" << unitary_.rows() << " x " << unitary_.cols() << "]) ";

  ss << "controlled by [";
  for (size_t i = 0; i < control_qubits_.size(); ++i) {
    if (i > 0) ss << ", ";
    ss << "q" << control_qubits_[i] << "=" << control_states_[i];
  }
  ss << "] → ";

  ss << "[";
  for (size_t i = 0; i < target_qubits_.size(); ++i) {
    if (i > 0) ss << ", ";
    ss << "q" << target_qubits_[i];
  }
  ss << "]";

  return ss.str();
}

// Implement Circuit methods
void Circuit::add_r_gate(int qubit, double theta, double phi, double lambda) {
  operations_.emplace_back(RGateOperation(qubit, theta, phi, lambda));
}

void Circuit::add_pauli_x(int qubit) {
  operations_.emplace_back(PauliXOperation(qubit));
}

void Circuit::add_multi_state_controlled_reflection(
    const std::vector<int>& control_qubits,
    const std::vector<int>& control_states,
    const std::vector<int>& target_qubits,
    const Eigen::MatrixXcd& isometry) {
  operations_.emplace_back(
      MultiStateControlledReflectionOperation(
        control_qubits, control_states, target_qubits, isometry));
}

void Circuit::add_multi_state_controlled_unitary(
    const std::vector<int>& control_qubits,
    const std::vector<int>& control_states,
    const std::vector<int>& target_qubits,
    const Eigen::MatrixXcd& unitary,
    bool conjugate_transpose) {
  operations_.emplace_back(
      MultiStateControlledUnitaryOperation(
        control_qubits, control_states, target_qubits, unitary, conjugate_transpose));
}

Circuit Circuit::build_gqsvt_circuit(
    int gqsp_ancilla,
    int herm_ancilla,
    const encoding::BlockEncoding<Eigen::MatrixXcd>& original_encoding,
    const std::vector<std::pair<double, double>>& angles,
    double lambda) {

    if (angles.empty()) {
        spdlog::error("No angles provided for GQSVT circuit");
        return {};
    }

    Circuit circuit;

    // Extract original components
    const auto& U = original_encoding.U;
    const auto& PiL = original_encoding.PiL;
    const auto& PiR = original_encoding.PiR;

    // Determine target qubits for U/Reflections
    // U has dimension (m+n)x(m+n). PiL/PiR have (m+n) rows.
    // The number of qubits U acts on is log2(m+n).
    // These targets start *after* the two ancillas.
    int const u_dim = static_cast<int>(U.rows());
    int const num_target_qubits = (u_dim == 0) ? 0 : static_cast<int>(std::log2(u_dim));
    if (u_dim == 0 || (1 << num_target_qubits) != u_dim) {
         spdlog::error("Dimension of U ({}) is not a power of 2.", u_dim);
         return {};
    }
    std::vector<int> target_qubits(static_cast<std::size_t>(num_target_qubits));
    int first_target_qubit = std::max(gqsp_ancilla, herm_ancilla) + 1;
    for(int i = 0; i < num_target_qubits; ++i) {
        target_qubits[static_cast<std::size_t>(i)] = first_target_qubit + i;
    }

    // Check if we can simplify to GQET for Hermitian matrices
    bool is_hermitian_encoding = utils::matrix::is_hermitian(U) &&
                                (PiL.rows() == PiR.rows()) &&
                                (PiL.cols() == PiR.cols()) &&
                                ((PiL - PiR).norm() < 1e-10);

    // For Hermitian matrices, we could directly use a simplified circuit
    // However, for consistency, we'll use the same structure but with simplified controls

    // Apply first R gate (on GQSP ancilla) with lambda parameter
    circuit.add_r_gate(gqsp_ancilla, angles[0].first, angles[0].second, lambda);

    // Prepare control arrays for qubit and state
    std::vector<int> controls = {gqsp_ancilla, herm_ancilla};

    // Apply the rest of the circuit structure based on Eq. C19
    for (size_t i = 1; i < angles.size(); ++i) {
        if (is_hermitian_encoding) {
            // Simplified version for Hermitian matrices (equivalent to GQET)
            // For Hermitian matrices with PiL=PiR, we only need to apply the
            // qubitised operator once, controlled by the GQSP ancilla

            // Control state for gqsp_ancilla=0
            std::vector<int> gqsp_state = {0};

            // Apply controlled reflection (R_Pi)
            circuit.add_multi_state_controlled_reflection(
                {gqsp_ancilla}, gqsp_state, target_qubits, PiL);

            // Apply controlled unitary (U)
            circuit.add_multi_state_controlled_unitary(
                {gqsp_ancilla}, gqsp_state, target_qubits, U, false);

        } else {
          // Full implementation for non-Hermitian matrices

          // --- Control States ---
          // Control is always on gqsp_ancilla = 0
          // herm_ancilla = 0 for Reflection_L and U_dagger
          // herm_ancilla = 1 for Reflection_R and U

          std::vector<int> state_controls_herm0 = {0, 0}; // gqsp=0, herm=0
          std::vector<int> state_controls_herm1 = {0, 1}; // gqsp=0, herm=1

          // --- Implement Sequence from Eq. C19 ---

          // Apply controlled reflection based on PiL (Control: herm=0)
          circuit.add_multi_state_controlled_reflection(
              controls, state_controls_herm0, target_qubits, PiL);

          // Apply controlled U (Control: herm=1)
          circuit.add_multi_state_controlled_unitary(
              controls, state_controls_herm1, target_qubits, U, false); // Use state_controls_herm1

          // --- Apply X gate on hermitianisation ancilla ---
          circuit.add_pauli_x(herm_ancilla);

          // Apply controlled reflection based on PiR (Control: herm=1)
          // Note: Eq C19 diagram shows control |1> for R_PiR, matching herm=1 state
          circuit.add_multi_state_controlled_reflection(
             controls, state_controls_herm1, target_qubits, PiR); // Use state_controls_herm1

          // Apply controlled U† (Control: herm=0)
          circuit.add_multi_state_controlled_unitary(
              controls, state_controls_herm0, target_qubits, U, true); // Use state_controls_herm0

          // --- Apply X gate on hermitianisation ancilla ---
          circuit.add_pauli_x(herm_ancilla);
        }

        // Apply intermediate R gate (on GQSP ancilla)
        circuit.add_r_gate(gqsp_ancilla, angles[i].first, angles[i].second);
    }

    return circuit;
}

// Helper visitor for applying gate operations
struct ApplyVisitor {
  Qureg& qureg;

  template <typename T>
  void operator()(T const& op) const {
    op.apply(qureg);
  }
};

// Helper visitor for converting gate operations to strings
struct ToStringVisitor {
  template <typename T>
  std::string operator()(T const& op) const {
    return op.to_string();
  }
};

void Circuit::apply(Qureg& qureg) const {
  for (auto const& op : operations_) {
    std::visit(ApplyVisitor{qureg}, op);
  }
}

std::string Circuit::to_string() const {
  std::string result = std::format("Circuit with {} operations:\n", operations_.size());

  for (size_t i = 0; i < operations_.size(); ++i) {
    result += std::format("{}: {}\n", i, std::visit(ToStringVisitor{}, operations_[i]));
  }

  return result;
}

// Convenience function to handle the full GQSVT pipeline: encode, hermitianize, build circuit
std::optional<Circuit> create_gqsvt_circuit(
    const Eigen::MatrixXcd& matrix,
    const std::vector<std::pair<double, double>>& angles,
    double lambda,
    double hermiticity_tolerance) {

    // 1. Create block encoding of the matrix
    auto block_encoding_opt = encoding::create_block_encoding(matrix);
    if (!block_encoding_opt) {
        spdlog::error("Failed to create block encoding of the input matrix");
        return std::nullopt;
    }
    const auto& original_encoding = *block_encoding_opt;

    // 2. Check if matrix is Hermitian
    bool const is_hermitian = utils::matrix::is_hermitian(matrix, hermiticity_tolerance);

    // Define ancilla qubit indices
    int gqsp_ancilla = 0;  // Controls R-gates and the overall sequence
    int herm_ancilla = 1;  // Controls components within the hermitianised structure

    if (is_hermitian) {
        spdlog::info("Matrix is Hermitian, using simplified circuit structure");
        // Even for Hermitian matrices, we'll use the same builder function
        // which will simplify the circuit internally
        return Circuit::build_gqsvt_circuit(
            gqsp_ancilla,
            herm_ancilla,
            original_encoding,
            angles,
            lambda
        );
    } else {
        spdlog::info("Matrix is not Hermitian, using full GQSVT via Hermitianisation");
        // For non-Hermitian matrices, we use the full implementation
        return Circuit::build_gqsvt_circuit(
            gqsp_ancilla,
            herm_ancilla,
            original_encoding,
            angles,
            lambda
        );
    }
}

}  // namespace qsvt_tools::circuit
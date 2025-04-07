//
// Created by Erich Essmann on 06/03/2025.
//
// src/qsvt_tools/src/circuit.cpp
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

// Implement ReflectionGateOperation
void ReflectionGateOperation::apply_impl(Qureg& qureg) const {
  // Compute the reflection matrix
  auto reflection = gates::reflection_matrix<
      Eigen::MatrixXcd, gates::reflection_convention::Negative>(isometry_);

  int const dim = static_cast<int>(reflection.rows());
  int const num_target_qubits = static_cast<int>(std::log2(dim));
  int const first_target = ancilla_qubit_ + 1;

  // Create an array of target qubits
  std::vector<int> targets(static_cast<std::size_t>(num_target_qubits));
  for (int i = 0; i < num_target_qubits; ++i) {
    targets[static_cast<std::size_t>(i)] = first_target + i;
  }

  // Convert Eigen matrix to QuEST matrix
  auto quest_matrix = conversion::eigen_to_compmatr(reflection);

  // Apply the matrix with control
  int control = ancilla_qubit_;
  if (control_on_zero_) {
    int state = 0;
    applyMultiStateControlledCompMatr(qureg, &control, &state, 1,
                                             targets.data(), num_target_qubits,
                                             quest_matrix);
  } else {
    applyMultiControlledCompMatr(qureg, &control, 1,
                                        targets.data(), num_target_qubits,
                                        quest_matrix);
  }

  // Clean up
  destroyCompMatr(quest_matrix);
}

std::string ReflectionGateOperation::to_string_impl() const {
  return std::format("Reflection({} x {}) {} @ q{}", isometry_.rows(),
                     isometry_.cols(), control_on_zero_ ? "if q=0" : "if q=1",
                     ancilla_qubit_);
}

// Implement ControlledUnitaryOperation
void ControlledUnitaryOperation::apply_impl(Qureg& qureg) const {
  int const dim = static_cast<int>(unitary_.rows());
  int const num_target_qubits = static_cast<int>(std::log2(dim));
  int const first_target = ancilla_qubit_ + 1;

  // Create an array of target qubits
  std::vector<int> targets(static_cast<std::size_t>(num_target_qubits));
  for (int i = 0; i < num_target_qubits; ++i) {
    targets[static_cast<std::size_t>(i)] = first_target + i;
  }

  // Convert Eigen matrix to QuEST matrix
  auto quest_matrix = conversion::eigen_to_compmatr(unitary_);

  // Apply the matrix with control
  int control = ancilla_qubit_;
  if (control_on_zero_) {
    int state = 0;
    applyMultiStateControlledCompMatr(qureg, &control, &state, 1,
                                             targets.data(), num_target_qubits,
                                             quest_matrix);
  } else {
    applyMultiControlledCompMatr(qureg, &control, 1,
                                        targets.data(), num_target_qubits,
                                        quest_matrix);
  }

  // Clean up
  destroyCompMatr(quest_matrix);
}

std::string ControlledUnitaryOperation::to_string_impl() const {
  return std::format("ControlledU({} x {}) {} @ q{}", unitary_.rows(),
                     unitary_.cols(), control_on_zero_ ? "if q=0" : "if q=1",
                     ancilla_qubit_);
}

// Implement Circuit methods
void Circuit::add_r_gate(int qubit, double theta, double phi, double lambda) {
  operations_.emplace_back(RGateOperation(qubit, theta, phi, lambda));
}

void Circuit::add_reflection_gate(int ancilla_qubit,
                                  Eigen::MatrixXcd const& isometry,
                                  bool control_on_zero) {
  operations_.emplace_back(
      ReflectionGateOperation(ancilla_qubit, isometry, control_on_zero));
}

void Circuit::add_controlled_unitary(int ancilla_qubit,
                                     Eigen::MatrixXcd const& unitary,
                                     bool control_on_zero) {
  operations_.emplace_back(
      ControlledUnitaryOperation(ancilla_qubit, unitary, control_on_zero));
}

Circuit Circuit::build_gqsvt_circuit(
    int ancilla_qubit,
    Eigen::MatrixXcd const& hermitian_unitary,
    Eigen::MatrixXcd const& hermitian_isometry,
    std::vector<std::pair<double, double>> const& angles,
    double lambda) {
  if (angles.empty()) {
    spdlog::error("No angles provided for GQSVT circuit");
    return {};
  }

  Circuit circuit;

  // Apply first R gate with lambda parameter
  circuit.add_r_gate(ancilla_qubit, angles[0].first, angles[0].second, lambda);

  // Calculate hermitian adjoint of the unitary
  Eigen::MatrixXcd hermitian_unitary_adj = hermitian_unitary.adjoint();

  // Apply the rest of the circuit
  for (size_t i = 1; i < angles.size(); ++i) {
    // Apply reflection
    circuit.add_reflection_gate(ancilla_qubit, hermitian_isometry);

    // Apply controlled-U
    circuit.add_controlled_unitary(ancilla_qubit, hermitian_unitary);

    // Apply reflection again
    circuit.add_reflection_gate(ancilla_qubit, hermitian_isometry);

    // Apply controlled-U†
    circuit.add_controlled_unitary(ancilla_qubit, hermitian_unitary_adj);

    // Apply R gate for this angle pair (no lambda for subsequent gates)
    circuit.add_r_gate(ancilla_qubit, angles[i].first, angles[i].second);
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

// Convenience function to handle the full QSVT pipeline: encode, hermitianize, build circuit
std::optional<Circuit> create_gqsvt_circuit(
    const Eigen::MatrixXcd& matrix,
    const std::vector<std::pair<double, double>>& angles,
    double lambda,
    double hermiticity_tolerance) {

    // 1. Check if matrix is Hermitian
    bool is_hermitian = utils::matrix::is_hermitian(matrix, hermiticity_tolerance);

    // 2. Create block encoding of the matrix
    auto block_encoding_opt = encoding::create_block_encoding(matrix);
    if (!block_encoding_opt) {
        spdlog::error("Failed to create block encoding of the input matrix");
        return std::nullopt;
    }

    // 3. If not Hermitian, apply Hermitianisation
    auto& block_encoding = *block_encoding_opt;

    encoding::BlockEncoding<Eigen::MatrixXcd> final_encoding;
    hermitianise::HermitianizedBlockEncoding<Eigen::MatrixXcd> herm_encoding;

    if (!is_hermitian) {
        spdlog::info("Matrix is not Hermitian, applying Hermitianisation");
        auto herm_opt = hermitianise::hermitianise_block_encoding(block_encoding);
        if (!herm_opt) {
            spdlog::error("Failed to Hermitianise the block encoding");
            return std::nullopt;
        }

        herm_encoding = *herm_opt;

        // 4. Build and return the GQSVT circuit
        return Circuit::build_gqsvt_circuit(
            0,  // ancilla qubit (typically 0)
            herm_encoding.Ubar,
            herm_encoding.PiBar,
            angles,
            lambda
        );
    } else {
        // If already Hermitian, use the original block encoding
        spdlog::info("Matrix is Hermitian, using original block encoding");
        return Circuit::build_gqsvt_circuit(
            0,  // ancilla qubit (typically 0)
            block_encoding.U,
            block_encoding.PiL,  // For Hermitian matrices, PiL = PiR
            angles,
            lambda
        );
    }
}

}  // namespace qsvt_tools::circuit
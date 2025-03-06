module;
#include "config/eigen.hpp"

#include <spdlog/spdlog.h>
#include <cmath>
#include <complex>
#include <Eigen/Eigen>
#include <vector>

module qsvt_tools;
import :gates;
import quest;
import utils;
import conversion;

namespace qsvt_tools::operations {

auto apply_reflection_gate(quest::Qureg& qureg,
						   int ancilla_qubit,
						   Eigen::MatrixXcd const& iso_mat,
						   gates::reflection_convention conv,
						   bool control_on_zero) -> void {
  // Compute the reflection matrix using our existing function
  auto reflection =
	  gates::reflection_matrix<Eigen::MatrixXcd,
							   gates::reflection_convention::Negative>(iso_mat);

  int const dim = reflection.rows();
  int const num_target_qubits = static_cast<int>(std::log2(dim));
  int const first_target = ancilla_qubit + 1;

  // Create an array of target qubits
  std::vector<int> targets(num_target_qubits);
  for (int i = 0; i < num_target_qubits; ++i) {
	targets[i] = first_target + i;
  }

  // Convert Eigen matrix to QuEST matrix using conversion utility
  auto quest_matrix = conversion::eigen_to_compmatr(reflection);

  // Apply the matrix with control
  if (control_on_zero) {
	std::array<int, 1> control = {0};
	quest::applyMultiStateControlledCompMatr(qureg, &ancilla_qubit,
											 control.data(), 1, targets.data(),
											 num_target_qubits, quest_matrix);
  } else {
	quest::applyMultiControlledCompMatr(qureg, &ancilla_qubit, 1,
										targets.data(), num_target_qubits,
										quest_matrix);
  }

  // Clean up
  quest::destroyCompMatr(quest_matrix);
}

auto apply_controlled_unitary(quest::Qureg& qureg,
							  int ancilla_qubit,
							  Eigen::MatrixXcd const& unitary,
							  bool control_on_zero) -> void {
  int const dim = unitary.rows();
  int const num_target_qubits = static_cast<int>(std::log2(dim));
  int const first_target = ancilla_qubit + 1;

  // Create an array of target qubits
  std::vector<int> targets(num_target_qubits);
  for (int i = 0; i < num_target_qubits; ++i) {
	targets[i] = first_target + i;
  }

  // Convert Eigen matrix to QuEST matrix using conversion utility
  auto quest_matrix = conversion::eigen_to_compmatr(unitary);

  // Apply the matrix with control
  if (control_on_zero) {
	std::array<int, 1> control = {0};
	quest::applyMultiStateControlledCompMatr(qureg, &ancilla_qubit,
											 control.data(), 1, targets.data(),
											 num_target_qubits, quest_matrix);
  } else {
	quest::applyMultiControlledCompMatr(qureg, &ancilla_qubit, 1,
										targets.data(), num_target_qubits,
										quest_matrix);
  }

  // Clean up
  quest::destroyCompMatr(quest_matrix);
}

auto apply_r_gate(quest::Qureg& qureg,
				  int qubit,
				  double theta,
				  double phi,
				  double lambda) -> void {
  // Generate the R gate matrix using the existing function
  auto r_matrix = gates::qubit_r_gate_matrix(theta, phi + lambda);

  // Convert to QuEST's CompMatr1 using conversion utility
  auto quest_matrix = conversion::eigen_to_compmatr1(r_matrix);

  // Apply the matrix
  quest::applyCompMatr1(qureg, qubit, quest_matrix);
}

auto apply_gqsvt_circuit(quest::Qureg& qureg,
						 int ancilla_qubit,
						 Eigen::MatrixXcd const& hermitian_unitary,
						 Eigen::MatrixXcd const& hermitian_isometry,
						 std::vector<std::pair<double, double>> const& angles,
						 double lambda) -> void {
  if (angles.empty()) {
	spdlog::error("No angles provided for GQSVT circuit");
	return;
  }

  // Apply first R gate with lambda shift
  apply_r_gate(qureg, ancilla_qubit, angles[0].first, angles[0].second, lambda);

  // Calculate hermitian adjoint of the unitary
  Eigen::MatrixXcd hermitian_unitary_adj = hermitian_unitary.adjoint();

  // Apply the rest of the circuit
  for (size_t i = 1; i < angles.size(); ++i) {
	// Apply reflection
	apply_reflection_gate(qureg, ancilla_qubit, hermitian_isometry);

	// Apply controlled-U
	apply_controlled_unitary(qureg, ancilla_qubit, hermitian_unitary);

	// Apply reflection again
	apply_reflection_gate(qureg, ancilla_qubit, hermitian_isometry);

	// Apply controlled-U†
	apply_controlled_unitary(qureg, ancilla_qubit, hermitian_unitary_adj);

	// Apply R gate for this angle pair
	apply_r_gate(qureg, ancilla_qubit, angles[i].first, angles[i].second);
  }
}

}  // namespace qsvt_tools::operations
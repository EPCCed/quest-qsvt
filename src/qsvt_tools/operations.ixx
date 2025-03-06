//
// Created by Erich Essmann on 06/03/2025.
//
module;
#include "config/eigen.hpp"

#include <spdlog/spdlog.h>
#include <cmath>
#include <complex>
#include <Eigen/Eigen>
#include <vector>

export module qsvt_tools:operations;
import :base;
import :gates;
import quest;
import utils;
import conversion;

export namespace qsvt_tools::operations {

/**
 * @brief Apply a reflection gate, which reflects around the subspace defined by
 *        the isometry matrix.
 *
 * @param qureg The quantum register
 * @param ancilla_qubit The control qubit
 * @param iso_mat The isometry matrix that defines the reflection subspace
 * @param conv Reflection convention (positive or negative)
 * @param control_on_zero Whether to control on |0⟩ (anti-control)
 */
auto apply_reflection_gate(
	quest::Qureg& qureg,
	int ancilla_qubit,
	Eigen::MatrixXcd const& iso_mat,
	gates::reflection_convention conv = gates::reflection_convention::Negative,
	bool control_on_zero = true) -> void;

/**
 * @brief Apply a controlled block-encoded unitary.
 *
 * @param qureg The quantum register
 * @param ancilla_qubit The control qubit
 * @param unitary The unitary matrix to apply
 * @param control_on_zero Whether to control on |0⟩ (anti-control)
 */
auto apply_controlled_unitary(quest::Qureg& qureg,
							  int ancilla_qubit,
							  Eigen::MatrixXcd const& unitary,
							  bool control_on_zero = true) -> void;

/**
 * @brief Apply an R gate with the given angles to a qubit.
 *
 * @param qureg The quantum register
 * @param qubit The target qubit
 * @param theta The theta angle parameter
 * @param phi The phi angle parameter
 * @param lambda Optional additional phase (default 0)
 */
auto apply_r_gate(quest::Qureg& qureg,
				  int qubit,
				  double theta,
				  double phi,
				  double lambda = 0.0) -> void;

/**
 * @brief Apply a complete GQSVT circuit based on the Hermitianised block
 * encoding.
 *
 * @param qureg The quantum register
 * @param ancilla_qubit The ancilla qubit for control operations
 * @param hermitian_unitary The Hermitianised unitary matrix
 * @param hermitian_isometry The Hermitianised isometry
 * @param angles Vector of {theta, phi} angle pairs
 * @param lambda Optional lambda shift for the first angle (default 0)
 */
auto apply_gqsvt_circuit(quest::Qureg& qureg,
						 int ancilla_qubit,
						 Eigen::MatrixXcd const& hermitian_unitary,
						 Eigen::MatrixXcd const& hermitian_isometry,
						 std::vector<std::pair<double, double>> const& angles,
						 double lambda = 0.0) -> void;

}  // namespace qsvt_tools::operations

// Implementation of exported functions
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

  int const dim = static_cast<int>(reflection.rows());
  int const num_target_qubits = static_cast<int>(std::log2(dim));
  int const first_target = ancilla_qubit + 1;

  // Create an array of target qubits
  std::vector<int> targets(static_cast<size_t>(num_target_qubits));
  for (int i = 0; i < num_target_qubits; ++i) {
	targets[static_cast<size_t>(i)] = first_target + i;
  }

  // Convert Eigen matrix to QuEST matrix using conversion utility
  auto quest_matrix = conversion::eigen_to_compmatr(reflection);

  // Apply the matrix with control
  if (control_on_zero) {
	// Create a mutable copy of control qubit and state
	int control = ancilla_qubit;
	int state = 0;
	quest::applyMultiStateControlledCompMatr(qureg, &control, &state, 1,
											 targets.data(), num_target_qubits,
											 quest_matrix);
  } else {
	// Create a mutable copy of control qubit
	int control = ancilla_qubit;
	quest::applyMultiControlledCompMatr(qureg, &control, 1, targets.data(),
										num_target_qubits, quest_matrix);
  }

  // Clean up
  quest::destroyCompMatr(quest_matrix);
}

auto apply_controlled_unitary(quest::Qureg& qureg,
							  int ancilla_qubit,
							  Eigen::MatrixXcd const& unitary,
							  bool control_on_zero) -> void {
  int const dim = static_cast<int>(unitary.rows());
  int const num_target_qubits = static_cast<int>(std::log2(dim));
  int const first_target = ancilla_qubit + 1;

  // Create an array of target qubits
  std::vector<int> targets(static_cast<size_t>(num_target_qubits));
  for (int i = 0; i < num_target_qubits; ++i) {
	targets[static_cast<size_t>(i)] = first_target + i;
  }

  // Convert Eigen matrix to QuEST matrix using conversion utility
  auto quest_matrix = conversion::eigen_to_compmatr(unitary);

  // Apply the matrix with control
  if (control_on_zero) {
	// Create a mutable copy of control qubit and state
	int control = ancilla_qubit;
	int state = 0;
	quest::applyMultiStateControlledCompMatr(qureg, &control, &state, 1,
											 targets.data(), num_target_qubits,
											 quest_matrix);
  } else {
	// Create a mutable copy of control qubit
	int control = ancilla_qubit;
	quest::applyMultiControlledCompMatr(qureg, &control, 1, targets.data(),
										num_target_qubits, quest_matrix);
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
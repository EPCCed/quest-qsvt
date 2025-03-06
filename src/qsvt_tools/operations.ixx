//
// Created by Erich Essmann on 06/03/2025.
//
//
// Created by Erich Essmann on 06/03/2025.
//
module;
#include "config/eigen.hpp"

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
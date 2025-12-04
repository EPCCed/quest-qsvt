//
// Created by Linnea Gilius on 06/11/2025.
//

#include <circuit.hpp>


/**
 * @brief Implementation of the Hadamard test with a controlled unitary matrix
 * @param target Target qubit
 * @param unitary Unitary matrix
 */
auto hadamard_unitary(Qureg& target, Eigen::MatrixXcd unitary);

/**
 * @brief Implementation of the Hadamard test with a QSVT circuit
 * @param target Target qubit
 * @param input Circuit
 */
auto hadamard_circuit(Qureg& target, qsvt_tools::circuit::Circuit input);

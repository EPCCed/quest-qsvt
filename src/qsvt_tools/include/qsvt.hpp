//
// Created by erich on 12/02/2025.
//
#pragma once
#include "config/eigen.hpp"

#include "base.hpp"
#include "circuit.hpp"
#include "encoding.hpp"
#include "gates.hpp"
#include "hermitianisation.hpp"
#include "pauli_decomposer.hpp"

/**
 * @brief Main namespace for Quantum Singular Value Transformation (QSVT) functionality
 * 
 * This namespace provides the top-level API functions for performing QSVT operations.
 * It integrates the lower-level components like block encodings, Hermitianisation,
 * circuits, and Pauli decompositions into a cohesive interface for quantum algorithms.
 */
namespace qsvt_tools {
    /**
     * @brief Create a circuit implementing the Generalized Quantum Singular Value Transformation
     *
     * @param matrix The matrix to transform (will be block-encoded and hermitianized if needed)
     * @param angles Vector of (theta, phi) angle pairs for GQSP
     * @param lambda Optional lambda shift for the first angle (default: 0.0)
     * @param hermiticity_tolerance Tolerance when checking if matrix is Hermitian (default: 1e-12)
     * @return std::optional<circuit::Circuit> Circuit implementing GQSVT, or nullopt on failure
     */
    inline std::optional<circuit::Circuit> create_gqsvt_circuit(
        const Eigen::MatrixXcd& matrix,
        const std::vector<std::pair<double, double>>& angles,
        double lambda = 0.0,
        double hermiticity_tolerance = 1e-12) {

        return circuit::create_gqsvt_circuit(matrix, angles, lambda, hermiticity_tolerance);
    }

    /**
     * @brief Apply GQSVT directly to a quantum register
     *
     * @param qureg The quantum register to apply GQSVT to
     * @param matrix The matrix to transform (will be block-encoded and hermitianized if needed)
     * @param angles Vector of (theta, phi) angle pairs for GQSP
     * @param lambda Optional lambda shift for the first angle (default: 0.0)
     * @param hermiticity_tolerance Tolerance when checking if matrix is Hermitian (default: 1e-12)
     * @return bool Success or failure
     */
    inline bool apply_gqsvt(
        Qureg& qureg,
        const Eigen::MatrixXcd& matrix,
        const std::vector<std::pair<double, double>>& angles,
        double lambda = 0.0,
        double hermiticity_tolerance = 1e-12) {

        auto circuit_opt = create_gqsvt_circuit(matrix, angles, lambda, hermiticity_tolerance);
        if (!circuit_opt) {
            return false;
        }

        circuit_opt->apply(qureg);
        return true;
    }

} // namespace qsvt_tools
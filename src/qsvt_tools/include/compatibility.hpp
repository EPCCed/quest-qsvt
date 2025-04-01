//
// Created by Erich Essmann on 31/03/2025.
//
#pragma once
#include "config/eigen.hpp"

#include "circuit.hpp"

#include <Eigen/Eigen>
#include <optional>
#include <utility>
#include <vector>
#include <quest.h>

namespace qsvt_tools {

/**
 * @brief Converts QSVT phases from QSPPACK to angle pairs for GQSVT
 *
 * QSVT uses phase rotations with fixed amplitude, which can be represented
 * as (θ=π/2, φ) angle pairs in the GQSVT R-gate representation.
 *
 * @param qsvt_phases Vector of phase angles from QSPPACK
 * @return std::vector<std::pair<double, double>> Vector of (θ, φ) angle pairs for GQSVT
 */
std::vector<std::pair<double, double>> convert_qsvt_to_gqsvt_angles(
    const std::vector<double>& qsvt_phases);

/**
 * @brief Apply QSVT directly to a quantum register using QSPPACK phases
 *
 * This is a convenience wrapper that internally converts the phases to GQSVT format
 * and uses the existing GQSVT implementation.
 *
 * @param qureg The quantum register to apply QSVT to
 * @param matrix The matrix to transform (will be block-encoded and hermitianized if needed)
 * @param qsvt_phases Vector of phase angles from QSPPACK
 * @param lambda Optional lambda shift for the first angle (default: 0.0)
 * @return bool Success or failure
 */
bool apply_qsvt(
    Qureg& qureg,
    const Eigen::MatrixXcd& matrix,
    const std::vector<double>& qsvt_phases,
    double lambda = 0.0);

/**
 * @brief Create a circuit implementing QSVT using QSPPACK phases
 *
 * This is a convenience wrapper that internally converts the phases to GQSVT format
 * and uses the existing GQSVT implementation.
 *
 * @param matrix The matrix to transform (will be block-encoded and hermitianized if needed)
 * @param qsvt_phases Vector of phase angles from QSPPACK
 * @param lambda Optional lambda shift for the first angle (default: 0.0)
 * @param hermiticity_tolerance Tolerance when checking if matrix is Hermitian (default: 1e-12)
 * @return std::optional<circuit::Circuit> Circuit implementing QSVT, or nullopt on failure
 */
std::optional<circuit::Circuit> create_qsvt_circuit(
    const Eigen::MatrixXcd& matrix,
    const std::vector<double>& qsvt_phases,
    double lambda = 0.0,
    double hermiticity_tolerance = 1e-12);

} // namespace qsvt_tools

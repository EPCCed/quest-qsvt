//
// Created by Erich Essmann on 31/03/2025.
//
#pragma once
#include "config/eigen.hpp"
#include "qsvt.hpp"

#include <quest.h>
#include <Eigen/Eigen>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace qsvt_tools {

/**
 * @file compatibility.hpp
 * @brief Interop helpers bridging QSPPACK-style QSVT phases and GQSVT circuits.
 *
 * QSPPACK expresses QSVT sequences as a list of Z-phase angles applied with a
 * fixed X-rotation amplitude. In this project, GQSVT uses an
 * `R(θ_x, φ_z, λ)`-style parameterisation. These helpers convert the former
 * into `(θ_x, φ_z)` angle pairs and provide convenience wrappers to build
 * circuits and directly apply QSVT using those inputs.
 */

/**
 * @brief Convert QSPPACK QSVT phase list to GQSVT `(θ_x, φ_z)` angle pairs.
 *
 * Maps each QSP phase to a GQSVT rotation `R(θ_x=π/2, φ_z=phase_k)`. The
 * returned vector preserves order and can be fed directly to GQSVT builders.
 *
 * @param qsvt_phases  Sequence of QSPPACK Z-phases.
 * @return Vector of angle pairs `(θ_x, φ_z)` with `θ_x = π/2` for all entries.
 */
std::vector<std::pair<double, double>> qsvt_to_gqsvt_angles(
		std::vector<double> const& qsvt_phases);

/**
 * @brief Apply a QSVT sequence to a QuEST register using QSPPACK phases.
 *
 * Converts the phase list to GQSVT angle pairs, constructs the necessary
 * block-encoding (with padding) and Hermitianisation, builds the circuit, and
 * applies it to `qureg`.
 *
 * @param qureg        QuEST quantum register to transform in place.
 * @param matrix       Input matrix to transform (block-encoded as needed).
 * @param qsvt_phases  QSPPACK phase angles.
 * @param lambda       Optional λ pre-rotation shift on the first angle.
 * @param postselection Optional postselection applied after circuit execution.
 * @param block_encoding_factory Optional factory to override block encoding
 *        construction (defaults to canonical implementation).
 * @return true on success; false if circuit construction or validation fails.
 */
bool apply_qsvt(Qureg& qureg,
                Eigen::MatrixXcd const& matrix,
                std::vector<double> const& qsvt_phases,
                double lambda = 0.0,
                GQSVTPostselection postselection = GQSVTPostselection::None,
                std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
			                Eigen::MatrixXcd const&)> block_encoding_factory = {});

/**
 * @brief Build a QSVT circuit from a matrix and QSPPACK-style phase list.
 *
 * Internally converts phases to GQSVT angle pairs and delegates to the GQSVT
 * circuit builder (which performs block-encoding and Hermitianisation).
 *
 * @param matrix   Input matrix to block-encode; dimensions are padded to
 *                 powers of two if required.
 * @param qsvt_phases Vector of QSPPACK phase angles.
 * @param lambda   Optional λ pre-rotation shift on the first angle.
 * @param hermiticity_tolerance Tolerance for Hermitian checks in the build.
 * @param block_encoding_factory Optional factory to override block encoding
 *        construction (defaults to canonical implementation).
 * @return Circuit on success, or std::nullopt on failure.
 */
std::optional<circuit::Circuit> create_qsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		std::vector<double> const& qsvt_phases,
		double lambda = 0.0,
		double hermiticity_tolerance = 1e-12,
		std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
				Eigen::MatrixXcd const&)> block_encoding_factory = {});

}  // namespace qsvt_tools

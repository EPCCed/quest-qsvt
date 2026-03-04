//
// Created by Erich Essmann on 31/03/2025.
//
#include "compatibility.hpp"
#include "qsvt.hpp"

#include <cmath>
#include <numbers>
#include <utility>
#include <vector>

namespace qsvt_tools {

std::vector<std::pair<double, double>> qsvt_to_gqsvt_angles(
		std::vector<double> const& qsvt_phases) {
	std::vector<std::pair<double, double>> gqsvt_angles;
	gqsvt_angles.reserve(qsvt_phases.size());

	for (auto phase : qsvt_phases) {
		// QSPPACK-style QSVT provides a Z-phase list. Our GQSVT R gate expects
		// (theta_x, phi_z), so we fix theta_x = pi/2 and map phi_z <- phase.
		gqsvt_angles.emplace_back(std::numbers::pi / 2.0, phase);
	}

	return gqsvt_angles;
}

bool apply_qsvt(Qureg& qureg,
                Eigen::MatrixXcd const& matrix,
                std::vector<double> const& qsvt_phases,
                double lambda,
                GQSVTPostselection postselection,
                std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
			                Eigen::MatrixXcd const&)> block_encoding_factory) {
	// Convert QSVT phases to GQSVT angle pairs
	auto gqsvt_angles = qsvt_to_gqsvt_angles(qsvt_phases);

	// Use our existing GQSVT implementation
	return apply_gqsvt(qureg, matrix, gqsvt_angles, lambda,
	                   postselection,
	                   true,
	                   1e-12,
	                   std::move(block_encoding_factory));
}

std::optional<circuit::Circuit> create_qsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		std::vector<double> const& qsvt_phases,
		double lambda,
		double hermiticity_tolerance,
		std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
				Eigen::MatrixXcd const&)> block_encoding_factory) {
	// Convert QSVT phases to GQSVT angle pairs
	auto gqsvt_angles = qsvt_to_gqsvt_angles(qsvt_phases);

	// Use our existing GQSVT circuit creation function
	return create_gqsvt_circuit(matrix, gqsvt_angles, lambda,
	                            hermiticity_tolerance,
	                            std::move(block_encoding_factory));
}

}  // namespace qsvt_tools

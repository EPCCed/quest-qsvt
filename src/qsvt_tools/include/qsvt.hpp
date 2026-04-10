//
// Created by erich on 12/02/2025.
//
#pragma once
#include "config/eigen.hpp"

#include "base.hpp"
#include "circuit.hpp"
#include "encoding/block_encoding.hpp"
#include "encoding/hermitianisation.hpp"
#include "gates.hpp"
#include "pauli_decomposer.hpp"
#include "conversion.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string_view>
#include <utility>

/**
 * @file qsvt.hpp
 * @brief Top‑level helpers for building and applying GQSVT circuits.
 *
 * Wraps lower‑level components (block‑encoding, Hermitianisation, gates and
 * circuits) into convenient functions to construct or directly apply a
 * Generalised QSVT sequence. For new synthesis code, prefer the explicit
 * control-gate overloads, which preserve the paper-derived generalized control
 * matrices directly instead of re-encoding them through the historical runtime
 * angle convention.
 */
namespace qsvt_tools {

enum class GQSVTPostselection : std::uint8_t {
	None,
	Odd,
	Even
};

enum class GQSVTApplyStatus : std::uint8_t {
	Success,
	CircuitBuildFailed,
	BlockEncodingFailed,
	InvalidDataDimension,
	AncillaPostselectionFailed,
	DataProjectorPostselectionFailed
};

[[nodiscard]] constexpr auto gqsvt_apply_status_label(GQSVTApplyStatus status)
		-> std::string_view {
	switch (status) {
		case GQSVTApplyStatus::Success:
			return "success";
		case GQSVTApplyStatus::CircuitBuildFailed:
			return "circuit-build-failed";
		case GQSVTApplyStatus::BlockEncodingFailed:
			return "block-encoding-failed";
		case GQSVTApplyStatus::InvalidDataDimension:
			return "invalid-data-dimension";
		case GQSVTApplyStatus::AncillaPostselectionFailed:
			return "ancilla-postselection-failed";
		case GQSVTApplyStatus::DataProjectorPostselectionFailed:
			return "data-projector-postselection-failed";
	}
	return "unknown";
}

namespace detail {

inline auto apply_gqsvt_checked_with_circuit(
		Qureg& qureg,
		Eigen::MatrixXcd const& matrix,
		std::optional<circuit::Circuit> circuit_opt,
		GQSVTPostselection postselection,
		bool renormalize_postselection,
		std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
				Eigen::MatrixXcd const&)> const& block_encoding_factory)
		-> GQSVTApplyStatus {
	if (!circuit_opt) {
		return GQSVTApplyStatus::CircuitBuildFailed;
	}

	if (postselection == GQSVTPostselection::None) {
		circuit_opt->apply(qureg);
		return GQSVTApplyStatus::Success;
	}

	auto block_encoding_opt = block_encoding_factory
		                              ? block_encoding_factory(matrix)
		                              : block_encoding::create_block_encoding(matrix);
	if (!block_encoding_opt) {
		return GQSVTApplyStatus::BlockEncodingFailed;
	}
	auto const& block_encoding = *block_encoding_opt;

	int const data_dim = static_cast<int>(block_encoding.U.rows());
	int const data_qubits =
			(data_dim == 0) ? 0 : static_cast<int>(std::log2(data_dim));
	if (data_dim == 0 || (1 << data_qubits) != data_dim) {
		return GQSVTApplyStatus::InvalidDataDimension;
	}
	std::vector<int> data_targets(static_cast<std::size_t>(data_qubits));
	for (int i = 0; i < data_qubits; ++i) {
		data_targets[static_cast<std::size_t>(i)] = 2 + i;
	}

	auto const postselect_ancillas = [&](std::array<int, 2> const& outcomes) -> bool {
		std::array<int, 2> qubits{0, 1};
		std::array<int, 2> outcomes_mut = outcomes;
		applyMultiQubitProjector(qureg, qubits.data(), outcomes_mut.data(),
		                         static_cast<int>(qubits.size()));
		double const prob = calcTotalProb(qureg);
		if (prob <= 1e-15) {
			return false;
		}
		if (renormalize_postselection) {
			setQuregToRenormalized(qureg);
		}
		return true;
	};

	auto const postselect_data_isometry = [&](Eigen::MatrixXcd const& isometry) -> bool {
		Eigen::MatrixXcd const projector = (isometry * isometry.adjoint()).eval();
		auto projector_matr = conversion::eigen_to_compmatr(projector);
		leftapplyCompMatr(qureg, data_targets, projector_matr);
		destroyCompMatr(projector_matr);
		double const prob = calcTotalProb(qureg);
		if (prob <= 1e-15) {
			return false;
		}
		if (renormalize_postselection) {
			setQuregToRenormalized(qureg);
		}
		return true;
	};

	if (!postselect_ancillas({0, 1})) {
		return GQSVTApplyStatus::AncillaPostselectionFailed;
	}
	if (!postselect_data_isometry(block_encoding.PiR)) {
		return GQSVTApplyStatus::DataProjectorPostselectionFailed;
	}

	circuit_opt->apply(qureg);

	if (postselection == GQSVTPostselection::Odd) {
		if (!postselect_ancillas({0, 0})) {
			return GQSVTApplyStatus::AncillaPostselectionFailed;
		}
		return postselect_data_isometry(block_encoding.PiL)
				       ? GQSVTApplyStatus::Success
				       : GQSVTApplyStatus::DataProjectorPostselectionFailed;
	}

	if (!postselect_ancillas({0, 1})) {
		return GQSVTApplyStatus::AncillaPostselectionFailed;
	}
	return postselect_data_isometry(block_encoding.PiR)
		       ? GQSVTApplyStatus::Success
		       : GQSVTApplyStatus::DataProjectorPostselectionFailed;
}

}  // namespace detail

/**
 * @brief Build a GQSVT circuit from a matrix and angle pairs.
 *
 * Internally performs block‑encoding with power‑of‑two padding as needed,
 * Hermitianisation, and then assembles the QSVT sequence matching the supplied
 * angles. Returns nullopt if any validation or construction step fails.
 *
 * @param matrix   Matrix to transform (block‑encoded and hermitianised).
 * @param angles   Vector of `(θ_x, φ_z)` angle pairs for `R(θ_x, φ_z, λ)`.
 * @param lambda   Optional λ shift applied to the first rotation.
 * @param hermiticity_tolerance Tolerance for Hermitian checks (default 1e‑12).
 * @param block_encoding_factory Optional factory to override block encoding
 *        construction (defaults to the canonical implementation).
 * @return Circuit implementing GQSVT, or std::nullopt on failure.
 */
inline std::optional<circuit::Circuit> create_gqsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		std::vector<std::pair<double, double>> const& angles,
		double lambda = 0.0,
		double hermiticity_tolerance = 1e-12,
		std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
				Eigen::MatrixXcd const&)> block_encoding_factory = {}) {
	return circuit::create_gqsvt_circuit(matrix, angles, lambda,
	                                     hermiticity_tolerance,
	                                     std::move(block_encoding_factory));
}

inline std::optional<circuit::Circuit> create_gqsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		std::vector<Eigen::Matrix2cd> const& control_gates,
		double hermiticity_tolerance = 1e-12,
		std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
				Eigen::MatrixXcd const&)> block_encoding_factory = {}) {
	return circuit::create_gqsvt_circuit(matrix, control_gates,
	                                     hermiticity_tolerance,
	                                     std::move(block_encoding_factory));
}

/**
 * @brief Apply a GQSVT sequence to a QuEST register and report failure cause.
 *
 * Convenience wrapper around `create_gqsvt_circuit` that, on success, applies
 * the constructed circuit to `qureg`.
 *
 * @param qureg    QuEST register to transform.
 * @param matrix   Matrix to block‑encode and hermitianise as needed.
 * @param angles   Vector of `(θ_x, φ_z)` angle pairs.
 * @param lambda   Optional λ pre‑rotation on the first angle.
 * @param postselection Which ancilla block to extract after circuit execution.
 *        `Odd` and `Even` implement C24/C25 isometries via postselection.
 * @param renormalize_postselection Whether to renormalize after each
 *        postselection step.
 * @param hermiticity_tolerance Tolerance for Hermitian checks (default 1e‑12).
 * @param block_encoding_factory Optional factory to override block encoding
 *        construction (defaults to the canonical implementation).
 * @return Detailed status for success or the first failing stage.
 */
inline auto apply_gqsvt_checked(Qureg& qureg,
                                Eigen::MatrixXcd const& matrix,
                                std::vector<std::pair<double, double>> const& angles,
                                double lambda = 0.0,
                                GQSVTPostselection postselection = GQSVTPostselection::None,
                                bool renormalize_postselection = true,
                                double hermiticity_tolerance = 1e-12,
                                std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
		                        Eigen::MatrixXcd const&)> block_encoding_factory = {})
		-> GQSVTApplyStatus {
	return detail::apply_gqsvt_checked_with_circuit(
			qureg, matrix,
			create_gqsvt_circuit(matrix, angles, lambda, hermiticity_tolerance,
			                     block_encoding_factory),
			postselection, renormalize_postselection, block_encoding_factory);
}

inline auto apply_gqsvt_checked(
		Qureg& qureg,
		Eigen::MatrixXcd const& matrix,
		std::vector<Eigen::Matrix2cd> const& control_gates,
		GQSVTPostselection postselection = GQSVTPostselection::None,
		bool renormalize_postselection = true,
		double hermiticity_tolerance = 1e-12,
		std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
				Eigen::MatrixXcd const&)> block_encoding_factory = {})
		-> GQSVTApplyStatus {
	return detail::apply_gqsvt_checked_with_circuit(
			qureg, matrix,
			create_gqsvt_circuit(matrix, control_gates, hermiticity_tolerance,
			                     block_encoding_factory),
			postselection, renormalize_postselection, block_encoding_factory);
}

/**
 * @brief Apply a GQSVT sequence to a QuEST register.
 *
 * Convenience boolean wrapper over `apply_gqsvt_checked`.
 */
inline bool apply_gqsvt(Qureg& qureg,
                        Eigen::MatrixXcd const& matrix,
                        std::vector<std::pair<double, double>> const& angles,
                        double lambda = 0.0,
                        GQSVTPostselection postselection = GQSVTPostselection::None,
                        bool renormalize_postselection = true,
                        double hermiticity_tolerance = 1e-12,
                        std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
		                        Eigen::MatrixXcd const&)> block_encoding_factory = {}) {
	return apply_gqsvt_checked(qureg, matrix, angles, lambda, postselection,
	                           renormalize_postselection, hermiticity_tolerance,
	                           std::move(block_encoding_factory)) ==
	       GQSVTApplyStatus::Success;
}

inline bool apply_gqsvt(Qureg& qureg,
                        Eigen::MatrixXcd const& matrix,
                        std::vector<Eigen::Matrix2cd> const& control_gates,
                        GQSVTPostselection postselection = GQSVTPostselection::None,
                        bool renormalize_postselection = true,
                        double hermiticity_tolerance = 1e-12,
                        std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
				Eigen::MatrixXcd const&)> block_encoding_factory = {}) {
	return apply_gqsvt_checked(qureg, matrix, control_gates, postselection,
	                           renormalize_postselection, hermiticity_tolerance,
	                           std::move(block_encoding_factory)) ==
	       GQSVTApplyStatus::Success;
}

}  // namespace qsvt_tools

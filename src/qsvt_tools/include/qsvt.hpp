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
		std::optional<circuit::Circuit> circuit_opt,
		GQSVTPostselection postselection,
		bool renormalize_postselection)
		-> GQSVTApplyStatus {
	if (!circuit_opt) {
		return GQSVTApplyStatus::CircuitBuildFailed;
	}

	auto const* layout_ptr = circuit_opt->generalized_layout()
	                                 ? &circuit_opt->generalized_layout().value()
	                                 : nullptr;
	auto const project_layout =
			[&](circuit::LogicalSubspaceLayout const& layout) -> GQSVTApplyStatus {
		if (!layout.ancilla_qubits.empty()) {
			auto outcomes = layout.ancilla_state;
			applyMultiQubitProjector(qureg,
			                         const_cast<int*>(layout.ancilla_qubits.data()),
			                         outcomes.data(),
			                         static_cast<int>(layout.ancilla_qubits.size()));
			double const prob = calcTotalProb(qureg);
			if (prob <= 1e-15) {
				return GQSVTApplyStatus::AncillaPostselectionFailed;
			}
			if (renormalize_postselection) {
				setQuregToRenormalized(qureg);
			}
		}

		if (layout.isometry.size() != 0) {
			Eigen::MatrixXcd const projector =
					(layout.isometry * layout.isometry.adjoint()).eval();
			auto projector_matr = conversion::eigen_to_compmatr(projector);
			leftapplyCompMatr(qureg, layout.query_qubits, projector_matr);
			destroyCompMatr(projector_matr);
			double const prob = calcTotalProb(qureg);
			if (prob <= 1e-15) {
				return GQSVTApplyStatus::DataProjectorPostselectionFailed;
			}
			if (renormalize_postselection) {
				setQuregToRenormalized(qureg);
			}
		}
		return GQSVTApplyStatus::Success;
	};

	if (postselection == GQSVTPostselection::None) {
		circuit_opt->apply(qureg);
		return GQSVTApplyStatus::Success;
	}

	if (layout_ptr == nullptr || !layout_ptr->output.has_value()) {
		return GQSVTApplyStatus::CircuitBuildFailed;
	}

	if (auto const status = project_layout(layout_ptr->input);
	    status != GQSVTApplyStatus::Success) {
		return status;
	}
	circuit_opt->apply(qureg);
	return project_layout(*layout_ptr->output);
}

}  // namespace detail

inline auto apply_gqsvt_checked(Qureg& qureg,
                                circuit::Circuit const& circuit,
                                GQSVTPostselection postselection =
		                                GQSVTPostselection::None,
                                bool renormalize_postselection = true)
		-> GQSVTApplyStatus {
	return detail::apply_gqsvt_checked_with_circuit(
			qureg, std::optional<circuit::Circuit>{circuit}, postselection,
			renormalize_postselection);
}

inline bool apply_gqsvt(Qureg& qureg,
                        circuit::Circuit const& circuit,
                        GQSVTPostselection postselection =
		                        GQSVTPostselection::None,
                        bool renormalize_postselection = true) {
	return apply_gqsvt_checked(qureg, circuit, postselection,
	                           renormalize_postselection) ==
	       GQSVTApplyStatus::Success;
}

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
		GQSVTPostselection requested_postselection = GQSVTPostselection::None,
		GQSVTStrategy strategy = GQSVTStrategy::Auto,
		double hermiticity_tolerance = 1e-12,
		std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
				Eigen::MatrixXcd const&)> block_encoding_factory = {}) {
	return circuit::create_gqsvt_circuit(matrix, angles, lambda,
	                                     requested_postselection, strategy,
	                                     hermiticity_tolerance,
	                                     std::move(block_encoding_factory));
}

inline std::optional<circuit::Circuit> create_gqsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		std::vector<std::pair<double, double>> const& angles,
		double lambda,
		double hermiticity_tolerance,
		std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
				Eigen::MatrixXcd const&)> block_encoding_factory) {
	return create_gqsvt_circuit(matrix, angles, lambda,
	                            GQSVTPostselection::None,
	                            GQSVTStrategy::Auto,
	                            hermiticity_tolerance,
	                            std::move(block_encoding_factory));
}

inline std::optional<circuit::Circuit> create_gqsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		std::vector<Eigen::Matrix2cd> const& control_gates,
		GQSVTPostselection requested_postselection = GQSVTPostselection::None,
		GQSVTStrategy strategy = GQSVTStrategy::Auto,
		double hermiticity_tolerance = 1e-12,
		std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
				Eigen::MatrixXcd const&)> block_encoding_factory = {}) {
	return circuit::create_gqsvt_circuit(matrix, control_gates,
	                                     requested_postselection, strategy,
	                                     hermiticity_tolerance,
	                                     std::move(block_encoding_factory));
}

inline std::optional<circuit::Circuit> create_gqsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		std::vector<Eigen::Matrix2cd> const& control_gates,
		double hermiticity_tolerance,
		std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
				Eigen::MatrixXcd const&)> block_encoding_factory) {
	return create_gqsvt_circuit(matrix, control_gates,
	                            GQSVTPostselection::None,
	                            GQSVTStrategy::Auto,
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
                                GQSVTStrategy strategy = GQSVTStrategy::Auto,
                                bool renormalize_postselection = true,
                                double hermiticity_tolerance = 1e-12,
                                std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
		                        Eigen::MatrixXcd const&)> block_encoding_factory = {})
		-> GQSVTApplyStatus {
	return detail::apply_gqsvt_checked_with_circuit(
			qureg,
			create_gqsvt_circuit(matrix, angles, lambda, postselection, strategy,
			                     hermiticity_tolerance,
			                     block_encoding_factory),
			postselection, renormalize_postselection);
}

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
	return apply_gqsvt_checked(qureg, matrix, angles, lambda, postselection,
	                           GQSVTStrategy::Auto, renormalize_postselection,
	                           hermiticity_tolerance,
	                           std::move(block_encoding_factory));
}

inline auto apply_gqsvt_checked(
		Qureg& qureg,
		Eigen::MatrixXcd const& matrix,
		std::vector<Eigen::Matrix2cd> const& control_gates,
		GQSVTPostselection postselection = GQSVTPostselection::None,
		GQSVTStrategy strategy = GQSVTStrategy::Auto,
		bool renormalize_postselection = true,
		double hermiticity_tolerance = 1e-12,
		std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
				Eigen::MatrixXcd const&)> block_encoding_factory = {})
		-> GQSVTApplyStatus {
	return detail::apply_gqsvt_checked_with_circuit(
			qureg,
			create_gqsvt_circuit(matrix, control_gates, postselection, strategy,
			                     hermiticity_tolerance,
			                     block_encoding_factory),
			postselection, renormalize_postselection);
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
	return apply_gqsvt_checked(qureg, matrix, control_gates, postselection,
	                           GQSVTStrategy::Auto, renormalize_postselection,
	                           hermiticity_tolerance,
	                           std::move(block_encoding_factory));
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
                        GQSVTStrategy strategy = GQSVTStrategy::Auto,
                        bool renormalize_postselection = true,
                        double hermiticity_tolerance = 1e-12,
                        std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
		                        Eigen::MatrixXcd const&)> block_encoding_factory = {}) {
	return apply_gqsvt_checked(qureg, matrix, angles, lambda, postselection,
	                           strategy,
	                           renormalize_postselection, hermiticity_tolerance,
	                           std::move(block_encoding_factory)) ==
	       GQSVTApplyStatus::Success;
}

inline bool apply_gqsvt(Qureg& qureg,
                        Eigen::MatrixXcd const& matrix,
                        std::vector<std::pair<double, double>> const& angles,
                        double lambda = 0.0,
                        GQSVTPostselection postselection = GQSVTPostselection::None,
                        bool renormalize_postselection = true,
                        double hermiticity_tolerance = 1e-12,
                        std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
		                        Eigen::MatrixXcd const&)> block_encoding_factory = {}) {
	return apply_gqsvt(qureg, matrix, angles, lambda, postselection,
	                   GQSVTStrategy::Auto, renormalize_postselection,
	                   hermiticity_tolerance,
	                   std::move(block_encoding_factory));
}

inline bool apply_gqsvt(Qureg& qureg,
                        Eigen::MatrixXcd const& matrix,
                        std::vector<Eigen::Matrix2cd> const& control_gates,
                        GQSVTPostselection postselection = GQSVTPostselection::None,
                        GQSVTStrategy strategy = GQSVTStrategy::Auto,
                        bool renormalize_postselection = true,
                        double hermiticity_tolerance = 1e-12,
                        std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
				Eigen::MatrixXcd const&)> block_encoding_factory = {}) {
	return apply_gqsvt_checked(qureg, matrix, control_gates, postselection,
	                           strategy,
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
	return apply_gqsvt(qureg, matrix, control_gates, postselection,
	                   GQSVTStrategy::Auto, renormalize_postselection,
	                   hermiticity_tolerance,
	                   std::move(block_encoding_factory));
}

}  // namespace qsvt_tools

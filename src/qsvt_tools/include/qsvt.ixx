//
// Created by erich on 12/02/2025.
//
module;
#include "config/eigen.hpp"

#include <optional>

#include <Eigen/Eigen>

export module qsvt;
export import :block_encoding;
export import :hermitianise;
export import :base;
export import :circuit;
export import :compatibility;
export import :gates;
export import :pauli;
import quest;

#include <functional>
#include <utility>

/**
 * @file qsvt.hpp
 * @brief Top‑level helpers for building and applying GQSVT circuits.
 *
 * Wraps lower‑level components (block‑encoding, Hermitianisation, gates and
 * circuits) into convenient functions to construct or directly apply a
 * Generalised QSVT sequence from a matrix and a list of (θ, φ) angle pairs.
 */
export namespace qsvt_tools {
/**
 * @brief Build a GQSVT circuit from a matrix and angle pairs.
 *
 * Internally performs block‑encoding with power‑of‑two padding as needed,
 * Hermitianisation, and then assembles the QSVT sequence matching the supplied
 * angles. Returns nullopt if any validation or construction step fails.
 *
 * @param matrix   Matrix to transform (block‑encoded and hermitianised).
 * @param angles   Vector of (θ, φ) angle pairs for GQSP.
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

/**
 * @brief Apply a GQSVT sequence to a QuEST register.
 *
 * Convenience wrapper around `create_gqsvt_circuit` that, on success, applies
 * the constructed circuit to `qureg`.
 *
 * @param qureg    QuEST register to transform.
 * @param matrix   Matrix to block‑encode and hermitianise as needed.
 * @param angles   Vector of (θ, φ) angle pairs.
 * @param lambda   Optional λ pre‑rotation on the first angle.
 * @param hermiticity_tolerance Tolerance for Hermitian checks (default 1e‑12).
 * @param block_encoding_factory Optional factory to override block encoding
 *        construction (defaults to the canonical implementation).
 * @return true on success; false if circuit construction fails.
 */
inline bool apply_gqsvt(quest::Qureg& qureg,
                        Eigen::MatrixXcd const& matrix,
                        std::vector<std::pair<double, double>> const& angles,
                        double lambda = 0.0,
                        double hermiticity_tolerance = 1e-12,
                        std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
		                        Eigen::MatrixXcd const&)> block_encoding_factory = {}) {
	auto circuit_opt =
			create_gqsvt_circuit(matrix, angles, lambda, hermiticity_tolerance,
			                     std::move(block_encoding_factory));
	if (!circuit_opt) {
		return false;
	}

	circuit_opt->apply(qureg);
	return true;
}

}  // namespace qsvt_tools

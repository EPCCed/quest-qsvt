//
// Created by Linnea Gilius on 06/11/2025.
//
#pragma once

#include "circuit.hpp"
#include "qsvt.hpp"

#include <expected>
#include <optional>
#include <string_view>
#include <tuple>
#include <vector>

namespace qsvt_tools::hadamard {

/**
 * @brief Supported overlap-test pipelines.
 */
enum class HadamardMode {
	Standard,
	MatVec,
	QsvtInverse
};

/**
 * @brief Input payload for overlap tests.
 *
 * `psi` and `phi` are always required. Additional fields are used by specific
 * modes:
 * - MatVec: `matrix`
 * - QsvtInverse: `matrix`, either `gqsvt_angles` or `gqsvt_controls`,
 *   optional `lambda` when using angle pairs
 */
struct OverlapInputs {
	HadamardMode mode = HadamardMode::Standard;
	Eigen::VectorXcd psi;
	Eigen::VectorXcd phi;

	std::optional<Eigen::MatrixXcd> matrix;
	std::optional<std::vector<std::pair<double, double>>> gqsvt_angles;
	std::optional<std::vector<Eigen::Matrix2cd>> gqsvt_controls;
	double lambda = 0.0;
	qsvt_tools::GQSVTPostselection postselection =
			qsvt_tools::GQSVTPostselection::None;
	bool renormalize_postselection = false;
};

/**
 * @brief Optional runtime options for overlap extraction.
 */
struct OverlapOptions {
	double explicit_scale_c = 1.0;
	std::optional<double> solution_norm;
	bool compute_modulus_pass = false;
};

/**
 * @brief Computed overlap statistics.
 */
struct OverlapResult {
	double p_zero = 0.0;
	double e_success = 1.0;
	double signal_2p_minus_1 = 0.0;
	double overlap_estimate = 0.0;
	std::optional<double> normalized_overlap;
	std::optional<double> w_norm;
};

/**
 * @brief Failure modes returned by overlap-test execution.
 */
enum class HadamardError {
	UnsupportedMode,
	InvalidStateDimension,
	InvalidMatrixDimensions,
	StateNotNormalized,
	MatrixRequired,
	AnglesRequired,
	ScaleFactorRequired,
	CircuitConstructionFailed,
	AncillaPostselectionFailed,
	LoaderConstructionFailed
};

[[nodiscard]] auto to_string(HadamardError error) -> std::string_view;

/**
 * @brief Execute a Hadamard-overlap pipeline and return derived observables.
 */
[[nodiscard]] auto run_overlap_test(
		OverlapInputs const& inputs,
		OverlapOptions const& options = {})
		-> std::expected<OverlapResult, HadamardError>;

}  // namespace qsvt_tools::hadamard

/**
 * @brief Compatibility wrapper for legacy matrix-controlled Hadamard helper.
 *
 * This wrapper is retained for backwards compatibility and internally maps to
 * the `qsvt_tools::hadamard::HadamardMode::Standard` API.
 */
auto hadamard_unitary(Qureg& target, Eigen::MatrixXcd unitary)
		-> std::tuple<int, qreal>;

/**
 * @brief Compatibility wrapper for legacy circuit-controlled Hadamard helper.
 *
 * This wrapper is retained for backwards compatibility and internally maps to
 * the `qsvt_tools::hadamard::HadamardMode::Standard` API.
 */
auto hadamard_circuit(Qureg& target, qsvt_tools::circuit::Circuit input)
		-> std::tuple<int, qreal>;

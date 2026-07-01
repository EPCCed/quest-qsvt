//
// Created by Erich Essmann on 31/03/2025.
//
module;
#include "config/eigen.hpp"

#include <Eigen/Eigen>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

export module qsvt.tools.standard;
import qsvt.tools.circuit;
import qsvt.tools.encoding;
import qsvt.tools.encoding.projected;
import quest;

export namespace qsvt_tools {

/**
 * @file standard_qsvt.hpp
 * @brief Standard-QSVT helpers plus QSPPACK/GQSVT conversion utilities.
 *
 * `create_qsvt_circuit` / `apply_qsvt` implement the native standard-QSVT
 * sequence on the canonical block encoding.
 */

enum class QSVTApplyStatus : std::uint8_t {
	Success,
	CircuitBuildFailed,
	UnsupportedPostselection
};

[[nodiscard]] constexpr auto qsvt_apply_status_label(QSVTApplyStatus status)
		-> std::string_view {
	switch (status) {
		case QSVTApplyStatus::Success:
			return "success";
		case QSVTApplyStatus::CircuitBuildFailed:
			return "circuit-build-failed";
		case QSVTApplyStatus::UnsupportedPostselection:
			return "unsupported-postselection";
	}
	return "unknown";
}

/**
 * @brief Apply a standard-QSVT sequence and report the failure cause.
 *
 * @param qureg        QuEST quantum register to transform in place.
 * @param matrix       Input matrix to transform (block-encoded as needed).
 * @param qsvt_phases  QSPPACK phase angles.
 * @param lambda       Optional λ pre-rotation shift on the first angle.
 * @param postselection Only `None` is supported on the raw standard-QSVT path.
 * @param block_encoding_factory Optional factory to override block encoding
 *        construction (defaults to canonical implementation).
 * @return Detailed status for success or the failing stage.
 */
QSVTApplyStatus apply_qsvt_checked(
		quest::Qureg& qureg,
		Eigen::MatrixXcd const& matrix,
		std::vector<double> const& qsvt_phases,
		double lambda = 0.0,
		GQSVTPostselection postselection = GQSVTPostselection::None,
		std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
				Eigen::MatrixXcd const&)> block_encoding_factory = {});

QSVTApplyStatus apply_qsvt_checked(
		quest::Qureg& qureg,
		Eigen::MatrixXcd const& matrix,
		std::vector<std::pair<double, double>> const& angles,
		double lambda = 0.0,
		GQSVTPostselection postselection = GQSVTPostselection::None,
		std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
				Eigen::MatrixXcd const&)> block_encoding_factory = {});

QSVTApplyStatus apply_qsvt_checked(
		quest::Qureg& qureg,
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<double> const& qsvt_phases,
		double lambda = 0.0,
		GQSVTPostselection postselection = GQSVTPostselection::None);

QSVTApplyStatus apply_qsvt_checked(
		quest::Qureg& qureg,
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<std::pair<double, double>> const& angles,
		double lambda = 0.0,
		GQSVTPostselection postselection = GQSVTPostselection::None);

/**
 * @brief Apply a standard-QSVT sequence to a QuEST register using QSPPACK phases.
 *
 * Boolean convenience wrapper over `apply_qsvt_checked`.
 */
bool apply_qsvt(quest::Qureg& qureg,
                Eigen::MatrixXcd const& matrix,
                std::vector<double> const& qsvt_phases,
                double lambda = 0.0,
                GQSVTPostselection postselection = GQSVTPostselection::None,
                std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
			                Eigen::MatrixXcd const&)> block_encoding_factory = {});

bool apply_qsvt(quest::Qureg& qureg,
                Eigen::MatrixXcd const& matrix,
                std::vector<std::pair<double, double>> const& angles,
                double lambda = 0.0,
                GQSVTPostselection postselection = GQSVTPostselection::None,
                std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
			                Eigen::MatrixXcd const&)> block_encoding_factory = {});

bool apply_qsvt(quest::Qureg& qureg,
                encoding::ProjectedUnitaryEncodingCircuit const& encoding,
                std::vector<double> const& qsvt_phases,
                double lambda = 0.0,
                GQSVTPostselection postselection = GQSVTPostselection::None);

bool apply_qsvt(quest::Qureg& qureg,
                encoding::ProjectedUnitaryEncodingCircuit const& encoding,
                std::vector<std::pair<double, double>> const& angles,
                double lambda = 0.0,
                GQSVTPostselection postselection = GQSVTPostselection::None);

/**
 * @brief Build a native standard-QSVT circuit from a matrix and QSP phase list.
 *
 * @param matrix   Input matrix to block-encode; dimensions are padded to
 *                 powers of two if required.
 * @param qsvt_phases Vector of QSPPACK phase angles.
 * @param lambda   Optional λ pre-rotation shift on the first angle.
 * @param hermiticity_tolerance Reserved for API parity with generalized
 *        builders; the native standard-QSVT path does not require a
 *        Hermitian encoding check.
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

std::optional<circuit::Circuit> create_qsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		std::vector<std::pair<double, double>> const& angles,
		double lambda = 0.0,
		double hermiticity_tolerance = 1e-12,
		std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
				Eigen::MatrixXcd const&)> block_encoding_factory = {});

/**
 * @brief Build a native standard-QSVT circuit from an explicit projected-unitary
 *        block-encoding circuit.
 */
std::optional<circuit::Circuit> create_qsvt_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<double> const& qsvt_phases,
		double lambda = 0.0);

std::optional<circuit::Circuit> create_qsvt_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<std::pair<double, double>> const& angles,
		double lambda = 0.0);

}  // namespace qsvt_tools

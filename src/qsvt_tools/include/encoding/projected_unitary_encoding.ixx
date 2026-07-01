//
// Circuit-level projected-unitary encodings used by QSVT builders.
//
module;
#include "config/eigen.hpp"

#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include <Eigen/Dense>

export module qsvt.tools.encoding.projected;
import qsvt.tools.encoding;
import qsvt.tools.circuit;

export namespace qsvt_tools::encoding {

/**
 * @brief Factory for a projector phase circuit e^{i phi(2P-I)}.
 */
using ProjectorPhaseCircuitFactory =
		std::function<std::optional<circuit::Circuit>(double)>;

/**
 * @brief Factory for a circuit flipping a flag on the projector complement.
 */
using ProjectorComplementFlagFactory =
		std::function<std::optional<circuit::Circuit>(int)>;

/**
 * @brief Circuit representation of a projector used in a projected unitary.
 *
 * The reflection and phase circuits act on the logical query register described
 * by `layout`. The optional flag flip is used by product encodings such as
 * U†(I - 2(I-P_L)⊗|1><1|)U without requiring callers to know the projector
 * matrix.
 */
struct ProjectorCircuit {
	circuit::LogicalSubspaceLayout layout{};
	circuit::Circuit reflection{};
	ProjectorPhaseCircuitFactory phase_factory{};
	ProjectorComplementFlagFactory flag_flip_factory{};

	[[nodiscard]] auto phase(double angle) const
			-> std::optional<circuit::Circuit>;

	[[nodiscard]] auto flip_complement_into_flag(int flag_qubit) const
			-> std::optional<circuit::Circuit>;
};

/**
 * @brief Circuit-level projected unitary encoding of A/alpha.
 *
 * This is the circuit analogue of a projected unitary encoding
 * (P_L, U, P_R): `unitary` and `adjoint` are reusable circuits for U and U†,
 * while `left` and `right` expose the projected subspaces needed by QSVT and
 * GQSVT synthesis.
 */
struct ProjectedUnitaryEncodingCircuit {
	int num_qubits = 0;
	circuit::Circuit unitary{};
	circuit::Circuit adjoint{};
	ProjectorCircuit left{};
	ProjectorCircuit right{};
	double alpha = 1.0;
	bool projected_hermitian = false;
};

[[nodiscard]] auto from_block_encoding(
		block_encoding::BlockEncoding<Eigen::MatrixXcd> const& block_encoding,
		double hermiticity_tolerance = 1e-12)
		-> std::optional<ProjectedUnitaryEncodingCircuit>;

[[nodiscard]] auto create_projected_unitary_encoding(
		Eigen::MatrixXcd const& matrix,
		double hermiticity_tolerance = 1e-12)
		-> std::optional<ProjectedUnitaryEncodingCircuit>;

[[nodiscard]] auto multiply_adjoint_self(
		ProjectedUnitaryEncodingCircuit const& encoding)
		-> std::optional<ProjectedUnitaryEncodingCircuit>;

}  // namespace qsvt_tools::encoding

export namespace qsvt_tools::circuit {

std::optional<Circuit> create_gqsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		qsvt_tools::GQSVTControls const& controls,
		qsvt_tools::GQSVTPostselection requested_postselection =
				qsvt_tools::GQSVTPostselection::None,
		qsvt_tools::GQSVTStrategy strategy =
				qsvt_tools::GQSVTStrategy::Auto,
		double hermiticity_tolerance = 1e-12,
		std::function<
				std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
						Eigen::MatrixXcd const&)> block_encoding_factory = {});

std::optional<Circuit> create_gqsvt_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		qsvt_tools::GQSVTControls const& controls,
		qsvt_tools::GQSVTPostselection requested_postselection =
				qsvt_tools::GQSVTPostselection::None,
		qsvt_tools::GQSVTStrategy strategy =
				qsvt_tools::GQSVTStrategy::Auto);

/**
 * @brief Legacy unchecked GQSVT control-vector factory.
 *
 * Prefer the `GQSVTControls` overloads for new code. Raw controls are kept
 * for source compatibility and cannot state whether multiplication controls
 * encode a reduced q-polynomial or the target p-polynomial directly.
 */
std::optional<Circuit> create_gqsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		std::vector<Eigen::Matrix2cd> const& control_gates,
		qsvt_tools::GQSVTPostselection requested_postselection =
				qsvt_tools::GQSVTPostselection::None,
		qsvt_tools::GQSVTStrategy strategy =
				qsvt_tools::GQSVTStrategy::Auto,
		double hermiticity_tolerance = 1e-12,
		std::function<
				std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
						Eigen::MatrixXcd const&)> block_encoding_factory = {});

std::optional<Circuit> create_gqsvt_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<Eigen::Matrix2cd> const& control_gates,
		qsvt_tools::GQSVTPostselection requested_postselection =
				qsvt_tools::GQSVTPostselection::None,
		qsvt_tools::GQSVTStrategy strategy =
				qsvt_tools::GQSVTStrategy::Auto);

/**
 * @brief Convenience factory: build a native standard-QSVT circuit.
 */
std::optional<Circuit> create_qsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		std::vector<double> const& phases,
		double lambda = 0.0,
		std::function<
				std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
						Eigen::MatrixXcd const&)> block_encoding_factory = {});

std::optional<Circuit> create_qsvt_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<double> const& phases,
		double lambda = 0.0);

std::optional<Circuit> create_qsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		std::vector<std::pair<double, double>> const& angles,
		double lambda = 0.0,
		std::function<
				std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
						Eigen::MatrixXcd const&)> block_encoding_factory = {});

std::optional<Circuit> create_qsvt_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<std::pair<double, double>> const& angles,
		double lambda = 0.0);

}  // namespace qsvt_tools::circuit

namespace qsvt_tools::encoding::detail {

auto build_gqsvt_circuit(
		int gqsp_ancilla,
		int herm_ancilla,
		ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<Eigen::Matrix2cd> const& control_gates)
		-> std::optional<circuit::Circuit>;

auto build_gqsvt_circuit(
		int gqsp_ancilla,
		int herm_ancilla,
		block_encoding::BlockEncoding<Eigen::MatrixXcd> const& original_encoding,
		std::vector<Eigen::Matrix2cd> const& control_gates)
		-> std::optional<circuit::Circuit>;

auto build_qubitized_qsp_circuit(
		int qsp_ancilla,
		ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<std::pair<double, double>> const& angles,
		double lambda = 0.0) -> std::optional<circuit::Circuit>;

auto build_qubitized_qsp_circuit(
		int qsp_ancilla,
		block_encoding::BlockEncoding<Eigen::MatrixXcd> const& original_encoding,
		std::vector<std::pair<double, double>> const& angles,
		double lambda = 0.0) -> std::optional<circuit::Circuit>;

auto build_qubitized_qsp_circuit(
		int qsp_ancilla,
		ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<Eigen::Matrix2cd> const& control_gates)
		-> std::optional<circuit::Circuit>;

auto build_qubitized_qsp_circuit(
		int qsp_ancilla,
		block_encoding::BlockEncoding<Eigen::MatrixXcd> const& original_encoding,
		std::vector<Eigen::Matrix2cd> const& control_gates)
		-> std::optional<circuit::Circuit>;

auto build_qsvt_circuit(ProjectedUnitaryEncodingCircuit const& encoding,
                        std::vector<double> const& phases,
                        double lambda = 0.0)
		-> std::optional<circuit::Circuit>;

auto build_qsvt_circuit(
		block_encoding::BlockEncoding<Eigen::MatrixXcd> const& original_encoding,
		std::vector<double> const& phases,
		double lambda = 0.0) -> std::optional<circuit::Circuit>;

}  // namespace qsvt_tools::encoding::detail

//
// Circuit-level projected-unitary encodings used by QSVT builders.
//
module;
#include "config/eigen.hpp"

#include <functional>
#include <optional>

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

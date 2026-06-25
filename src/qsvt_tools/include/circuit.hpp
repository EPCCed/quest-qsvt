//
// Created by Erich Essmann on 06/03/2025.
//
#pragma once
#include "config/eigen.hpp"

#include <quest.h>
#include <cmath>
#include <complex>
#include <cstdint>
#include <Eigen/Eigen>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "encoding/block_encoding.hpp"
#include "gates.hpp"

namespace qsvt_tools {

enum class GQSVTPostselection : std::uint8_t {
	None,
	Odd,
	Even
};

enum class GQSVTStrategy : std::uint8_t {
	Auto,
	DirectHermitian,
	Hermitianized,
	/// Applies GQET to A†A. Controls must encode q(x)=p_even(sqrt(x)) or
	/// q(x)=p_odd(sqrt(x))/sqrt(x); odd extraction appends the final A factor.
	Multiplication
};

enum class GQSVTParity : std::uint8_t {
	None,
	Odd,
	Even
};

enum class GQSVTControlKind : std::uint8_t {
	DirectPolynomial,
	MultiplicationReduced
};

/**
 * @brief Typed GQSVT control sequence with its mathematical route contract.
 *
 * `DirectPolynomial` controls encode the target polynomial p directly.
 * `MultiplicationReduced` controls encode the reduced q-polynomial used by
 * the multiplication route, with `parity` recording whether odd or even
 * postselection restores the requested p-action.
 */
struct GQSVTControls {
	std::vector<Eigen::Matrix2cd> gates{};
	GQSVTControlKind kind = GQSVTControlKind::DirectPolynomial;
	GQSVTParity parity = GQSVTParity::None;

	[[nodiscard]] static auto direct(std::vector<Eigen::Matrix2cd> gates)
			-> GQSVTControls {
		return GQSVTControls{
				.gates = std::move(gates),
				.kind = GQSVTControlKind::DirectPolynomial,
				.parity = GQSVTParity::None,
		};
	}

	[[nodiscard]] static auto multiplication_odd(
			std::vector<Eigen::Matrix2cd> gates) -> GQSVTControls {
		return GQSVTControls{
				.gates = std::move(gates),
				.kind = GQSVTControlKind::MultiplicationReduced,
				.parity = GQSVTParity::Odd,
		};
	}

	[[nodiscard]] static auto multiplication_even(
			std::vector<Eigen::Matrix2cd> gates) -> GQSVTControls {
		return GQSVTControls{
				.gates = std::move(gates),
				.kind = GQSVTControlKind::MultiplicationReduced,
				.parity = GQSVTParity::Even,
		};
	}
};

}  // namespace qsvt_tools

namespace qsvt_tools::encoding {
struct ProjectedUnitaryEncodingCircuit;
}  // namespace qsvt_tools::encoding

namespace qsvt_tools::circuit {
/**
 * @file circuit.hpp
 * @brief Lightweight circuit container and builders for QSVT sequences.
 *
 * Exposes a simple `Circuit` that records a sequence of gate operations and
 * can apply them to a QuEST `Qureg`. Includes helpers to build a Generalised
 * QSVT (GQSVT) circuit from a block-encoding using Hermitianisation.
 */

struct LogicalSubspaceLayout {
	std::vector<int> ancilla_qubits{};
	std::vector<int> ancilla_state{};
	std::vector<int> query_qubits{};
	Eigen::MatrixXcd isometry{};

	[[nodiscard]] auto shifted(int offset) const -> LogicalSubspaceLayout;
};

struct GeneralizedCircuitLayout {
	qsvt_tools::GQSVTStrategy strategy =
			qsvt_tools::GQSVTStrategy::Hermitianized;
	qsvt_tools::GQSVTParity parity = qsvt_tools::GQSVTParity::None;
	std::vector<int> query_qubits{};
	LogicalSubspaceLayout input{};
	std::optional<LogicalSubspaceLayout> output{};

	[[nodiscard]] auto shifted(int offset) const -> GeneralizedCircuitLayout;
	[[nodiscard]] auto total_qubits() const -> int;
};

[[nodiscard]] auto embed_logical_state(LogicalSubspaceLayout const& layout,
                                       Eigen::VectorXcd const& logical_state,
                                       int total_qubits)
		-> std::optional<Eigen::VectorXcd>;

[[nodiscard]] auto extract_logical_state(Eigen::VectorXcd const& state,
                                         LogicalSubspaceLayout const& layout)
		-> std::optional<Eigen::VectorXcd>;

[[nodiscard]] auto postselect_logical_subspace(
		Qureg& qureg,
		LogicalSubspaceLayout const& layout,
		bool renormalize = false,
		double probability_tolerance = 1e-15) -> bool;

/**
 * @brief A quantum circuit represented as a sequence of gate operations
 */
class Circuit {
 public:
	Circuit() = default;

	/**
	 * @brief Append a single-qubit `R(θ, φ, λ)` rotation on `qubit`.
	 *
	 * Applies the generic Euler-style rotation parameterised by angles
	 * (θ, φ, λ). For GQSVT constructions, λ is often zero except for a
	 * global pre-rotation.
	 *
	 * @param qubit  Target qubit index in the register.
	 * @param theta  Rotation parameter θ.
	 * @param phi    Rotation parameter φ.
	 * @param lambda Optional λ (defaults to 0.0).
	 */
	void add_r_gate(int qubit, double theta, double phi, double lambda = 0.0);

	/**
	 * @brief Append a single-qubit Pauli-X gate on `qubit`.
	 *
	 * @param qubit Target qubit index in the register.
	 */
	void add_pauli_x(int qubit);
	void add_pauli_y(int qubit);
	void add_pauli_z(int qubit);

	/**
	 * @brief Append a Hadamard gate on `qubit`.
	 *
	 * @param qubit Target qubit index in the register.
	 */
	void add_hadamard(int qubit);
	void add_phase(int qubit);
	void add_t(int qubit);
	void add_cnot(int control, int target);

	void add_controlled_pauli_x(int target, std::vector<int> const& controls);
	void add_controlled_pauli_y(int target, std::vector<int> const& controls);
	void add_controlled_pauli_z(int target, std::vector<int> const& controls);
	void add_controlled_hadamard(int target, std::vector<int> const& controls);
	void add_controlled_phase(int target, std::vector<int> const& controls);
	void add_controlled_t(int target, std::vector<int> const& controls);

	void add_rotate_x(int qubit, double angle);
	void add_rotate_y(int qubit, double angle);
	void add_rotate_z(int qubit, double angle);
	void add_rotate_around_axis(int qubit,
	                            double angle,
	                            Eigen::Vector3d const& axis);
	void add_controlled_rotate_x(int target,
	                             std::vector<int> const& controls,
	                             double angle);
	void add_controlled_rotate_y(int target,
	                             std::vector<int> const& controls,
	                             double angle);
	void add_controlled_rotate_z(int target,
	                             std::vector<int> const& controls,
	                             double angle);
	void add_controlled_rotate_around_axis(int target,
	                                       std::vector<int> const& controls,
	                                       double angle,
	                                       Eigen::Vector3d const& axis);

	void add_swap(int qubit1, int qubit2);
	void add_sqrt_swap(int qubit1, int qubit2);
	void add_controlled_swap(int qubit1,
	                         int qubit2,
	                         std::vector<int> const& controls);
	void add_controlled_sqrt_swap(int qubit1,
	                              int qubit2,
	                              std::vector<int> const& controls);

	void add_phase_flip(std::vector<int> const& target_qubits);
	void add_phase_shift(int qubit, double angle);
	void add_multi_qubit_phase_shift(std::vector<int> const& target_qubits,
	                                 double angle);
	void add_phase_gadget(std::vector<int> const& target_qubits, double angle);
	void add_controlled_phase_gadget(std::vector<int> const& controls,
	                                 std::vector<int> const& target_qubits,
	                                 double angle);

	void add_pauli_string(std::string const& paulis,
	                      std::vector<int> const& target_qubits);
	void add_controlled_pauli_string(std::vector<int> const& controls,
	                                 std::string const& paulis,
	                                 std::vector<int> const& target_qubits);
	void add_pauli_gadget(std::string const& paulis,
	                      std::vector<int> const& target_qubits,
	                      double angle);
	void add_controlled_pauli_gadget(std::vector<int> const& controls,
	                                 std::string const& paulis,
	                                 std::vector<int> const& target_qubits,
	                                 double angle);

	void add_diagonal_matrix(std::vector<int> const& target_qubits,
	                         Eigen::VectorXcd const& diagonal);
	void add_controlled_diagonal_matrix(std::vector<int> const& controls,
	                                    std::vector<int> const& target_qubits,
	                                    Eigen::VectorXcd const& diagonal);
	void add_basis_projector(std::vector<int> const& target_qubits,
	                         std::vector<int> const& outcomes);

	/**
	 * @brief Append a multi-state controlled reflection on target subsystem.
	 *
	 * Applies a reflection defined by an isometry on the target subsystem
	 * when the control qubits match the given classical bit pattern
	 * `control_states`.
	 *
	 * @param control_qubits  Indices of control qubits.
	 * @param control_states  Required computational-basis states per control
	 *                        (same length as `control_qubits`).
	 * @param target_qubits   Indices defining the acted-upon subsystem.
	 * @param isometry        Matrix describing the reflection/isometry on the
	 *                        target Hilbert space. Dimensions must be
	 *                        consistent with `target_qubits`.
	 */
	void add_state_controlled_reflection(
			std::vector<int> const& control_qubits,
			std::vector<int> const& control_states,
			std::vector<int> const& target_qubits,
			Eigen::MatrixXcd const& isometry);

	/**
	 * @brief Append a multi-state controlled unitary (optionally adjoint).
	 *
	 * Applies `unitary` on the target subsystem when the control qubits match
	 * `control_states`. If `conjugate_transpose` is true, applies U† instead.
	 *
	 * @param control_qubits     Indices of control qubits.
	 * @param control_states     Required basis states per control.
	 * @param target_qubits      Indices defining the acted-upon subsystem.
	 * @param unitary            Unitary acting on the target Hilbert space.
	 * @param conjugate_transpose If true, apply the adjoint of `unitary`.
	 */
	void add_state_controlled_unitary(
			std::vector<int> const& control_qubits,
			std::vector<int> const& control_states,
			std::vector<int> const& target_qubits,
			Eigen::MatrixXcd const& unitary,
			bool conjugate_transpose = false);

	/**
	 * @brief Append an unconstrained multi-qubit unitary.
	 */
	void add_unitary(std::vector<int> const& target_qubits,
	                 Eigen::MatrixXcd const& unitary,
	                 bool conjugate_transpose = false);

	/**
	 * @brief Construct a GQSVT circuit from explicit signal-qubit controls.
	 *
	 * This lower-level overload is used when the paper-level synthesis produces
	 * exact single-qubit control matrices directly, rather than a reduced
	 * `(theta, phi, lambda)` parameterization.
	 */
	static auto build_gqsvt_circuit(
			int gqsp_ancilla,
			int herm_ancilla,
			block_encoding::BlockEncoding<Eigen::MatrixXcd> const& original_encoding,
			std::vector<Eigen::Matrix2cd> const& control_gates)
			-> std::optional<Circuit>;

	static auto build_gqsvt_circuit(
			int gqsp_ancilla,
			int herm_ancilla,
			encoding::ProjectedUnitaryEncodingCircuit const& encoding,
			std::vector<Eigen::Matrix2cd> const& control_gates)
			-> std::optional<Circuit>;

	/**
	 * @brief Construct a one-ancilla qubitized QSP/QSVT circuit.
	 *
	 * This is the native standard-QSVT path on the canonical block encoding of
	 * a general matrix: the matrix is block encoded once, qubitized with a
	 * single left-projector reflection, and driven by an ancilla carrying the
	 * GQSP/QSP control sequence.
	 */
	static auto build_qubitized_qsp_circuit(
			int qsp_ancilla,
			block_encoding::BlockEncoding<Eigen::MatrixXcd> const& original_encoding,
			std::vector<std::pair<double, double>> const& angles,
			double lambda = 0.0) -> std::optional<Circuit>;

	static auto build_qubitized_qsp_circuit(
			int qsp_ancilla,
			encoding::ProjectedUnitaryEncodingCircuit const& encoding,
			std::vector<std::pair<double, double>> const& angles,
			double lambda = 0.0) -> std::optional<Circuit>;

	/**
	 * @brief Construct a one-ancilla qubitized QSP/QSVT circuit from explicit
	 * control gates.
	 *
	 * This matches the paper-level control-unitary formulation directly and is
	 * used by the classic standard-QSVT path to avoid routing through the
	 * generalized `R(θ, φ, λ)` parameterization.
	 */
	static auto build_qubitized_qsp_circuit(
			int qsp_ancilla,
			block_encoding::BlockEncoding<Eigen::MatrixXcd> const& original_encoding,
			std::vector<Eigen::Matrix2cd> const& control_gates)
			-> std::optional<Circuit>;

	static auto build_qubitized_qsp_circuit(
			int qsp_ancilla,
			encoding::ProjectedUnitaryEncodingCircuit const& encoding,
			std::vector<Eigen::Matrix2cd> const& control_gates)
			-> std::optional<Circuit>;

	/**
	 * @brief Construct a standard-QSVT circuit from the canonical block encoding.
	 *
	 * Implements the phased alternating sequence on the canonical block
	 * encoding itself, alternating left/right projector phases with U/U† as in
	 * Definition 7 of arXiv:2302.14324.
	 */
	static auto build_qsvt_circuit(
			block_encoding::BlockEncoding<Eigen::MatrixXcd> const& original_encoding,
			std::vector<double> const& phases,
			double lambda = 0.0) -> std::optional<Circuit>;

	static auto build_qsvt_circuit(
			encoding::ProjectedUnitaryEncodingCircuit const& encoding,
			std::vector<double> const& phases,
			double lambda = 0.0) -> std::optional<Circuit>;

	/**
	 * @brief Apply all recorded operations to a QuEST quantum register.
	 *
	 * @param qureg Mutable QuEST register to transform in place.
	 */
	void apply(Qureg& qureg) const;

	/**
	 * @brief Append every operation from `other` to this circuit.
	 */
	void append(Circuit const& other);

	/**
	 * @brief Return a copy of this circuit with every referenced qubit shifted.
	 */
	[[nodiscard]] auto shifted(int offset) const -> Circuit;

	/**
	 * @brief Return a circuit controlled on the supplied classical bit pattern.
	 */
	[[nodiscard]] auto controlled(std::vector<int> const& control_qubits,
	                              std::vector<int> const& control_states) const
			-> Circuit;

	/**
	 * @brief Append `other` controlled on the supplied classical bit pattern.
	 */
	void append_controlled(Circuit const& other,
	                       std::vector<int> const& control_qubits,
	                       std::vector<int> const& control_states);

	/**
	 * @brief Number of recorded operations in the circuit.
	 */
	[[nodiscard]] auto size() const -> size_t { return operations_.size(); }

	/**
	 * @brief Human-readable textual description of the circuit.
	 */
	[[nodiscard]] std::string to_string() const;

	[[nodiscard]] auto make_controlled() const -> Circuit;

	[[nodiscard]] std::vector<gates::QuantumGate>& operations() {
		return operations_;
	}

	[[nodiscard]] std::vector<gates::QuantumGate> const& operations() const {
		return operations_;
	}

	void set_generalized_layout(GeneralizedCircuitLayout layout) {
		generalized_layout_ = std::move(layout);
	}

	[[nodiscard]] auto generalized_layout() const
			-> std::optional<GeneralizedCircuitLayout> const& {
		return generalized_layout_;
	}

 private:
	std::vector<gates::QuantumGate> operations_;
	std::optional<GeneralizedCircuitLayout> generalized_layout_{};

	[[nodiscard]] explicit Circuit(
			std::vector<gates::QuantumGate> const& operations,
			std::optional<GeneralizedCircuitLayout> generalized_layout = std::nullopt)
			: operations_(operations),
				generalized_layout_(std::move(generalized_layout)) {}
};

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

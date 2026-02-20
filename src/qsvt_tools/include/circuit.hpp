//
// Created by Erich Essmann on 06/03/2025.
//
#pragma once
#include "config/eigen.hpp"

#include <quest.h>
#include <cmath>
#include <complex>
#include <Eigen/Eigen>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "encoding/block_encoding.hpp"
#include "gates.hpp"

namespace qsvt_tools::circuit {
/**
 * @file circuit.hpp
 * @brief Lightweight circuit container and builders for QSVT sequences.
 *
 * Exposes a simple `Circuit` that records a sequence of gate operations and
 * can apply them to a QuEST `Qureg`. Includes helpers to build a Generalised
 * QSVT (GQSVT) circuit from a block-encoding using Hermitianisation.
 */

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

	/**
	 * @brief Append a Hadamard gate on `qubit`.
	 *
	 * @param qubit Target qubit index in the register.
	 */
	void add_hadamard(int qubit);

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
	void add_multi_state_controlled_reflection(
			std::vector<int> const& control_qubits,
			std::vector<int> const& control_states,
			std::vector<int> const& target_qubits,
			Eigen::MatrixXcd const& isometry);
	// TODO: Add plain qsvt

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
	void add_multi_state_controlled_unitary(
			std::vector<int> const& control_qubits,
			std::vector<int> const& control_states,
			std::vector<int> const& target_qubits,
			Eigen::MatrixXcd const& unitary,
			bool conjugate_transpose = false);

	/**
	 * @brief Construct a GQSVT circuit from a block-encoding via
	 * Hermitianisation.
	 *
	 * Performs a Hermitianisation of the provided block-encoding and emits the
	 * sequence of single-qubit rotations and controlled applications of the
	 * encoding according to the supplied angle pairs (θ_k, ψ_k). Optionally
	 * shifts the first rotation by a global λ.
	 *
	 * @param gqsp_ancilla      Index of the primary GQSP ancilla qubit.
	 * @param herm_ancilla      Index of the Hermitianisation ancilla qubit.
	 * @param original_encoding Original (non-Hermitian) block-encoding.
	 * @param angles            Vector of (θ, ψ) pairs, in application order.
	 * @param lambda            Optional first-angle phase shift.
	 * @return Circuit implementing the requested GQSVT sequence, or nullopt on
	 * failure.
	 */
	static auto build_gqsvt_circuit(
			int gqsp_ancilla,
			int herm_ancilla,
			block_encoding::BlockEncoding<Eigen::MatrixXcd> const& original_encoding,
			std::vector<std::pair<double, double>> const& angles,
			double lambda = 0.0) -> std::optional<Circuit>;

	/**
	 * @brief Apply all recorded operations to a QuEST quantum register.
	 *
	 * @param qureg Mutable QuEST register to transform in place.
	 */
	void apply(Qureg& qureg) const;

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

 private:
	std::vector<gates::QuantumGate> operations_;

	[[nodiscard]] explicit Circuit(
			std::vector<gates::QuantumGate> const& operations)
			: operations_(operations) {}
};

/**
 * @brief Convenience factory: build a GQSVT circuit from a matrix and angles.
 *
 * Creates a block-encoding from `matrix`, applies Hermitianisation, and builds
 * the GQSVT sequence for the provided angle pairs. Returns `std::nullopt` if
 * the block-encoding or validation fails.
 *
 * @param matrix   Input matrix to block-encode (padded to powers of two).
 * @param angles   Vector of (θ, ψ) angle pairs in application order.
 * @param lambda   Optional λ phase shift on the first rotation.
 * @param hermiticity_tolerance Tolerance for Hermitian checks in the build.
 * @param block_encoding_factory Optional factory used to produce the block
 *        encoding; defaults to the standard `create_block_encoding`.
 * @return Optional Circuit if construction succeeds.
 */
std::optional<Circuit> create_gqsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		std::vector<std::pair<double, double>> const& angles,
		double lambda = 0.0,
		double hermiticity_tolerance = 1e-12,
		std::function<
				std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
						Eigen::MatrixXcd const&)> block_encoding_factory = {});

}  // namespace qsvt_tools::circuit

#pragma once

#include <circuit/ir_family.hpp>

#include "config/eigen.hpp"

#include <quest.h>
#include <array>
#include <cstdint>
#include <Eigen/Eigen>
#include <string>
#include <variant>
#include <vector>

namespace qsvt_tools::gates {

/**
 * @brief Enumeration for specifying the sign convention in reflection operators
 *
 * The reflection convention determines the sign of the reflection operator:
 * - Positive: I - 2P (standard reflection)
 * - Negative: -(I - 2P) = 2P - I (negated reflection)
 */
enum class reflection_convention : std::uint8_t {
	Positive,  ///< Use the I - 2P convention
	Negative   ///< Use the 2P - I convention (negative of standard reflection)
};
/**
 * @brief Matrix representation of the GQSVT-specific single-qubit R gate.
 *
 * This is NOT a standard quantum computing R-gate. It uses a specialized
 * parameterization designed for Generalized Quantum Singular Value
 * Transformation (GQSVT) as described in Eq. C19 of the GQSVT paper.
 *
 * Matrix form:
 * R(θ,φ,λ) = [e^{i(φ+λ)}cos(θ),    e^{iφ}sin(θ)]
 *            [e^{iλ}sin(θ),        -cos(θ)      ]
 *
 * Key differences from standard gates:
 * - Uses θ directly (not θ/2 as in standard rotations)
 * - Includes three phase parameters for GQSVT flexibility
 * - The λ parameter is typically only non-zero for the first gate in a GQSVT
 * sequence
 *
 * @param theta  Rotation angle θ in radians (NOT θ/2).
 * @param phi    First phase angle φ in radians.
 * @param lambda Second phase angle λ in radians (default 0.0).
 * @return 2×2 complex matrix representing the GQSVT R gate.
 */
auto qubit_r_gate_matrix(double theta, double phi, double lambda = 0.0)
		-> Eigen::Matrix2cd;

/**
 * @brief Reflection matrix from an isometry V via the projector VV†.
 *
 * Given an isometry matrix V, creates a reflection operator based on the
 * projector VV†. The reflection can use either the positive (I - 2P) or
 * negative (2P - I) convention.
 *
 * @tparam Derived  Eigen matrix type for V.
 * @tparam Con      Reflection convention to use (default: Negative).
 * @param iso_mat   Isometry matrix V.
 * @return Matrix representing ±(I − 2 VV†) according to `Con`.
 */
template <typename Derived,
          reflection_convention Con = reflection_convention::Negative>
auto reflection_matrix(Derived const& iso_mat) {
	using MatrixType = typename Derived::PlainObject;
	auto pi_reflect = iso_mat * iso_mat.adjoint();
	auto dim = pi_reflect.rows();

	if constexpr (Con == reflection_convention::Positive) {
		return (MatrixType::Identity(dim, dim) - 2 * pi_reflect).eval();
	} else {
		return (-(MatrixType::Identity(dim, dim) - 2 * pi_reflect)).eval();
	}
}

// Quantum gate types
/**
 * @brief Enumerates supported gate kinds in this library.
 */
enum class GateType {
	Identity,
	PauliX,
	PauliY,
	PauliZ,
	Hadamard,
	Phase,     // S gate
	TGate,     // T gate
	Rotation,  // General rotation R(θ, φ, λ)
	RotateX,
	RotateY,
	RotateZ,
	RotateAroundAxis,
	Swap,
	SqrtSwap,
	PhaseShift,
	PhaseFlip,
	PhaseGadget,
	MultiQubitPhaseShift,
	MultiQubitPhaseFlip,
	PauliString,
	PauliGadget,
	DiagonalMatrix,
	BasisProjector,
	Measurement,
	Reset,
	//-- Controlled versions of gates
	CNOT,
	CX,
	CY,
	CZ,
	Toffoli,
	ControlledHaddamard,
	ControlledHadamard = ControlledHaddamard,
	ControlledPhase,
	ControlledT,
	ControlledRotation,
	ControlledRotateX,
	ControlledRotateY,
	ControlledRotateZ,
	ControlledRotateAroundAxis,
	ControlledSwap,
	ControlledSqrtSwap,
	ControlledPauliString,
	ControlledPauliGadget,
	ControlledPhaseGadget,
	ControlledDiagonalMatrix,
	LogicalSubspaceProjector,
	ProjectorPhase,
	ProjectorReflection,
	MultiStateControlledReflection,
	MultiStateControlledUnitary,
	Unknown
};

/**
 * @brief Base for gate operations storing type and target qubits.
 */
struct GateOperation {
	GateType type_ = GateType::Unknown;
	std::vector<int> target_qubits_{};

	/**
	 * @brief Apply this gate operation to the given quantum register.
	 */
	template <typename Self>
	void apply(this Self& self, Qureg& qureg) {
		self.apply_impl(qureg);
	}

	/**
	 * @brief Create a textual description of this gate operation.
	 */
	template <typename Self>
	auto to_string(this Self& self) -> std::string {
		return self.to_string_impl();
	}

	[[nodiscard]] auto target_qubits() const -> std::vector<int> {
		return target_qubits_;
	}
};

/**
 * @brief Base for gates with one or more control qubits.
 */
struct ControlledGateOperation : GateOperation {
	std::vector<int> control_qubits_;

	[[nodiscard]] auto control_qubits() const -> std::vector<int> {
		return control_qubits_;
	}
};
}  // namespace qsvt_tools::gates

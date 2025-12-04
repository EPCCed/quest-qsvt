//
// Gate definitions and helpers used by QSVT/GQSVT circuits.
//
#pragma once
#include "config/eigen.hpp"

#include <quest.h>
#include <cstdint>
#include <Eigen/Eigen>
#include <variant>

/**
 * @file gates.hpp
 * @brief Gate operations and utilities used by QSVT/GQSVT circuits.
 *
 * Defines lightweight gate operation types that record targets, controls and
 * parameters, and know how to apply themselves to a QuEST `Qureg`. These are
 * used by the `circuit` module to assemble and execute QSVT/GQSVT sequences.
 */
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
}  // namespace qsvt_tools::gates

namespace qsvt_tools::gates {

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
	Measurement,
	Reset,
	//-- Controlled versions of gates
	CNOT,
	CX,
	CY,
	CZ,
	Toffoli,
	ControlledHaddamard,
	ControlledPhase,
	ControlledT,
	ControlledRotation,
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

/**
 * @brief R-gate operation on a single qubit
 */
class RGateOperation : public GateOperation {
 public:
	RGateOperation(int qubit, double theta, double phi, double lambda = 0.0)
			: GateOperation{.type_ = GateType::Rotation, .target_qubits_ = {qubit}},
				theta_(theta),
				phi_(phi),
				lambda_(lambda) {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto theta() const -> double { return theta_; }
	[[nodiscard]] auto phi() const -> double { return phi_; }
	[[nodiscard]] auto lambda() const -> double { return lambda_; }

 private:
	double theta_;
	double phi_;
	double lambda_ = 0.0;
};

/**
 * @brief Pauli-X gate operation on a single qubit.
 */
class PauliXOperation : public GateOperation {
 public:
	explicit PauliXOperation(int qubit)
			: GateOperation{.type_ = GateType::PauliX, .target_qubits_ = {qubit}} {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
};

/**
 * @brief Pauli-Y gate operation on a single qubit.
 */
class PauliYOperation : public GateOperation {
 public:
	explicit PauliYOperation(int qubit)
			: GateOperation{.type_ = GateType::PauliY, .target_qubits_ = {qubit}} {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
};

/**
 * @brief Pauli-Z gate operation on a single qubit.
 */
class PauliZOperation : public GateOperation {
 public:
	explicit PauliZOperation(int qubit)
			: GateOperation{.type_ = GateType::PauliZ, .target_qubits_ = {qubit}} {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
};

/**
 * @brief Hadamard gate operation on a single qubit.
 */
class HadamardOperation : public GateOperation {
 public:
	explicit HadamardOperation(int qubit)
			: GateOperation{.type_ = GateType::Hadamard, .target_qubits_ = {qubit}} {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
};

/**
 * @brief Phase (S) gate operation on a single qubit.
 */
class PhaseOperation : public GateOperation {
 public:
	explicit PhaseOperation(int qubit)
			: GateOperation{.type_ = GateType::Phase, .target_qubits_ = {qubit}} {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
};

/**
 * @brief T gate operation on a single qubit.
 */
class TGateOperation : public GateOperation {
 public:
	explicit TGateOperation(int qubit)
			: GateOperation{.type_ = GateType::TGate, .target_qubits_ = {qubit}} {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
};

/**
 * @brief Controlled-NOT (CNOT) operation with one control and one target.
 */
class CNOTOperation : public ControlledGateOperation {
 public:
	explicit CNOTOperation(int target, int control)
			: ControlledGateOperation{
						GateOperation{.type_ = GateType::CNOT, .target_qubits_ = {target}},
						{control}} {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
};

/**
 * @brief Multi-state controlled reflection operation.
 *
 * Applies the reflection defined by the provided isometry when the control
 * qubits match the specified classical bit pattern.
 */
class MultiStateControlledReflectionOperation : public ControlledGateOperation {
 public:
	MultiStateControlledReflectionOperation(
			std::vector<int> const& control_qubits,
			std::vector<int> const& control_states,
			std::vector<int> const& target_qubits,
			Eigen::MatrixXcd isometry)
			: ControlledGateOperation{GateOperation{
																		.type_ = GateType::
																				MultiStateControlledReflection,
																		.target_qubits_ = target_qubits},
	                              control_qubits},
				control_states_(control_states),
				isometry_(std::move(isometry)) {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto control_states() const -> std::vector<int> {
		return control_states_;
	}
	[[nodiscard]] auto isometry() const -> Eigen::MatrixXcd { return isometry_; }

 private:
	std::vector<int> control_states_;
	Eigen::MatrixXcd isometry_;
};

/**
 * @brief Multi-state controlled unitary operation (optionally adjoint).
 */
class MultiStateControlledUnitaryOperation : public ControlledGateOperation {
 public:
	MultiStateControlledUnitaryOperation(std::vector<int> const& control_qubits,
	                                     std::vector<int> const& control_states,
	                                     std::vector<int> const& target_qubits,
	                                     Eigen::MatrixXcd const& unitary,
	                                     bool conjugate_transpose = false)
			: ControlledGateOperation{GateOperation{
																		.type_ =
																				GateType::MultiStateControlledUnitary,
																		.target_qubits_ = target_qubits},
	                              control_qubits},
				control_states_(control_states),
				unitary_(unitary),
				conjugate_transpose_(conjugate_transpose) {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto control_states() const -> std::vector<int> {
		return control_states_;
	}
	[[nodiscard]] auto unitary() const -> Eigen::MatrixXcd { return unitary_; }
	[[nodiscard]] auto conjugate_transpose() const -> bool {
		return conjugate_transpose_;
	}

 private:
	std::vector<int> control_states_;
	Eigen::MatrixXcd unitary_;
	bool conjugate_transpose_;
};

// TODO: add adjoint option and check
// TODO: compress repeated unitary

class ControlledRGateOperation : public ControlledGateOperation {
 public:
	explicit ControlledRGateOperation(int target,
	                                  std::vector<int> controls,
	                                  double theta,
	                                  double phi,
	                                  double lambda = 0.0)
			: ControlledGateOperation{GateOperation{
																		.type_ = GateType::ControlledRotation,
																		.target_qubits_ = {target}},
	                              {controls}},
				theta_{theta},
				phi_{phi},
				lambda_{lambda} {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] double theta() const { return theta_; }
	[[nodiscard]] double phi() const { return phi_; }
	[[nodiscard]] double lambda() const { return lambda_; }

 private:
	double theta_;
	double phi_;
	double lambda_ = 0.0;
};

class ControlledPauliXOperation : public ControlledGateOperation {
 public:
	explicit ControlledPauliXOperation(int qubit, std::vector<int> controls)
			: ControlledGateOperation{
						GateOperation{.type_ = GateType::PauliX, .target_qubits_ = {qubit}},
						{controls}} {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
};

/**
 * @brief Type-erased container for supported gate operations.
 */
using QuantumGate = std::variant<RGateOperation,
                                 PauliXOperation,
																 HadamardOperation,
                                 MultiStateControlledReflectionOperation,
                                 MultiStateControlledUnitaryOperation,
                                 ControlledRGateOperation,
                                 ControlledPauliXOperation>;
}  // namespace qsvt_tools::gates

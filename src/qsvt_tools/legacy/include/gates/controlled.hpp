#pragma once

#include <circuit/ir_family.hpp>

#include "gates/base.hpp"
#include "matrix_payload.hpp"

namespace qsvt_tools::gates {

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

class ControlledPauliYOperation : public ControlledGateOperation {
 public:
	explicit ControlledPauliYOperation(int qubit, std::vector<int> controls)
			: ControlledGateOperation{
						GateOperation{.type_ = GateType::CY, .target_qubits_ = {qubit}},
						std::move(controls)} {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
};

class ControlledPauliZOperation : public ControlledGateOperation {
 public:
	explicit ControlledPauliZOperation(int qubit, std::vector<int> controls)
			: ControlledGateOperation{
						GateOperation{.type_ = GateType::CZ, .target_qubits_ = {qubit}},
						std::move(controls)} {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
};

class ControlledHadamardOperation : public ControlledGateOperation {
 public:
	explicit ControlledHadamardOperation(int qubit, std::vector<int> controls)
			: ControlledGateOperation{
						GateOperation{.type_ = GateType::ControlledHadamard,
	                        .target_qubits_ = {qubit}},
						std::move(controls)} {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
};

class ControlledPhaseOperation : public ControlledGateOperation {
 public:
	explicit ControlledPhaseOperation(int qubit, std::vector<int> controls)
			: ControlledGateOperation{
						GateOperation{.type_ = GateType::ControlledPhase,
	                        .target_qubits_ = {qubit}},
						std::move(controls)} {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
};

class ControlledTGateOperation : public ControlledGateOperation {
 public:
	explicit ControlledTGateOperation(int qubit, std::vector<int> controls)
			: ControlledGateOperation{GateOperation{.type_ = GateType::ControlledT,
	                                            .target_qubits_ = {qubit}},
	                              std::move(controls)} {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
};

class ControlledRotateXOperation : public ControlledGateOperation {
 public:
	ControlledRotateXOperation(int qubit, std::vector<int> controls, double angle)
			: ControlledGateOperation{
						GateOperation{.type_ = GateType::ControlledRotateX,
	                        .target_qubits_ = {qubit}},
						std::move(controls)},
				angle_(angle) {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto angle() const -> double { return angle_; }

 private:
	double angle_;
};

class ControlledRotateYOperation : public ControlledGateOperation {
 public:
	ControlledRotateYOperation(int qubit, std::vector<int> controls, double angle)
			: ControlledGateOperation{
						GateOperation{.type_ = GateType::ControlledRotateY,
	                        .target_qubits_ = {qubit}},
						std::move(controls)},
				angle_(angle) {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto angle() const -> double { return angle_; }

 private:
	double angle_;
};

class ControlledRotateZOperation : public ControlledGateOperation {
 public:
	ControlledRotateZOperation(int qubit, std::vector<int> controls, double angle)
			: ControlledGateOperation{
						GateOperation{.type_ = GateType::ControlledRotateZ,
	                        .target_qubits_ = {qubit}},
						std::move(controls)},
				angle_(angle) {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto angle() const -> double { return angle_; }

 private:
	double angle_;
};

class ControlledAxisRotationOperation : public ControlledGateOperation {
 public:
	ControlledAxisRotationOperation(int qubit,
	                                std::vector<int> controls,
	                                double angle,
	                                Eigen::Vector3d axis)
			: ControlledGateOperation{
						GateOperation{.type_ = GateType::ControlledRotateAroundAxis,
	                        .target_qubits_ = {qubit}},
						std::move(controls)},
				angle_(angle),
				axis_(std::move(axis)) {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto angle() const -> double { return angle_; }
	[[nodiscard]] auto axis() const -> Eigen::Vector3d const& { return axis_; }

 private:
	double angle_;
	Eigen::Vector3d axis_;
};

class ControlledSwapOperation : public ControlledGateOperation {
 public:
	ControlledSwapOperation(int qubit1, int qubit2, std::vector<int> controls)
			: ControlledGateOperation{
						GateOperation{.type_ = GateType::ControlledSwap,
	                        .target_qubits_ = {qubit1, qubit2}},
						std::move(controls)} {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
};

class ControlledSqrtSwapOperation : public ControlledGateOperation {
 public:
	ControlledSqrtSwapOperation(int qubit1, int qubit2, std::vector<int> controls)
			: ControlledGateOperation{
						GateOperation{.type_ = GateType::ControlledSqrtSwap,
	                        .target_qubits_ = {qubit1, qubit2}},
						std::move(controls)} {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
};

/**
 * @brief Multi-state controlled reflection operation.
 *
 * Applies the reflection defined by the provided isometry when the control
 * qubits match the specified classical bit pattern.
 */
class StateControlledReflectionOperation : public ControlledGateOperation {
 public:
	StateControlledReflectionOperation(std::vector<int> const& control_qubits,
	                                   std::vector<int> const& control_states,
	                                   std::vector<int> const& target_qubits,
	                                   Eigen::MatrixXcd isometry)
			: StateControlledReflectionOperation(
						control_qubits,
						control_states,
						target_qubits,
						std::make_shared<circuit::MatrixPayload const>(
								circuit::MatrixPayload{std::move(isometry)})) {}

	StateControlledReflectionOperation(std::vector<int> const& control_qubits,
	                                   std::vector<int> const& control_states,
	                                   std::vector<int> const& target_qubits,
	                                   circuit::MatrixPayloadHandle isometry)
			: ControlledGateOperation{
						GateOperation{.type_ = GateType::MultiStateControlledReflection,
	                        .target_qubits_ = target_qubits},
						control_qubits},
				control_states_(control_states),
				isometry_(std::move(isometry)) {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto control_states() const -> std::vector<int> {
		return control_states_;
	}
	[[nodiscard]] auto isometry() const -> Eigen::MatrixXcd const& {
		return isometry_->value;
	}
	[[nodiscard]] auto matrix_payload() const
			-> circuit::MatrixPayloadHandle const& {
		return isometry_;
	}

 private:
	std::vector<int> control_states_;
	circuit::MatrixPayloadHandle isometry_;
};

/**
 * @brief Multi-state controlled unitary operation (optionally adjoint).
 */
class StateControlledUnitaryOperation : public ControlledGateOperation {
 public:
	StateControlledUnitaryOperation(std::vector<int> const& control_qubits,
	                                std::vector<int> const& control_states,
	                                std::vector<int> const& target_qubits,
	                                Eigen::MatrixXcd const& unitary,
	                                bool conjugate_transpose = false)
			: StateControlledUnitaryOperation(
						control_qubits,
						control_states,
						target_qubits,
						std::make_shared<circuit::MatrixPayload const>(
								circuit::MatrixPayload{unitary}),
						conjugate_transpose) {}

	StateControlledUnitaryOperation(std::vector<int> const& control_qubits,
	                                std::vector<int> const& control_states,
	                                std::vector<int> const& target_qubits,
	                                circuit::MatrixPayloadHandle unitary,
	                                bool conjugate_transpose = false)
			: ControlledGateOperation{
						GateOperation{.type_ = GateType::MultiStateControlledUnitary,
	                        .target_qubits_ = target_qubits},
						control_qubits},
				control_states_(control_states),
				unitary_(std::move(unitary)),
				conjugate_transpose_(conjugate_transpose) {}

	void apply_impl(Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto control_states() const -> std::vector<int> {
		return control_states_;
	}
	[[nodiscard]] auto unitary() const -> Eigen::MatrixXcd const& {
		return unitary_->value;
	}
	[[nodiscard]] auto matrix_payload() const
			-> circuit::MatrixPayloadHandle const& {
		return unitary_;
	}
	[[nodiscard]] auto conjugate_transpose() const -> bool {
		return conjugate_transpose_;
	}

 private:
	std::vector<int> control_states_;
	circuit::MatrixPayloadHandle unitary_;
	bool conjugate_transpose_;
};

class ControlledRGateOperation : public ControlledGateOperation {
 public:
	explicit ControlledRGateOperation(int target,
	                                  std::vector<int> controls,
	                                  double theta,
	                                  double phi,
	                                  double lambda = 0.0)
			: ControlledGateOperation{
						GateOperation{.type_ = GateType::ControlledRotation,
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
}  // namespace qsvt_tools::gates

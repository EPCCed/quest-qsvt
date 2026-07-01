module;
#include <Eigen/Dense>

export module qsvt.tools.gates:single_qubit;
import :base;
import quest;

export namespace qsvt_tools::gates {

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

	void apply_impl(quest::Qureg& qureg) const;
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

	void apply_impl(quest::Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
};

/**
 * @brief Pauli-Y gate operation on a single qubit.
 */
class PauliYOperation : public GateOperation {
 public:
	explicit PauliYOperation(int qubit)
			: GateOperation{.type_ = GateType::PauliY, .target_qubits_ = {qubit}} {}

	void apply_impl(quest::Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
};

/**
 * @brief Pauli-Z gate operation on a single qubit.
 */
class PauliZOperation : public GateOperation {
 public:
	explicit PauliZOperation(int qubit)
			: GateOperation{.type_ = GateType::PauliZ, .target_qubits_ = {qubit}} {}

	void apply_impl(quest::Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
};

/**
 * @brief Hadamard gate operation on a single qubit.
 */
class HadamardOperation : public GateOperation {
 public:
	explicit HadamardOperation(int qubit)
			: GateOperation{.type_ = GateType::Hadamard, .target_qubits_ = {qubit}} {}

	void apply_impl(quest::Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
};

/**
 * @brief Phase (S) gate operation on a single qubit.
 */
class PhaseOperation : public GateOperation {
 public:
	explicit PhaseOperation(int qubit)
			: GateOperation{.type_ = GateType::Phase, .target_qubits_ = {qubit}} {}

	void apply_impl(quest::Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
};

/**
 * @brief T gate operation on a single qubit.
 */
class TGateOperation : public GateOperation {
 public:
	explicit TGateOperation(int qubit)
			: GateOperation{.type_ = GateType::TGate, .target_qubits_ = {qubit}} {}

	void apply_impl(quest::Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
};

class RotateXOperation : public GateOperation {
 public:
	RotateXOperation(int qubit, double angle)
			: GateOperation{.type_ = GateType::RotateX, .target_qubits_ = {qubit}},
				angle_(angle) {}

	void apply_impl(quest::Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto angle() const -> double { return angle_; }

 private:
	double angle_;
};

class RotateYOperation : public GateOperation {
 public:
	RotateYOperation(int qubit, double angle)
			: GateOperation{.type_ = GateType::RotateY, .target_qubits_ = {qubit}},
				angle_(angle) {}

	void apply_impl(quest::Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto angle() const -> double { return angle_; }

 private:
	double angle_;
};

class RotateZOperation : public GateOperation {
 public:
	RotateZOperation(int qubit, double angle)
			: GateOperation{.type_ = GateType::RotateZ, .target_qubits_ = {qubit}},
				angle_(angle) {}

	void apply_impl(quest::Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto angle() const -> double { return angle_; }

 private:
	double angle_;
};

class RotateAroundAxisOperation : public GateOperation {
 public:
	RotateAroundAxisOperation(int qubit, double angle, Eigen::Vector3d axis)
			: GateOperation{.type_ = GateType::RotateAroundAxis,
			                .target_qubits_ = {qubit}},
				angle_(angle),
				axis_(std::move(axis)) {}

	void apply_impl(quest::Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto angle() const -> double { return angle_; }
	[[nodiscard]] auto axis() const -> Eigen::Vector3d const& { return axis_; }

 private:
	double angle_;
	Eigen::Vector3d axis_;
};

class SwapOperation : public GateOperation {
 public:
	SwapOperation(int qubit1, int qubit2)
			: GateOperation{.type_ = GateType::Swap,
			                .target_qubits_ = {qubit1, qubit2}} {}

	void apply_impl(quest::Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
};

class SqrtSwapOperation : public GateOperation {
 public:
	SqrtSwapOperation(int qubit1, int qubit2)
			: GateOperation{.type_ = GateType::SqrtSwap,
			                .target_qubits_ = {qubit1, qubit2}} {}

	void apply_impl(quest::Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
};
}  // namespace qsvt_tools::gates

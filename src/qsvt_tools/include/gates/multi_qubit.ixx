module;
#include <Eigen/Dense>

export module qsvt.tools.gates:multi_qubits;
import :base;
import quest;


export namespace qsvt_tools::gates {

class MultiQubitPhaseFlipOperation : public GateOperation {
 public:
	explicit MultiQubitPhaseFlipOperation(std::vector<int> target_qubits)
			: GateOperation{.type_ = GateType::MultiQubitPhaseFlip,
			                .target_qubits_ = std::move(target_qubits)} {}

	void apply_impl(quest::Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;
};

class MultiQubitPhaseShiftOperation : public GateOperation {
 public:
	MultiQubitPhaseShiftOperation(std::vector<int> target_qubits, double angle)
			: GateOperation{.type_ = GateType::MultiQubitPhaseShift,
			                .target_qubits_ = std::move(target_qubits)},
				angle_(angle) {}

	void apply_impl(quest::Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto angle() const -> double { return angle_; }

 private:
	double angle_;
};

class PhaseGadgetOperation : public GateOperation {
 public:
	PhaseGadgetOperation(std::vector<int> target_qubits, double angle)
			: GateOperation{.type_ = GateType::PhaseGadget,
			                .target_qubits_ = std::move(target_qubits)},
				angle_(angle) {}

	void apply_impl(quest::Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto angle() const -> double { return angle_; }

 private:
	double angle_;
};

class ControlledPhaseGadgetOperation : public ControlledGateOperation {
 public:
	ControlledPhaseGadgetOperation(std::vector<int> controls,
	                               std::vector<int> target_qubits,
	                               double angle)
			: ControlledGateOperation{
						GateOperation{.type_ = GateType::ControlledPhaseGadget,
						              .target_qubits_ = std::move(target_qubits)},
						std::move(controls)},
				angle_(angle) {}

	void apply_impl(quest::Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto angle() const -> double { return angle_; }

 private:
	double angle_;
};

class PauliStringOperation : public GateOperation {
 public:
	PauliStringOperation(std::string paulis, std::vector<int> target_qubits)
			: GateOperation{.type_ = GateType::PauliString,
			                .target_qubits_ = std::move(target_qubits)},
				paulis_(std::move(paulis)) {}

	void apply_impl(quest::Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto paulis() const -> std::string const& { return paulis_; }

 private:
	std::string paulis_;
};

class ControlledPauliStringOperation : public ControlledGateOperation {
 public:
	ControlledPauliStringOperation(std::vector<int> controls,
	                               std::string paulis,
	                               std::vector<int> target_qubits)
			: ControlledGateOperation{
						GateOperation{.type_ = GateType::ControlledPauliString,
						              .target_qubits_ = std::move(target_qubits)},
						std::move(controls)},
				paulis_(std::move(paulis)) {}

	void apply_impl(quest::Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto paulis() const -> std::string const& { return paulis_; }

 private:
	std::string paulis_;
};

class PauliGadgetOperation : public GateOperation {
 public:
	PauliGadgetOperation(std::string paulis,
	                     std::vector<int> target_qubits,
	                     double angle)
			: GateOperation{.type_ = GateType::PauliGadget,
			                .target_qubits_ = std::move(target_qubits)},
				paulis_(std::move(paulis)),
				angle_(angle) {}

	void apply_impl(quest::Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto paulis() const -> std::string const& { return paulis_; }
	[[nodiscard]] auto angle() const -> double { return angle_; }

 private:
	std::string paulis_;
	double angle_;
};

class ControlledPauliGadgetOperation : public ControlledGateOperation {
 public:
	ControlledPauliGadgetOperation(std::vector<int> controls,
	                               std::string paulis,
	                               std::vector<int> target_qubits,
	                               double angle)
			: ControlledGateOperation{
						GateOperation{.type_ = GateType::ControlledPauliGadget,
						              .target_qubits_ = std::move(target_qubits)},
						std::move(controls)},
				paulis_(std::move(paulis)),
				angle_(angle) {}

	void apply_impl(quest::Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto paulis() const -> std::string const& { return paulis_; }
	[[nodiscard]] auto angle() const -> double { return angle_; }

 private:
	std::string paulis_;
	double angle_;
};

class DiagonalMatrixOperation : public GateOperation {
 public:
	DiagonalMatrixOperation(std::vector<int> target_qubits, Eigen::VectorXcd diagonal)
			: GateOperation{.type_ = GateType::DiagonalMatrix,
			                .target_qubits_ = std::move(target_qubits)},
				diagonal_(std::move(diagonal)) {}

	void apply_impl(quest::Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto diagonal() const -> Eigen::VectorXcd const& {
		return diagonal_;
	}

 private:
	Eigen::VectorXcd diagonal_;
};

class ControlledDiagonalMatrixOperation : public ControlledGateOperation {
 public:
	ControlledDiagonalMatrixOperation(std::vector<int> controls,
	                                  std::vector<int> target_qubits,
	                                  Eigen::VectorXcd diagonal)
			: ControlledGateOperation{
						GateOperation{.type_ = GateType::ControlledDiagonalMatrix,
						              .target_qubits_ = std::move(target_qubits)},
						std::move(controls)},
				diagonal_(std::move(diagonal)) {}

	void apply_impl(quest::Qureg& qureg) const;
	[[nodiscard]] auto to_string_impl() const -> std::string;

	[[nodiscard]] auto diagonal() const -> Eigen::VectorXcd const& {
		return diagonal_;
	}

 private:
	Eigen::VectorXcd diagonal_;
};
}  // namespace qsvt_tools::gates

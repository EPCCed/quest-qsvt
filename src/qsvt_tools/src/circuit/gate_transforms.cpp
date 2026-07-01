module;
#include "config/eigen.hpp"

#include <expected>

#include <Eigen/Dense>
#include <spdlog/spdlog.h>
#include <range/v3/range/conversion.hpp>
#include <range/v3/view/transform.hpp>

module qsvt.tools.circuit;
import :core;
import :utils;
import :impl;
import quest;

namespace qsvt_tools::circuit {
using namespace detail;

// Implement Circuit methods
void Circuit::add_r_gate(int qubit, double theta, double phi, double lambda) {
	operations_.emplace_back(gates::RGateOperation(qubit, theta, phi, lambda));
}

void Circuit::add_pauli_x(int qubit) {
	operations_.emplace_back(gates::PauliXOperation(qubit));
}

void Circuit::add_pauli_y(int qubit) {
	operations_.emplace_back(gates::PauliYOperation(qubit));
}

void Circuit::add_pauli_z(int qubit) {
	operations_.emplace_back(gates::PauliZOperation(qubit));
}

void Circuit::add_hadamard(int qubit) {
	operations_.emplace_back(gates::HadamardOperation(qubit));
}

void Circuit::add_phase(int qubit) {
	operations_.emplace_back(gates::PhaseOperation(qubit));
}

void Circuit::add_t(int qubit) {
	operations_.emplace_back(gates::TGateOperation(qubit));
}

void Circuit::add_cnot(int control, int target) {
	operations_.emplace_back(gates::CNOTOperation(target, control));
}

void Circuit::add_controlled_pauli_x(int target,
                                     std::vector<int> const& controls) {
	operations_.emplace_back(
			gates::ControlledPauliXOperation(target, controls));
}

void Circuit::add_controlled_pauli_y(int target,
                                     std::vector<int> const& controls) {
	operations_.emplace_back(
			gates::ControlledPauliYOperation(target, controls));
}

void Circuit::add_controlled_pauli_z(int target,
                                     std::vector<int> const& controls) {
	operations_.emplace_back(
			gates::ControlledPauliZOperation(target, controls));
}

void Circuit::add_controlled_hadamard(int target,
                                      std::vector<int> const& controls) {
	operations_.emplace_back(
			gates::ControlledHadamardOperation(target, controls));
}

void Circuit::add_controlled_phase(int target,
                                   std::vector<int> const& controls) {
	operations_.emplace_back(
			gates::ControlledPhaseOperation(target, controls));
}

void Circuit::add_controlled_t(int target,
                               std::vector<int> const& controls) {
	operations_.emplace_back(gates::ControlledTGateOperation(target, controls));
}

void Circuit::add_rotate_x(int qubit, double angle) {
	operations_.emplace_back(gates::RotateXOperation(qubit, angle));
}

void Circuit::add_rotate_y(int qubit, double angle) {
	operations_.emplace_back(gates::RotateYOperation(qubit, angle));
}

void Circuit::add_rotate_z(int qubit, double angle) {
	operations_.emplace_back(gates::RotateZOperation(qubit, angle));
}

void Circuit::add_rotate_around_axis(int qubit,
                                     double angle,
                                     Eigen::Vector3d const& axis) {
	operations_.emplace_back(
			gates::RotateAroundAxisOperation(qubit, angle, axis));
}

void Circuit::add_controlled_rotate_x(int target,
                                      std::vector<int> const& controls,
                                      double angle) {
	operations_.emplace_back(
			gates::ControlledRotateXOperation(target, controls, angle));
}

void Circuit::add_controlled_rotate_y(int target,
                                      std::vector<int> const& controls,
                                      double angle) {
	operations_.emplace_back(
			gates::ControlledRotateYOperation(target, controls, angle));
}

void Circuit::add_controlled_rotate_z(int target,
                                      std::vector<int> const& controls,
                                      double angle) {
	operations_.emplace_back(
			gates::ControlledRotateZOperation(target, controls, angle));
}

void Circuit::add_controlled_rotate_around_axis(
		int target,
		std::vector<int> const& controls,
		double angle,
		Eigen::Vector3d const& axis) {
	operations_.emplace_back(gates::ControlledAxisRotation(
			target, controls, angle, axis));
}

void Circuit::add_swap(int qubit1, int qubit2) {
	operations_.emplace_back(gates::SwapOperation(qubit1, qubit2));
}

void Circuit::add_sqrt_swap(int qubit1, int qubit2) {
	operations_.emplace_back(gates::SqrtSwapOperation(qubit1, qubit2));
}

void Circuit::add_controlled_swap(int qubit1,
                                  int qubit2,
                                  std::vector<int> const& controls) {
	operations_.emplace_back(
			gates::ControlledSwapOperation(qubit1, qubit2, controls));
}

void Circuit::add_controlled_sqrt_swap(
		int qubit1,
		int qubit2,
		std::vector<int> const& controls) {
	operations_.emplace_back(
			gates::ControlledSqrtSwapOperation(qubit1, qubit2, controls));
}

void Circuit::add_phase_flip(std::vector<int> const& target_qubits) {
	operations_.emplace_back(
			gates::MultiQubitPhaseFlipOperation(target_qubits));
}

void Circuit::add_phase_shift(int qubit, double angle) {
	operations_.emplace_back(
			gates::MultiQubitPhaseShiftOperation({qubit}, angle));
}

void Circuit::add_multi_qubit_phase_shift(
		std::vector<int> const& target_qubits,
		double angle) {
	operations_.emplace_back(
			gates::MultiQubitPhaseShiftOperation(target_qubits, angle));
}

void Circuit::add_phase_gadget(std::vector<int> const& target_qubits,
                               double angle) {
	operations_.emplace_back(gates::PhaseGadgetOperation(target_qubits, angle));
}

void Circuit::add_controlled_phase_gadget(
		std::vector<int> const& controls,
		std::vector<int> const& target_qubits,
		double angle) {
	operations_.emplace_back(gates::ControlledPhaseGadgetOperation(
			controls, target_qubits, angle));
}

void Circuit::add_pauli_string(std::string const& paulis,
                               std::vector<int> const& target_qubits) {
	operations_.emplace_back(
			gates::PauliStringOperation(paulis, target_qubits));
}

void Circuit::add_controlled_pauli_string(
		std::vector<int> const& controls,
		std::string const& paulis,
		std::vector<int> const& target_qubits) {
	operations_.emplace_back(gates::ControlledPauliStringOperation(
			controls, paulis, target_qubits));
}

void Circuit::add_pauli_gadget(std::string const& paulis,
                               std::vector<int> const& target_qubits,
                               double angle) {
	operations_.emplace_back(
			gates::PauliGadgetOperation(paulis, target_qubits, angle));
}

void Circuit::add_controlled_pauli_gadget(
		std::vector<int> const& controls,
		std::string const& paulis,
		std::vector<int> const& target_qubits,
		double angle) {
	operations_.emplace_back(gates::ControlledPauliGadgetOperation(
			controls, paulis, target_qubits, angle));
}

void Circuit::add_diagonal_matrix(std::vector<int> const& target_qubits,
                                  Eigen::VectorXcd const& diagonal) {
	operations_.emplace_back(
			gates::DiagonalMatrixOperation(target_qubits, diagonal));
}

void Circuit::add_controlled_diagonal_matrix(
		std::vector<int> const& controls,
		std::vector<int> const& target_qubits,
		Eigen::VectorXcd const& diagonal) {
	operations_.emplace_back(gates::ControlledDiagonalMatrixOperation(
			controls, target_qubits, diagonal));
}

void Circuit::add_basis_projector(std::vector<int> const& target_qubits,
                                  std::vector<int> const& outcomes) {
	operations_.emplace_back(
			gates::BasisProjectorOperation(target_qubits, outcomes));
}

void Circuit::add_state_controlled_reflection(
		std::vector<int> const& control_qubits,
		std::vector<int> const& control_states,
		std::vector<int> const& target_qubits,
		Eigen::MatrixXcd const& isometry) {
	operations_.emplace_back(gates::StateControlledReflectionOp(
			control_qubits, control_states, target_qubits, isometry));
}

void Circuit::add_state_controlled_unitary(
		std::vector<int> const& control_qubits,
		std::vector<int> const& control_states,
		std::vector<int> const& target_qubits,
		Eigen::MatrixXcd const& unitary,
		bool conjugate_transpose) {
	operations_.emplace_back(gates::StateControlledUnitaryOp(
			control_qubits, control_states, target_qubits, unitary,
			conjugate_transpose));
}

void Circuit::add_unitary(std::vector<int> const& target_qubits,
                          Eigen::MatrixXcd const& unitary,
                          bool conjugate_transpose) {
	add_state_controlled_unitary({}, {}, target_qubits, unitary,
	                             conjugate_transpose);
}

void Circuit::append(Circuit const& other) {
	operations_.insert(operations_.end(), other.operations_.begin(),
	                   other.operations_.end());
}

auto Circuit::shifted(int offset) const -> Circuit {
	std::vector<gates::QuantumGate> shifted_operations;
	shifted_operations.reserve(operations_.size());
	for (auto const& op : operations_) {
		shifted_operations.push_back(shifted_gate(op, offset));
	}
	return Circuit{
			shifted_operations,
			gqsvt_layout_ ? std::optional<GQSVTLayout>{
					gqsvt_layout_->shifted(offset)}
			                    : std::nullopt};
}

auto Circuit::controlled(std::vector<int> const& control_qubits,
                         std::vector<int> const& control_states) const
		-> Circuit {
	if (control_qubits.size() != control_states.size()) {
		spdlog::error("Controlled circuit requested with mismatched controls/states");
		return {};
	}

	Circuit controlled_circuit;
	for (std::size_t idx = 0; idx < control_qubits.size(); ++idx) {
		if (control_states[idx] == 0) {
			controlled_circuit.add_pauli_x(control_qubits[idx]);
		}
	}
	for (auto const& op : operations_) {
		controlled_circuit.operations_.push_back(
				controlled_gate_on_ones(op, control_qubits));
	}
	for (std::size_t idx = control_qubits.size(); idx > 0U; --idx) {
		auto const control_index = idx - 1U;
		if (control_states[control_index] == 0) {
			controlled_circuit.add_pauli_x(control_qubits[control_index]);
		}
	}
	return controlled_circuit;
}

void Circuit::append_controlled(Circuit const& other,
                                std::vector<int> const& control_qubits,
                                std::vector<int> const& control_states) {
	append(other.controlled(control_qubits, control_states));
}


// Helper visitor for applying gate operations
struct ApplyVisitor {
	quest::Qureg& qureg;

	template <typename T>
	void operator()(T const& op) const {
		op.apply(qureg);
	}
};

// Helper visitor for converting gate operations to strings
struct ToStringVisitor {
	template <typename T>
	std::string operator()(T const& op) const {
		return op.to_string();
	}
};

void Circuit::apply(quest::Qureg& qureg) const {
	for (auto const& op : operations_) {
		std::visit(ApplyVisitor{qureg}, op);
	}
}

std::string Circuit::to_string() const {
	std::string result =
			fmt::format("Circuit with {} operations:\n", operations_.size());

	for (size_t i = 0; i < operations_.size(); ++i) {
		result += fmt::format("{}: {}\n", i,
		                      std::visit(ToStringVisitor{}, operations_[i]));
	}

	return result;
}
auto Circuit::make_controlled() const -> Circuit {
	int control_index = 0;
	int index_shift = 1;
	auto shift_qubits = [index_shift](std::vector<int> const& qubits) {
		return qubits |
		       ranges::views::transform(
				       [index_shift](int qubit) { return qubit + index_shift; }) |
		       ranges::to<std::vector>();
	};
	auto prepend_control = [control_index, &shift_qubits](
			std::vector<int> const& controls) {
		auto updated_controls = shift_qubits(controls);
		updated_controls.insert(updated_controls.begin(), control_index);
		return updated_controls;
	};
	auto make_controlled_visitor = gate_visitor{
			[index_shift,
	     control_index](gates::RGateOperation const& op) -> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledRGateOperation(
						updated_target, {control_index}, op.theta(), op.phi(), op.lambda());
			},
			[index_shift,
	     control_index](gates::PauliXOperation const& op) -> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledPauliXOperation(updated_target,
		                                            {control_index});
			},
			[index_shift,
	     control_index](gates::PauliYOperation const& op) -> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledPauliYOperation(updated_target,
		                                            {control_index});
			},
			[index_shift,
	     control_index](gates::PauliZOperation const& op) -> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledPauliZOperation(updated_target,
		                                            {control_index});
			},
			[index_shift, control_index](
					gates::HadamardOperation const& op) -> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledHadamardOperation(updated_target,
		                                              {control_index});
			},
			[index_shift,
	     control_index](gates::PhaseOperation const& op) -> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledPhaseOperation(updated_target,
		                                            {control_index});
			},
			[index_shift,
	     control_index](gates::TGateOperation const& op) -> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledTGateOperation(updated_target,
		                                            {control_index});
			},
			[index_shift,
	     &prepend_control](gates::CNOTOperation const& op) -> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledPauliXOperation(
						updated_target, prepend_control(op.control_qubits()));
			},
			[control_index,
	     &shift_qubits](gates::StateControlledReflectionOp const& op)
					-> gates::QuantumGate {
				auto updated_targets = shift_qubits(op.target_qubits_);
				auto updated_controls = shift_qubits(op.control_qubits_);
				auto updated_states = op.control_states();
				updated_controls.insert(updated_controls.begin(), control_index);
				updated_states.insert(updated_states.begin(), 1);
				return gates::StateControlledReflectionOp(
						updated_controls, updated_states, updated_targets, op.isometry());
			},
			[control_index,
	     &shift_qubits](gates::StateControlledUnitaryOp const& op)
					-> gates::QuantumGate {
				auto updated_targets = shift_qubits(op.target_qubits_);
				auto updated_controls = shift_qubits(op.control_qubits_);
				auto updated_states = op.control_states();
				updated_controls.insert(updated_controls.begin(), control_index);
				updated_states.insert(updated_states.begin(), 1);
				return gates::StateControlledUnitaryOp(
						updated_controls, updated_states, updated_targets, op.unitary(),
						op.conjugate_transpose());
			},
			[index_shift, &prepend_control](
					gates::ControlledRGateOperation const& op) -> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledRGateOperation(updated_target,
		                                           prepend_control(op.control_qubits()),
		                                           op.theta(),
		                                           op.phi(), op.lambda());
			},
			[index_shift, &prepend_control](
					gates::ControlledPauliXOperation const& op) -> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledPauliXOperation(
						updated_target, prepend_control(op.control_qubits()));
			},
			[index_shift, &prepend_control](
					gates::ControlledPauliYOperation const& op) -> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledPauliYOperation(
						updated_target, prepend_control(op.control_qubits()));
			},
			[index_shift, &prepend_control](
					gates::ControlledPauliZOperation const& op) -> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledPauliZOperation(
						updated_target, prepend_control(op.control_qubits()));
			},
			[index_shift, &prepend_control](
					gates::ControlledHadamardOperation const& op)
					-> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledHadamardOperation(
						updated_target, prepend_control(op.control_qubits()));
			},
			[index_shift, &prepend_control](
					gates::ControlledPhaseOperation const& op)
					-> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledPhaseOperation(
						updated_target, prepend_control(op.control_qubits()));
			},
			[index_shift, &prepend_control](
					gates::ControlledTGateOperation const& op) -> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledTGateOperation(
						updated_target, prepend_control(op.control_qubits()));
			},
			[index_shift,
	     control_index](gates::RotateXOperation const& op) -> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledRotateXOperation(updated_target,
		                                              {control_index}, op.angle());
			},
			[index_shift,
	     control_index](gates::RotateYOperation const& op) -> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledRotateYOperation(updated_target,
		                                              {control_index}, op.angle());
			},
			[index_shift,
	     control_index](gates::RotateZOperation const& op) -> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledRotateZOperation(updated_target,
		                                              {control_index}, op.angle());
			},
			[index_shift, control_index](
					gates::RotateAroundAxisOperation const& op)
					-> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledAxisRotation(
						updated_target, {control_index}, op.angle(), op.axis());
			},
			[index_shift, &prepend_control](
					gates::ControlledRotateXOperation const& op)
					-> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledRotateXOperation(
						updated_target, prepend_control(op.control_qubits()), op.angle());
			},
			[index_shift, &prepend_control](
					gates::ControlledRotateYOperation const& op)
					-> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledRotateYOperation(
						updated_target, prepend_control(op.control_qubits()), op.angle());
			},
			[index_shift, &prepend_control](
					gates::ControlledRotateZOperation const& op)
					-> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledRotateZOperation(
						updated_target, prepend_control(op.control_qubits()), op.angle());
			},
			[index_shift, &prepend_control](
					gates::ControlledAxisRotation const& op)
					-> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledAxisRotation(
						updated_target, prepend_control(op.control_qubits()), op.angle(),
						op.axis());
			},
			[&shift_qubits,
	     control_index](gates::SwapOperation const& op) -> gates::QuantumGate {
				auto updated_targets = shift_qubits(op.target_qubits());
				return gates::ControlledSwapOperation(updated_targets[0],
		                                              updated_targets[1],
		                                              {control_index});
			},
			[&shift_qubits, control_index](
					gates::SqrtSwapOperation const& op) -> gates::QuantumGate {
				auto updated_targets = shift_qubits(op.target_qubits());
				return gates::ControlledSqrtSwapOperation(updated_targets[0],
		                                                  updated_targets[1],
		                                                  {control_index});
			},
			[&shift_qubits, &prepend_control](
					gates::ControlledSwapOperation const& op) -> gates::QuantumGate {
				auto updated_targets = shift_qubits(op.target_qubits());
				return gates::ControlledSwapOperation(
						updated_targets[0], updated_targets[1],
						prepend_control(op.control_qubits()));
			},
			[&shift_qubits, &prepend_control](
					gates::ControlledSqrtSwapOperation const& op)
					-> gates::QuantumGate {
				auto updated_targets = shift_qubits(op.target_qubits());
				return gates::ControlledSqrtSwapOperation(
						updated_targets[0], updated_targets[1],
						prepend_control(op.control_qubits()));
			},
			[&shift_qubits, control_index](
					gates::MultiQubitPhaseFlipOperation const& op)
					-> gates::QuantumGate {
				auto updated_targets = shift_qubits(op.target_qubits());
				updated_targets.insert(updated_targets.begin(), control_index);
				return gates::MultiQubitPhaseFlipOperation(updated_targets);
			},
			[&shift_qubits, control_index](
					gates::MultiQubitPhaseShiftOperation const& op)
					-> gates::QuantumGate {
				auto updated_targets = shift_qubits(op.target_qubits());
				updated_targets.insert(updated_targets.begin(), control_index);
				return gates::MultiQubitPhaseShiftOperation(updated_targets, op.angle());
			},
			[&shift_qubits,
	     control_index](gates::PhaseGadgetOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPhaseGadgetOperation(
						{control_index}, shift_qubits(op.target_qubits()), op.angle());
			},
			[&shift_qubits, &prepend_control](
					gates::ControlledPhaseGadgetOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPhaseGadgetOperation(
						prepend_control(op.control_qubits()),
						shift_qubits(op.target_qubits()), op.angle());
			},
			[&shift_qubits,
	     control_index](gates::PauliStringOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPauliStringOperation(
						{control_index}, op.paulis(), shift_qubits(op.target_qubits()));
			},
			[&shift_qubits, &prepend_control](
					gates::ControlledPauliStringOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPauliStringOperation(
						prepend_control(op.control_qubits()), op.paulis(),
						shift_qubits(op.target_qubits()));
			},
			[&shift_qubits,
	     control_index](gates::PauliGadgetOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPauliGadgetOperation(
						{control_index}, op.paulis(), shift_qubits(op.target_qubits()),
						op.angle());
			},
			[&shift_qubits, &prepend_control](
					gates::ControlledPauliGadgetOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPauliGadgetOperation(
						prepend_control(op.control_qubits()), op.paulis(),
						shift_qubits(op.target_qubits()), op.angle());
			},
			[&shift_qubits,
	     control_index](gates::DiagonalMatrixOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledDiagonalMatrixOperation(
						{control_index}, shift_qubits(op.target_qubits()), op.diagonal());
			},
			[&shift_qubits, &prepend_control](
					gates::ControlledDiagonalMatrixOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledDiagonalMatrixOperation(
						prepend_control(op.control_qubits()),
						shift_qubits(op.target_qubits()), op.diagonal());
			},
			[&shift_qubits](gates::BasisProjectorOperation const& op)
					-> gates::QuantumGate {
				return gates::BasisProjectorOperation(shift_qubits(op.target_qubits()),
				                                     op.outcomes());
			},
			[&shift_qubits](gates::LogicalSubspaceProjectorOp const& op)
					-> gates::QuantumGate {
				return gates::LogicalSubspaceProjectorOp(
						shift_qubits(op.ancilla_qubits()), op.ancilla_state(),
						shift_qubits(op.query_qubits()), op.isometry());
			}};

	auto const& ops = operations_;

	auto controlled_ops =
			ops |
			ranges::views::transform(
					[&make_controlled_visitor](gates::QuantumGate const& op) {
						return std::visit(make_controlled_visitor, op);
					}) |
			ranges::to<std::vector>();

	return Circuit{
			controlled_ops,
			gqsvt_layout_ ? std::optional<GQSVTLayout>{
					gqsvt_layout_->shifted(index_shift)}
			                  : std::nullopt};
}
}  // namespace qsvt_tools::circuit

//
// Created by Linnea Gilius on 06/11/2025.
//

#include "hadamard.hpp"

// Implement Hadamard test with unitary matrix
auto hadamard_unitary(Qureg& target, Eigen::MatrixXcd unitary) {
	qsvt_tools::circuit::Circuit circuit;

	circuit.add_hadamard(0);

	std::vector<int> control_qubits = {0};
	std::vector<int> control_states = {0};
	int num_target_qubits = target.numQubits;
	std::vector<int> target_qubits(static_cast<std::size_t>(num_target_qubits));
	circuit.add_multi_state_controlled_unitary(control_qubits, control_states, target_qubits, unitary);

	circuit.add_hadamard(0);

	Qureg control = createQureg(1);
	circuit.apply(control);

	qreal probability = 0;
	auto outcome = applyQubitMeasurementAndGetProb(target, 0, &probability);
	return std::make_tuple(outcome, probability);
}

// Implement Hadamard test with QSVT circuit
auto hadamard_circuit(Qureg& target, qsvt_tools::circuit::Circuit input) {

	auto controlled = input.make_controlled();

	qsvt_tools::circuit::Circuit circuit;
	circuit.add_hadamard(0);
	circuit.operations().insert(circuit.operations().end(),controlled.operations().begin(), controlled.operations().end());
	circuit.add_hadamard(0);

	Qureg control = createQureg(1);
	circuit.apply(control);

	qreal probability = 0;
	auto outcome = applyQubitMeasurementAndGetProb(target, 0, &probability);
	return std::make_tuple(outcome, probability);
}

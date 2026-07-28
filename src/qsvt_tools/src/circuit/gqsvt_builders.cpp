#include "detail.hpp"

namespace qsvt_tools::circuit {
using namespace detail;

CircuitBuildResult Circuit::build_gqsvt_circuit(
		int gqsp_ancilla,
		int herm_ancilla,
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<Eigen::Matrix2cd> const& control_gates) {
	if (control_gates.empty()) {
		spdlog::error("No control gates provided for GQSVT circuit");
		return std::unexpected(CircuitBuildError::EmptyControlSequence);
	}
	if (encoding.num_qubits <= 0) {
		spdlog::error("Projected-unitary encoding has no query qubits");
		return std::unexpected(CircuitBuildError::InvalidEncoding);
	}

	int const first_data_qubit = std::max(gqsp_ancilla, herm_ancilla) + 1;
	int const query_offset = first_data_qubit;

	auto controlled = [herm_ancilla](Circuit const& circuit,
	                                 int state) -> CircuitBuildResult {
		return circuit.controlled({herm_ancilla}, {state});
	};
	auto controlled_adjoint =
			controlled(encoding.adjoint.shifted(query_offset), 0);
	auto controlled_unitary =
			controlled(encoding.unitary.shifted(query_offset), 1);
	auto pauli_x = Circuit::from_gate(gates::PauliXOperation(herm_ancilla));
	if (!controlled_adjoint || !controlled_unitary || !pauli_x) {
		return std::unexpected(!controlled_adjoint   ? controlled_adjoint.error()
		                       : !controlled_unitary ? controlled_unitary.error()
		                                             : pauli_x.error());
	}
	auto hermitianized_unitary = Circuit::from_sequence(
			std::array{std::move(*controlled_adjoint), std::move(*controlled_unitary),
	               std::move(*pauli_x)});

	auto controlled_left =
			controlled(encoding.left.reflection.shifted(query_offset), 0);
	auto controlled_right =
			controlled(encoding.right.reflection.shifted(query_offset), 1);
	if (!controlled_left || !controlled_right) {
		return std::unexpected(!controlled_left ? controlled_left.error()
		                                        : controlled_right.error());
	}
	auto hermitianized_reflection = Circuit::from_sequence(
			std::array{std::move(*controlled_left), std::move(*controlled_right)});
	if (!hermitianized_unitary || !hermitianized_reflection) {
		return std::unexpected(!hermitianized_unitary
		                           ? hermitianized_unitary.error()
		                           : hermitianized_reflection.error());
	}
	auto qubitized_operator = Circuit::from_sequence(std::array{
			std::move(*hermitianized_unitary), std::move(*hermitianized_reflection)});
	if (!qubitized_operator) {
		return std::unexpected(qubitized_operator.error());
	}

	auto final_control =
			Circuit::from_gate(gates::StateControlledUnitaryOperation(
					{}, {}, {gqsp_ancilla}, control_gates.back()));
	if (!final_control) {
		return std::unexpected(final_control.error());
	}
	std::vector<Circuit> nodes;
	nodes.reserve(2U * control_gates.size() - 1U);
	// The controls encode the algebraic Ni product.  Reverse them into physical
	// time so column-state multiplication recovers G0 D ... D GdK.
	nodes.push_back(std::move(*final_control));

	std::vector<int> const gqsp_control = {gqsp_ancilla};
	std::vector<int> const anti_control_state = {0};
	for (auto i = control_gates.size() - 1U; i-- > 0U;) {
		auto controlled_operator =
				qubitized_operator->controlled(gqsp_control, anti_control_state);
		if (!controlled_operator) {
			return std::unexpected(controlled_operator.error());
		}
		auto control = Circuit::from_gate(gates::StateControlledUnitaryOperation(
				{}, {}, {gqsp_ancilla}, control_gates[i]));
		if (!control) {
			return std::unexpected(control.error());
		}
		nodes.push_back(std::move(*controlled_operator));
		nodes.push_back(std::move(*control));
	}

	return Circuit::from_sequence(nodes);
}

}  // namespace qsvt_tools::circuit

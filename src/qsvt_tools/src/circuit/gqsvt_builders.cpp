module;
#include "config/eigen.hpp"

#include <algorithm>
#include <optional>
#include <vector>

#include <Eigen/Dense>
#include <spdlog/spdlog.h>

module qsvt.tools.encoding.projected;
import qsvt.tools.gates;

namespace qsvt_tools::encoding::detail {
using namespace qsvt_tools::circuit;

std::optional<Circuit> build_gqsvt_circuit(
		int gqsp_ancilla,
		int herm_ancilla,
		ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<Eigen::Matrix2cd> const& control_gates) {
	if (control_gates.empty()) {
		spdlog::error("No control gates provided for GQSVT circuit");
		return std::nullopt;
	}
	if (encoding.num_qubits <= 0) {
		spdlog::error("Projected-unitary encoding has no query qubits");
		return std::nullopt;
	}

	int const first_data_qubit = std::max(gqsp_ancilla, herm_ancilla) + 1;
	int const query_offset = first_data_qubit;

	Circuit hermitianised_unitary;
	hermitianised_unitary.append_controlled(
			encoding.adjoint.shifted(query_offset), {herm_ancilla}, {0});
	hermitianised_unitary.append_controlled(
			encoding.unitary.shifted(query_offset), {herm_ancilla}, {1});
	hermitianised_unitary.add_pauli_x(herm_ancilla);

	Circuit hermitianised_reflection;
	hermitianised_reflection.append_controlled(
			encoding.left.reflection.shifted(query_offset), {herm_ancilla}, {0});
	hermitianised_reflection.append_controlled(
			encoding.right.reflection.shifted(query_offset), {herm_ancilla}, {1});

	Circuit qubitized_operator;
	qubitized_operator.append(hermitianised_unitary);
	qubitized_operator.append(hermitianised_reflection);

	Circuit circuit;
	circuit.add_unitary({gqsp_ancilla}, control_gates.front());

	std::vector<int> const gqsp_control = {gqsp_ancilla};
	std::vector<int> const anti_control_state = {0};
	for (std::size_t i = 1; i < control_gates.size(); ++i) {
		circuit.append_controlled(qubitized_operator, gqsp_control,
		                          anti_control_state);
		circuit.add_unitary({gqsp_ancilla}, control_gates[i]);
	}

	return circuit;
}

std::optional<Circuit> build_gqsvt_circuit(
		int gqsp_ancilla,
		int herm_ancilla,
		block_encoding::BlockEncoding<Eigen::MatrixXcd> const& original_encoding,
		std::vector<Eigen::Matrix2cd> const& control_gates) {
	if (control_gates.empty()) {
		spdlog::error("No control gates provided for GQSVT circuit");
		return std::nullopt;
	}
	using hermitianised_opt_type =
			decltype(hermitianise::hermitianise_block_encoding(original_encoding));

	return hermitianise::hermitianise_block_encoding(original_encoding)
			.or_else([]() -> hermitianised_opt_type {
				spdlog::error("Failed to hermitianise block encoding.");
				return std::nullopt;
			})
			.and_then([&](auto const& hermitianised) -> std::optional<Circuit> {
				auto const num_query_qubits =
						qubits_for_dimension(hermitianised.Ubar.rows());
				if (!num_query_qubits || *num_query_qubits <= 0) {
					spdlog::error(
							"Dimension of qubitized operator ({}) is not a power of 2.",
							hermitianised.Ubar.rows());
					return std::nullopt;
				}

				// Query register is the block-encoding target register plus the
				// hermitianisation ancilla.
				//
				// The generated Ubar/PiBar matrices are built with the
				// hermitianisation qubit as the most-significant tensor factor; QuEST
				// interprets target-qubit lists in little-endian order. Placing
				// herm_ancilla last aligns the matrix basis ordering with QuEST's target
				// ordering.
				int first_data_qubit = std::max(gqsp_ancilla, herm_ancilla) + 1;
				auto query_qubits =
						contiguous_qubit_range(first_data_qubit, *num_query_qubits - 1);
				query_qubits.push_back(herm_ancilla);

				auto reflection =
						gates::reflection_matrix<Eigen::MatrixXcd,
						                         gates::reflection_convention::Negative>(
								hermitianised.PiBar);
				Eigen::MatrixXcd const qubitized_operator =
						(reflection * hermitianised.Ubar).eval();

				Circuit circuit;
				circuit.add_unitary({gqsp_ancilla}, control_gates.front());

				std::vector<int> const gqsp_control = {gqsp_ancilla};
				std::vector<int> const anti_control_state = {0};
				for (std::size_t i = 1; i < control_gates.size(); ++i) {
					circuit.add_state_controlled_unitary(
							gqsp_control, anti_control_state, query_qubits,
							qubitized_operator);
					circuit.add_unitary({gqsp_ancilla}, control_gates[i]);
				}

				return circuit;
			    });
}
}  // namespace qsvt_tools::encoding::detail

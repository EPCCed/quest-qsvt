module;
#include "config/eigen.hpp"

#include <numbers>
#include <optional>
#include <utility>
#include <vector>

#include <Eigen/Dense>
#include <spdlog/spdlog.h>

module qsvt.tools.encoding.projected;
import qsvt.tools.gates;

namespace qsvt_tools::encoding::detail {
using namespace qsvt_tools::circuit;

auto wx_to_reflection_phases(std::vector<double> const& phases,
                             double lambda) -> std::vector<double> {
	std::vector<double> shifted = phases;
	if (shifted.empty()) {
		return shifted;
	}

	shifted.front() += lambda - std::numbers::pi / 4.0;
	if (shifted.size() == 1U) {
		shifted.front() += -std::numbers::pi / 4.0;
		return shifted;
	}

	for (std::size_t idx = 1; idx + 1 < shifted.size(); ++idx) {
		shifted[idx] -= std::numbers::pi / 2.0;
	}
	shifted.back() -= std::numbers::pi / 4.0;
	return shifted;
}

std::optional<Circuit> build_qsvt_circuit(
		ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<double> const& phases,
		double lambda) {
	if (phases.empty()) {
		spdlog::error("No phases provided for QSVT circuit");
		return std::nullopt;
	}
	if (encoding.num_qubits <= 0) {
		spdlog::error("Projected-unitary encoding has no query qubits");
		return std::nullopt;
	}

	auto const reflection_phases = wx_to_reflection_phases(phases, lambda);
	auto const degree = reflection_phases.size() - 1;

	Circuit circuit;
	auto append_phase = [&circuit](ProjectorCircuit const& projector,
	                               double phase) -> bool {
		auto phase_circuit = projector.phase(phase);
		if (!phase_circuit) {
			spdlog::error("Projected-unitary projector cannot provide a phase circuit");
			return false;
		}
		circuit.append(*phase_circuit);
		return true;
	};

	if (!append_phase(encoding.left, reflection_phases.front())) {
		return std::nullopt;
	}
	if (degree == 0U) {
		return circuit;
	}

	if ((degree & 1U) == 1U) {
		circuit.append(encoding.unitary);
		if (!append_phase(encoding.right, reflection_phases[1])) {
			return std::nullopt;
		}
		for (std::size_t j = 1; j <= (degree - 1U) / 2U; ++j) {
			circuit.append(encoding.adjoint);
			if (!append_phase(encoding.left, reflection_phases[2U * j])) {
				return std::nullopt;
			}
			circuit.append(encoding.unitary);
			if (!append_phase(encoding.right, reflection_phases[2U * j + 1U])) {
				return std::nullopt;
			}
		}
	} else {
		for (std::size_t j = 1; j <= degree / 2U; ++j) {
			circuit.append(encoding.adjoint);
			if (!append_phase(encoding.left, reflection_phases[2U * j - 1U])) {
				return std::nullopt;
			}
			circuit.append(encoding.unitary);
			if (!append_phase(encoding.right, reflection_phases[2U * j])) {
				return std::nullopt;
			}
		}
	}

	return circuit;
}

std::optional<Circuit> build_qsvt_circuit(
		block_encoding::BlockEncoding<Eigen::MatrixXcd> const& original_encoding,
		std::vector<double> const& phases,
		double lambda) {
	if (phases.empty()) {
		spdlog::error("No phases provided for QSVT circuit");
		return std::nullopt;
	}

	auto const num_query_qubits =
			qubits_for_dimension(original_encoding.U.rows());
	if (!num_query_qubits) {
		spdlog::error("Dimension of qubitized operator ({}) is not a power of 2.",
		              original_encoding.U.rows());
		return std::nullopt;
	}

	Eigen::MatrixXcd const left_projector =
			projector_from_isometry(original_encoding.PiL);
	Eigen::MatrixXcd const right_projector =
			projector_from_isometry(original_encoding.PiR);

	auto query_qubits = contiguous_qubit_range(0, *num_query_qubits);

	auto const reflection_phases = wx_to_reflection_phases(phases, lambda);
	auto const degree = reflection_phases.size() - 1;

	Circuit circuit;
	auto add_left_phase = [&](double phase) {
		circuit.add_unitary(query_qubits,
		                    projector_phase_unitary(left_projector, phase));
	};
	auto add_right_phase = [&](double phase) {
		circuit.add_unitary(query_qubits,
		                    projector_phase_unitary(right_projector, phase));
	};

	add_left_phase(reflection_phases.front());
	if (degree == 0U) {
		return circuit;
	}

	// Definition 7 of arXiv:2302.14324 alternates the left/right projector
	// phases with U/U† on the canonical block encoding. For Hermitian 2x2
	// reductions this collapses to the familiar
	// Z(phi_0) R(x) Z(phi_1) ... R(x) Z(phi_n) sequence.
	if ((degree & 1U) == 1U) {
		circuit.add_unitary(query_qubits, original_encoding.U);
		add_right_phase(reflection_phases[1]);
		for (std::size_t j = 1; j <= (degree - 1U) / 2U; ++j) {
			circuit.add_unitary(query_qubits, original_encoding.U, true);
			add_left_phase(reflection_phases[2U * j]);
			circuit.add_unitary(query_qubits, original_encoding.U);
			add_right_phase(reflection_phases[2U * j + 1U]);
		}
	} else {
		for (std::size_t j = 1; j <= degree / 2U; ++j) {
			circuit.add_unitary(query_qubits, original_encoding.U, true);
			add_left_phase(reflection_phases[2U * j - 1U]);
			circuit.add_unitary(query_qubits, original_encoding.U);
			add_right_phase(reflection_phases[2U * j]);
		}
	}

	return circuit;
}

std::optional<Circuit> build_qubitized_qsp_circuit(
		int qsp_ancilla,
		ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<std::pair<double, double>> const& angles,
		double lambda) {
	if (angles.empty()) {
		spdlog::error("No angles provided for qubitized QSP circuit");
		return std::nullopt;
	}
	if (encoding.num_qubits <= 0) {
		spdlog::error("Projected-unitary encoding has no query qubits");
		return std::nullopt;
	}

	int const query_offset = qsp_ancilla + 1;
	Circuit qubitized_operator;
	qubitized_operator.append(encoding.unitary.shifted(query_offset));
	qubitized_operator.append(encoding.left.reflection.shifted(query_offset));

	Circuit circuit;
	circuit.add_r_gate(qsp_ancilla, angles[0].first, angles[0].second, lambda);

	std::vector<int> const qsp_control = {qsp_ancilla};
	std::vector<int> const anti_control_state = {0};
	for (std::size_t i = 1; i < angles.size(); ++i) {
		circuit.append_controlled(qubitized_operator, qsp_control,
		                          anti_control_state);
		circuit.add_r_gate(qsp_ancilla, angles[i].first, angles[i].second);
	}

	return circuit;
}

std::optional<Circuit> build_qubitized_qsp_circuit(
		int qsp_ancilla,
		block_encoding::BlockEncoding<Eigen::MatrixXcd> const& original_encoding,
		std::vector<std::pair<double, double>> const& angles,
		double lambda) {
	if (angles.empty()) {
		spdlog::error("No angles provided for qubitized QSP circuit");
		return std::nullopt;
	}

	auto const num_query_qubits =
			qubits_for_dimension(original_encoding.U.rows());
	if (!num_query_qubits) {
		spdlog::error("Dimension of qubitized operator ({}) is not a power of 2.",
		              original_encoding.U.rows());
		return std::nullopt;
	}

	auto query_qubits = contiguous_qubit_range(qsp_ancilla + 1,
	                                           *num_query_qubits);

	Eigen::MatrixXcd const reflection =
			gates::reflection_matrix<Eigen::MatrixXcd,
			                         gates::reflection_convention::Negative>(
						original_encoding.PiL);
	Eigen::MatrixXcd const qubitized_operator =
			(reflection * original_encoding.U).eval();

	Circuit circuit;
	circuit.add_r_gate(qsp_ancilla, angles[0].first, angles[0].second, lambda);

	std::vector<int> const qsp_control = {qsp_ancilla};
	std::vector<int> const anti_control_state = {0};
	for (std::size_t i = 1; i < angles.size(); ++i) {
		circuit.add_state_controlled_unitary(
				qsp_control, anti_control_state, query_qubits, qubitized_operator);
		circuit.add_r_gate(qsp_ancilla, angles[i].first, angles[i].second);
	}

	return circuit;
}

std::optional<Circuit> build_qubitized_qsp_circuit(
		int qsp_ancilla,
		ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<Eigen::Matrix2cd> const& control_gates) {
	if (control_gates.empty()) {
		spdlog::error("No control gates provided for qubitized QSP circuit");
		return std::nullopt;
	}
	if (encoding.num_qubits <= 0) {
		spdlog::error("Projected-unitary encoding has no query qubits");
		return std::nullopt;
	}

	int const query_offset = qsp_ancilla + 1;
	Circuit qubitized_operator;
	qubitized_operator.append(encoding.unitary.shifted(query_offset));
	qubitized_operator.append(encoding.left.reflection.shifted(query_offset));

	Circuit circuit;
	circuit.add_unitary({qsp_ancilla}, control_gates.front());

	std::vector<int> const qsp_control = {qsp_ancilla};
	std::vector<int> const anti_control_state = {0};
	for (std::size_t i = 1; i < control_gates.size(); ++i) {
		circuit.append_controlled(qubitized_operator, qsp_control,
		                          anti_control_state);
		circuit.add_unitary({qsp_ancilla}, control_gates[i]);
	}

	return circuit;
}

std::optional<Circuit> build_qubitized_qsp_circuit(
		int qsp_ancilla,
		block_encoding::BlockEncoding<Eigen::MatrixXcd> const& original_encoding,
		std::vector<Eigen::Matrix2cd> const& control_gates) {
	if (control_gates.empty()) {
		spdlog::error("No control gates provided for qubitized QSP circuit");
		return std::nullopt;
	}

	auto const num_query_qubits =
			qubits_for_dimension(original_encoding.U.rows());
	if (!num_query_qubits) {
		spdlog::error("Dimension of qubitized operator ({}) is not a power of 2.",
		              original_encoding.U.rows());
		return std::nullopt;
	}

	auto query_qubits = contiguous_qubit_range(qsp_ancilla + 1,
	                                           *num_query_qubits);

	Eigen::MatrixXcd const reflection =
			gates::reflection_matrix<Eigen::MatrixXcd,
			                         gates::reflection_convention::Negative>(
						original_encoding.PiL);
	Eigen::MatrixXcd const qubitized_operator =
			(reflection * original_encoding.U).eval();

	Circuit circuit;
	circuit.add_unitary({qsp_ancilla}, control_gates.front());

	std::vector<int> const qsp_control = {qsp_ancilla};
	std::vector<int> const anti_control_state = {0};
	for (std::size_t i = 1; i < control_gates.size(); ++i) {
		circuit.add_state_controlled_unitary(
				qsp_control, anti_control_state, query_qubits, qubitized_operator);
		circuit.add_unitary({qsp_ancilla}, control_gates[i]);
	}

	return circuit;
}
}  // namespace qsvt_tools::encoding::detail

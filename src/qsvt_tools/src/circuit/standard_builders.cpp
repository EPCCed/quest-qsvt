#include "detail.hpp"

namespace qsvt_tools::circuit {
using namespace detail;

CircuitBuildResult Circuit::build_qsvt_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		qsp_tools::solvers::CanonicalWxImagU00Phases<double> const& phases) {
	if (encoding.num_qubits <= 0) {
		spdlog::error("Projected-unitary encoding has no query qubits");
		return std::unexpected(CircuitBuildError::InvalidEncoding);
	}

	auto const reflection_phases = wx_to_reflection_phases(phases);
	auto const degree = reflection_phases.size() - 1;

	std::vector<Circuit> nodes;
	nodes.reserve(2U * degree + 1U);
	auto append_phase = [&nodes](encoding::ProjectorCircuit const& projector,
	                             double phase) -> CircuitBuildResult {
		auto phase_circuit = projector.phase(phase);
		if (!phase_circuit) {
			spdlog::error(
					"Projected-unitary projector cannot provide a phase circuit");
			return std::unexpected(CircuitBuildError::InvalidProjector);
		}
		nodes.push_back(std::move(*phase_circuit));
		return Circuit{};
	};

	// Tang--Tian Theorem 10 bookends even sequences with Pi_R. Nodes are
	// stored in execution order, so the even inner pair is U, Pi_L, U^dagger.
	auto const& initial_projector =
			(degree & 1U) == 0U ? encoding.right : encoding.left;
	if (auto phase = append_phase(initial_projector, reflection_phases.front());
	    !phase) {
		return std::unexpected(phase.error());
	}
	if (degree == 0U) {
		return Circuit::from_sequence(nodes);
	}

	if ((degree & 1U) == 1U) {
		nodes.push_back(encoding.unitary);
		if (auto phase = append_phase(encoding.right, reflection_phases[1]);
		    !phase) {
			return std::unexpected(phase.error());
		}
		for (std::size_t j = 1; j <= (degree - 1U) / 2U; ++j) {
			nodes.push_back(encoding.adjoint);
			if (auto phase = append_phase(encoding.left, reflection_phases[2U * j]);
			    !phase) {
				return std::unexpected(phase.error());
			}
			nodes.push_back(encoding.unitary);
			if (auto phase =
			        append_phase(encoding.right, reflection_phases[2U * j + 1U]);
			    !phase) {
				return std::unexpected(phase.error());
			}
		}
	} else {
		for (std::size_t j = 1; j <= degree / 2U; ++j) {
			nodes.push_back(encoding.unitary);
			if (auto phase =
			        append_phase(encoding.left, reflection_phases[2U * j - 1U]);
			    !phase) {
				return std::unexpected(phase.error());
			}
			nodes.push_back(encoding.adjoint);
			if (auto phase = append_phase(encoding.right, reflection_phases[2U * j]);
			    !phase) {
				return std::unexpected(phase.error());
			}
		}
	}

	return Circuit::from_sequence(nodes);
}

CircuitBuildResult Circuit::build_qubitized_qsp_circuit(
		int qsp_ancilla,
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<Eigen::Matrix2cd> const& control_gates) {
	if (control_gates.empty()) {
		spdlog::error("No control gates provided for qubitized QSP circuit");
		return std::unexpected(CircuitBuildError::EmptyControlSequence);
	}
	if (encoding.num_qubits <= 0) {
		spdlog::error("Projected-unitary encoding has no query qubits");
		return std::unexpected(CircuitBuildError::InvalidEncoding);
	}

	int const query_offset = qsp_ancilla + 1;
	auto qubitized_operator = Circuit::from_sequence(
			std::array{encoding.unitary.shifted(query_offset),
	               encoding.left.reflection.shifted(query_offset)});
	if (!qubitized_operator) {
		return std::unexpected(qubitized_operator.error());
	}
	auto final_control =
			Circuit::from_gate(gates::StateControlledUnitaryOperation(
					{}, {}, {qsp_ancilla}, control_gates.back()));
	if (!final_control) {
		return std::unexpected(final_control.error());
	}
	std::vector<Circuit> nodes;
	nodes.reserve(2U * control_gates.size() - 1U);
	// GQSPControlSequence stores the algebraic Ni product G0 D ... D GdK.
	// Circuit nodes are physical-time ordered, so column-state execution must
	// start at the right edge and walk back to G0.
	nodes.push_back(std::move(*final_control));

	std::vector<int> const qsp_control = {qsp_ancilla};
	std::vector<int> const anti_control_state = {0};
	for (auto i = control_gates.size() - 1U; i-- > 0U;) {
		auto controlled_operator =
				qubitized_operator->controlled(qsp_control, anti_control_state);
		if (!controlled_operator) {
			return std::unexpected(controlled_operator.error());
		}
		auto control = Circuit::from_gate(gates::StateControlledUnitaryOperation(
				{}, {}, {qsp_ancilla}, control_gates[i]));
		if (!control) {
			return std::unexpected(control.error());
		}
		nodes.push_back(std::move(*controlled_operator));
		nodes.push_back(std::move(*control));
	}

	return Circuit::from_sequence(nodes);
}

}  // namespace qsvt_tools::circuit

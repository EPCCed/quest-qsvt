#pragma once

#include "circuit.hpp"
#include "circuit_utils.hpp"
#include "conversion.hpp"
#include "encoding/block_encoding.hpp"
#include "encoding/hermitianization.hpp"
#include "encoding/projected_unitary_encoding.hpp"
#include "gates.hpp"

#include "config/eigen.hpp"

#include <fmt/format.h>
#include <spdlog/spdlog.h>
#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <Eigen/Eigen>
#include <expected>
#include <functional>
#include <numbers>
#include <range/v3/view/transform.hpp>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace qsvt_tools::circuit {
namespace detail {

struct CircuitBuilderAccess {
	[[nodiscard]] static auto generalized(
			int gqsp_ancilla,
			int hermitianization_ancilla,
			encoding::ProjectedUnitaryEncodingCircuit const& encoding,
			std::vector<Eigen::Matrix2cd> const& controls) -> CircuitBuildResult {
		return Circuit::build_gqsvt_circuit(gqsp_ancilla, hermitianization_ancilla,
		                                    encoding, controls);
	}

	[[nodiscard]] static auto qubitized(
			int qsp_ancilla,
			encoding::ProjectedUnitaryEncodingCircuit const& encoding,
			std::vector<Eigen::Matrix2cd> const& controls) -> CircuitBuildResult {
		return Circuit::build_qubitized_qsp_circuit(qsp_ancilla, encoding,
		                                            controls);
	}

	[[nodiscard]] static auto standard(
			encoding::ProjectedUnitaryEncodingCircuit const& encoding,
			qsp_tools::solvers::CanonicalWxImagU00Phases<double> const& phases)
			-> CircuitBuildResult {
		return Circuit::build_qsvt_circuit(encoding, phases);
	}
};

template <typename... Callable>
struct gate_visitor : Callable... {
	using Callable::operator()...;
};

inline auto wx_to_reflection_phases(
		qsp_tools::solvers::CanonicalWxImagU00Phases<double> const& phases)
		-> std::vector<double> {
	return qsp_tools::solvers::wx_to_projector_phases(phases);
}

inline auto postselection_to_parity(qsvt_tools::GQSVTPostselection requested)
		-> qsvt_tools::GQSVTParity {
	switch (requested) {
		case qsvt_tools::GQSVTPostselection::Odd:
			return qsvt_tools::GQSVTParity::Odd;
		case qsvt_tools::GQSVTPostselection::Even:
			return qsvt_tools::GQSVTParity::Even;
		case qsvt_tools::GQSVTPostselection::None:
			return qsvt_tools::GQSVTParity::None;
	}
	return qsvt_tools::GQSVTParity::None;
}

inline auto append_projector(Circuit& circuit,
                             LogicalSubspaceLayout const& layout)
		-> std::expected<void, CircuitBuildError> {
	auto projector = Circuit::from_gate(gates::LogicalSubspaceProjectorOperation(
			layout.ancilla_qubits, layout.ancilla_state, layout.query_qubits,
			layout.isometry));
	if (!projector) {
		return std::unexpected(projector.error());
	}
	auto sequence = Circuit::from_sequence(std::array{circuit, *projector});
	if (!sequence) {
		return std::unexpected(sequence.error());
	}
	circuit = std::move(*sequence);
	return {};
}

inline auto make_direct_layout(
		encoding::ProjectedUnitaryEncodingCircuit const& projected_encoding,
		qsvt_tools::GQSVTStrategy strategy,
		qsvt_tools::GQSVTPostselection requested_postselection) -> GQSVTLayout {
	GQSVTLayout layout;
	layout.strategy = strategy;
	layout.parity = postselection_to_parity(requested_postselection);
	layout.query_qubits =
			contiguous_qubit_range(1, projected_encoding.num_qubits);
	layout.input = LogicalSubspaceLayout{
			.ancilla_qubits = {0},
			.ancilla_state = {0},
			.query_qubits = layout.query_qubits,
			.isometry = projected_encoding.right.layout.isometry,
	};
	if (requested_postselection != qsvt_tools::GQSVTPostselection::None) {
		layout.output = LogicalSubspaceLayout{
				.ancilla_qubits = {0},
				.ancilla_state = {0},
				.query_qubits = layout.query_qubits,
				.isometry = projected_encoding.left.layout.isometry,
		};
	}
	return layout;
}

inline auto make_hermitianized_layout(
		encoding::ProjectedUnitaryEncodingCircuit const& projected_encoding,
		qsvt_tools::GQSVTPostselection requested_postselection) -> GQSVTLayout {
	GQSVTLayout layout;
	layout.strategy = qsvt_tools::GQSVTStrategy::Hermitianized;
	layout.parity = postselection_to_parity(requested_postselection);
	layout.query_qubits =
			contiguous_qubit_range(2, projected_encoding.num_qubits);
	layout.input = LogicalSubspaceLayout{
			.ancilla_qubits = {0, 1},
			.ancilla_state = {0, 1},
			.query_qubits = layout.query_qubits,
			.isometry = projected_encoding.right.layout.isometry,
	};
	switch (requested_postselection) {
		case qsvt_tools::GQSVTPostselection::Odd:
			layout.output = LogicalSubspaceLayout{
					.ancilla_qubits = {0, 1},
					.ancilla_state = {0, 0},
					.query_qubits = layout.query_qubits,
					.isometry = projected_encoding.left.layout.isometry,
			};
			break;
		case qsvt_tools::GQSVTPostselection::Even:
			layout.output = LogicalSubspaceLayout{
					.ancilla_qubits = {0, 1},
					.ancilla_state = {0, 1},
					.query_qubits = layout.query_qubits,
					.isometry = projected_encoding.right.layout.isometry,
			};
			break;
		case qsvt_tools::GQSVTPostselection::None:
			break;
	}
	return layout;
}

inline auto make_multiplication_layout(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		qsvt_tools::GQSVTPostselection requested_postselection) -> GQSVTLayout {
	auto const query_qubits = contiguous_qubit_range(2, encoding.num_qubits);
	GQSVTLayout layout;
	layout.strategy = qsvt_tools::GQSVTStrategy::Multiplication;
	layout.parity = postselection_to_parity(requested_postselection);
	layout.query_qubits = query_qubits;
	layout.input = LogicalSubspaceLayout{
			.ancilla_qubits = {0, 1},
			.ancilla_state = {0, 0},
			.query_qubits = query_qubits,
			.isometry = encoding.right.layout.isometry,
	};
	if (requested_postselection != qsvt_tools::GQSVTPostselection::None) {
		layout.output = LogicalSubspaceLayout{
				.ancilla_qubits = {0, 1},
				.ancilla_state = {0, 0},
				.query_qubits = query_qubits,
				.isometry =
						requested_postselection == qsvt_tools::GQSVTPostselection::Odd
								? encoding.left.layout.isometry
								: encoding.right.layout.isometry,
		};
	}
	return layout;
}

template <typename BuildFn>
inline auto with_block_encoding(
		Eigen::MatrixXcd const& matrix,
		std::function<
				std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
						Eigen::MatrixXcd const&)> const& block_encoding_factory,
		std::string_view failure_message,
		BuildFn&& build) -> CircuitBuildResult {
	using block_encoding_type = block_encoding::BlockEncoding<Eigen::MatrixXcd>;

	auto resolve_block_encoding = [&]() -> std::optional<block_encoding_type> {
		return block_encoding_factory
		           ? block_encoding_factory(matrix)
		           : block_encoding::create_block_encoding(matrix);
	};

	auto original_encoding = resolve_block_encoding();
	if (!original_encoding) {
		spdlog::error("{}", failure_message);
		return std::unexpected(CircuitBuildError::InvalidEncoding);
	}
	return std::invoke(std::forward<BuildFn>(build), *original_encoding);
}

inline auto prepend_controls(std::vector<int> const& controls,
                             std::vector<int> const& existing_controls)
		-> std::vector<int> {
	auto updated = controls;
	updated.insert(updated.end(), existing_controls.begin(),
	               existing_controls.end());
	return updated;
}

inline auto prepend_states(std::size_t control_count,
                           std::vector<int> const& existing_states)
		-> std::vector<int> {
	std::vector<int> updated(control_count, 1);
	updated.insert(updated.end(), existing_states.begin(), existing_states.end());
	return updated;
}

inline auto shifted_gate(gates::QuantumGate const& gate, int offset)
		-> gates::QuantumGate {
	auto shift_visitor = gate_visitor{
			[offset](gates::RGateOperation const& op) -> gates::QuantumGate {
				return gates::RGateOperation(op.target_qubits().front() + offset,
		                                 op.theta(), op.phi(), op.lambda());
			},
			[offset](gates::PauliXOperation const& op) -> gates::QuantumGate {
				return gates::PauliXOperation(op.target_qubits().front() + offset);
			},
			[offset](gates::PauliYOperation const& op) -> gates::QuantumGate {
				return gates::PauliYOperation(op.target_qubits().front() + offset);
			},
			[offset](gates::PauliZOperation const& op) -> gates::QuantumGate {
				return gates::PauliZOperation(op.target_qubits().front() + offset);
			},
			[offset](gates::HadamardOperation const& op) -> gates::QuantumGate {
				return gates::HadamardOperation(op.target_qubits().front() + offset);
			},
			[offset](gates::PhaseOperation const& op) -> gates::QuantumGate {
				return gates::PhaseOperation(op.target_qubits().front() + offset);
			},
			[offset](gates::TGateOperation const& op) -> gates::QuantumGate {
				return gates::TGateOperation(op.target_qubits().front() + offset);
			},
			[offset](gates::CNOTOperation const& op) -> gates::QuantumGate {
				return gates::CNOTOperation(op.target_qubits().front() + offset,
		                                op.control_qubits().front() + offset);
			},
			[offset](gates::StateControlledReflectionOperation const& op)
					-> gates::QuantumGate {
				return gates::StateControlledReflectionOperation(
						shifted_qubits(op.control_qubits(), offset), op.control_states(),
						shifted_qubits(op.target_qubits(), offset), op.matrix_payload());
			},
			[offset](gates::StateControlledUnitaryOperation const& op)
					-> gates::QuantumGate {
				return gates::StateControlledUnitaryOperation(
						shifted_qubits(op.control_qubits(), offset), op.control_states(),
						shifted_qubits(op.target_qubits(), offset), op.matrix_payload(),
						op.conjugate_transpose());
			},
			[offset](
					gates::ControlledRGateOperation const& op) -> gates::QuantumGate {
				return gates::ControlledRGateOperation(
						op.target_qubits().front() + offset,
						shifted_qubits(op.control_qubits(), offset), op.theta(), op.phi(),
						op.lambda());
			},
			[offset](
					gates::ControlledPauliXOperation const& op) -> gates::QuantumGate {
				return gates::ControlledPauliXOperation(
						op.target_qubits().front() + offset,
						shifted_qubits(op.control_qubits(), offset));
			},
			[offset](
					gates::ControlledPauliYOperation const& op) -> gates::QuantumGate {
				return gates::ControlledPauliYOperation(
						op.target_qubits().front() + offset,
						shifted_qubits(op.control_qubits(), offset));
			},
			[offset](
					gates::ControlledPauliZOperation const& op) -> gates::QuantumGate {
				return gates::ControlledPauliZOperation(
						op.target_qubits().front() + offset,
						shifted_qubits(op.control_qubits(), offset));
			},
			[offset](
					gates::ControlledHadamardOperation const& op) -> gates::QuantumGate {
				return gates::ControlledHadamardOperation(
						op.target_qubits().front() + offset,
						shifted_qubits(op.control_qubits(), offset));
			},
			[offset](
					gates::ControlledPhaseOperation const& op) -> gates::QuantumGate {
				return gates::ControlledPhaseOperation(
						op.target_qubits().front() + offset,
						shifted_qubits(op.control_qubits(), offset));
			},
			[offset](
					gates::ControlledTGateOperation const& op) -> gates::QuantumGate {
				return gates::ControlledTGateOperation(
						op.target_qubits().front() + offset,
						shifted_qubits(op.control_qubits(), offset));
			},
			[offset](gates::RotateXOperation const& op) -> gates::QuantumGate {
				return gates::RotateXOperation(op.target_qubits().front() + offset,
		                                   op.angle());
			},
			[offset](gates::RotateYOperation const& op) -> gates::QuantumGate {
				return gates::RotateYOperation(op.target_qubits().front() + offset,
		                                   op.angle());
			},
			[offset](gates::RotateZOperation const& op) -> gates::QuantumGate {
				return gates::RotateZOperation(op.target_qubits().front() + offset,
		                                   op.angle());
			},
			[offset](
					gates::RotateAroundAxisOperation const& op) -> gates::QuantumGate {
				return gates::RotateAroundAxisOperation(
						op.target_qubits().front() + offset, op.angle(), op.axis());
			},
			[offset](
					gates::ControlledRotateXOperation const& op) -> gates::QuantumGate {
				return gates::ControlledRotateXOperation(
						op.target_qubits().front() + offset,
						shifted_qubits(op.control_qubits(), offset), op.angle());
			},
			[offset](
					gates::ControlledRotateYOperation const& op) -> gates::QuantumGate {
				return gates::ControlledRotateYOperation(
						op.target_qubits().front() + offset,
						shifted_qubits(op.control_qubits(), offset), op.angle());
			},
			[offset](
					gates::ControlledRotateZOperation const& op) -> gates::QuantumGate {
				return gates::ControlledRotateZOperation(
						op.target_qubits().front() + offset,
						shifted_qubits(op.control_qubits(), offset), op.angle());
			},
			[offset](gates::ControlledAxisRotationOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledAxisRotationOperation(
						op.target_qubits().front() + offset,
						shifted_qubits(op.control_qubits(), offset), op.angle(), op.axis());
			},
			[offset](gates::SwapOperation const& op) -> gates::QuantumGate {
				auto const targets = shifted_qubits(op.target_qubits(), offset);
				return gates::SwapOperation(targets[0], targets[1]);
			},
			[offset](gates::SqrtSwapOperation const& op) -> gates::QuantumGate {
				auto const targets = shifted_qubits(op.target_qubits(), offset);
				return gates::SqrtSwapOperation(targets[0], targets[1]);
			},
			[offset](gates::ControlledSwapOperation const& op) -> gates::QuantumGate {
				auto const targets = shifted_qubits(op.target_qubits(), offset);
				return gates::ControlledSwapOperation(
						targets[0], targets[1],
						shifted_qubits(op.control_qubits(), offset));
			},
			[offset](
					gates::ControlledSqrtSwapOperation const& op) -> gates::QuantumGate {
				auto const targets = shifted_qubits(op.target_qubits(), offset);
				return gates::ControlledSqrtSwapOperation(
						targets[0], targets[1],
						shifted_qubits(op.control_qubits(), offset));
			},
			[offset](
					gates::MultiQubitPhaseFlipOperation const& op) -> gates::QuantumGate {
				return gates::MultiQubitPhaseFlipOperation(
						shifted_qubits(op.target_qubits(), offset));
			},
			[offset](gates::MultiQubitPhaseShiftOperation const& op)
					-> gates::QuantumGate {
				return gates::MultiQubitPhaseShiftOperation(
						shifted_qubits(op.target_qubits(), offset), op.angle());
			},
			[offset](gates::PhaseGadgetOperation const& op) -> gates::QuantumGate {
				return gates::PhaseGadgetOperation(
						shifted_qubits(op.target_qubits(), offset), op.angle());
			},
			[offset](gates::ControlledPhaseGadgetOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPhaseGadgetOperation(
						shifted_qubits(op.control_qubits(), offset),
						shifted_qubits(op.target_qubits(), offset), op.angle());
			},
			[offset](gates::PauliStringOperation const& op) -> gates::QuantumGate {
				return gates::PauliStringOperation(
						op.paulis(), shifted_qubits(op.target_qubits(), offset));
			},
			[offset](gates::ControlledPauliStringOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPauliStringOperation(
						shifted_qubits(op.control_qubits(), offset), op.paulis(),
						shifted_qubits(op.target_qubits(), offset));
			},
			[offset](gates::PauliGadgetOperation const& op) -> gates::QuantumGate {
				return gates::PauliGadgetOperation(
						op.paulis(), shifted_qubits(op.target_qubits(), offset),
						op.angle());
			},
			[offset](gates::ControlledPauliGadgetOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPauliGadgetOperation(
						shifted_qubits(op.control_qubits(), offset), op.paulis(),
						shifted_qubits(op.target_qubits(), offset), op.angle());
			},
			[offset](gates::DiagonalMatrixOperation const& op) -> gates::QuantumGate {
				return gates::DiagonalMatrixOperation(
						shifted_qubits(op.target_qubits(), offset), op.diagonal());
			},
			[offset](gates::ControlledDiagonalMatrixOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledDiagonalMatrixOperation(
						shifted_qubits(op.control_qubits(), offset),
						shifted_qubits(op.target_qubits(), offset), op.diagonal());
			},
			[offset](gates::BasisProjectorOperation const& op) -> gates::QuantumGate {
				return gates::BasisProjectorOperation(
						shifted_qubits(op.target_qubits(), offset), op.outcomes());
			},
			[offset](gates::LogicalSubspaceProjectorOperation const& op)
					-> gates::QuantumGate {
				return gates::LogicalSubspaceProjectorOperation(
						shifted_qubits(op.ancilla_qubits(), offset), op.ancilla_state(),
						shifted_qubits(op.query_qubits(), offset), op.isometry());
			},
			[offset](gates::ProjectorPhaseOperation const& op) -> gates::QuantumGate {
				return gates::ProjectorPhaseOperation(
						shifted_qubits(op.control_qubits(), offset), op.control_states(),
						shifted_qubits(op.target_qubits(), offset), op.projector(),
						op.phase());
			},
			[offset](
					gates::ProjectorReflectionOperation const& op) -> gates::QuantumGate {
				return gates::ProjectorReflectionOperation(
						shifted_qubits(op.control_qubits(), offset), op.control_states(),
						shifted_qubits(op.target_qubits(), offset), op.projector());
			}};
	return std::visit(shift_visitor, gate);
}

inline auto controlled_gate_on_ones(gates::QuantumGate const& gate,
                                    std::vector<int> const& controls)
		-> gates::QuantumGate {
	auto control_visitor = gate_visitor{
			[&controls](gates::RGateOperation const& op) -> gates::QuantumGate {
				return gates::ControlledRGateOperation(op.target_qubits().front(),
		                                           controls, op.theta(), op.phi(),
		                                           op.lambda());
			},
			[&controls](gates::PauliXOperation const& op) -> gates::QuantumGate {
				return gates::ControlledPauliXOperation(op.target_qubits().front(),
		                                            controls);
			},
			[&controls](gates::PauliYOperation const& op) -> gates::QuantumGate {
				return gates::ControlledPauliYOperation(op.target_qubits().front(),
		                                            controls);
			},
			[&controls](gates::PauliZOperation const& op) -> gates::QuantumGate {
				return gates::ControlledPauliZOperation(op.target_qubits().front(),
		                                            controls);
			},
			[&controls](gates::HadamardOperation const& op) -> gates::QuantumGate {
				return gates::ControlledHadamardOperation(op.target_qubits().front(),
		                                              controls);
			},
			[&controls](gates::PhaseOperation const& op) -> gates::QuantumGate {
				return gates::ControlledPhaseOperation(op.target_qubits().front(),
		                                           controls);
			},
			[&controls](gates::TGateOperation const& op) -> gates::QuantumGate {
				return gates::ControlledTGateOperation(op.target_qubits().front(),
		                                           controls);
			},
			[&controls](gates::CNOTOperation const& op) -> gates::QuantumGate {
				return gates::ControlledPauliXOperation(
						op.target_qubits().front(),
						prepend_controls(controls, op.control_qubits()));
			},
			[&controls](gates::StateControlledReflectionOperation const& op)
					-> gates::QuantumGate {
				return gates::StateControlledReflectionOperation(
						prepend_controls(controls, op.control_qubits()),
						prepend_states(controls.size(), op.control_states()),
						op.target_qubits(), op.matrix_payload());
			},
			[&controls](gates::StateControlledUnitaryOperation const& op)
					-> gates::QuantumGate {
				return gates::StateControlledUnitaryOperation(
						prepend_controls(controls, op.control_qubits()),
						prepend_states(controls.size(), op.control_states()),
						op.target_qubits(), op.matrix_payload(), op.conjugate_transpose());
			},
			[&controls](
					gates::ControlledRGateOperation const& op) -> gates::QuantumGate {
				return gates::ControlledRGateOperation(
						op.target_qubits().front(),
						prepend_controls(controls, op.control_qubits()), op.theta(),
						op.phi(), op.lambda());
			},
			[&controls](
					gates::ControlledPauliXOperation const& op) -> gates::QuantumGate {
				return gates::ControlledPauliXOperation(
						op.target_qubits().front(),
						prepend_controls(controls, op.control_qubits()));
			},
			[&controls](
					gates::ControlledPauliYOperation const& op) -> gates::QuantumGate {
				return gates::ControlledPauliYOperation(
						op.target_qubits().front(),
						prepend_controls(controls, op.control_qubits()));
			},
			[&controls](
					gates::ControlledPauliZOperation const& op) -> gates::QuantumGate {
				return gates::ControlledPauliZOperation(
						op.target_qubits().front(),
						prepend_controls(controls, op.control_qubits()));
			},
			[&controls](
					gates::ControlledHadamardOperation const& op) -> gates::QuantumGate {
				return gates::ControlledHadamardOperation(
						op.target_qubits().front(),
						prepend_controls(controls, op.control_qubits()));
			},
			[&controls](
					gates::ControlledPhaseOperation const& op) -> gates::QuantumGate {
				return gates::ControlledPhaseOperation(
						op.target_qubits().front(),
						prepend_controls(controls, op.control_qubits()));
			},
			[&controls](
					gates::ControlledTGateOperation const& op) -> gates::QuantumGate {
				return gates::ControlledTGateOperation(
						op.target_qubits().front(),
						prepend_controls(controls, op.control_qubits()));
			},
			[&controls](gates::RotateXOperation const& op) -> gates::QuantumGate {
				return gates::ControlledRotateXOperation(op.target_qubits().front(),
		                                             controls, op.angle());
			},
			[&controls](gates::RotateYOperation const& op) -> gates::QuantumGate {
				return gates::ControlledRotateYOperation(op.target_qubits().front(),
		                                             controls, op.angle());
			},
			[&controls](gates::RotateZOperation const& op) -> gates::QuantumGate {
				return gates::ControlledRotateZOperation(op.target_qubits().front(),
		                                             controls, op.angle());
			},
			[&controls](
					gates::RotateAroundAxisOperation const& op) -> gates::QuantumGate {
				return gates::ControlledAxisRotationOperation(
						op.target_qubits().front(), controls, op.angle(), op.axis());
			},
			[&controls](
					gates::ControlledRotateXOperation const& op) -> gates::QuantumGate {
				return gates::ControlledRotateXOperation(
						op.target_qubits().front(),
						prepend_controls(controls, op.control_qubits()), op.angle());
			},
			[&controls](
					gates::ControlledRotateYOperation const& op) -> gates::QuantumGate {
				return gates::ControlledRotateYOperation(
						op.target_qubits().front(),
						prepend_controls(controls, op.control_qubits()), op.angle());
			},
			[&controls](
					gates::ControlledRotateZOperation const& op) -> gates::QuantumGate {
				return gates::ControlledRotateZOperation(
						op.target_qubits().front(),
						prepend_controls(controls, op.control_qubits()), op.angle());
			},
			[&controls](gates::ControlledAxisRotationOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledAxisRotationOperation(
						op.target_qubits().front(),
						prepend_controls(controls, op.control_qubits()), op.angle(),
						op.axis());
			},
			[&controls](gates::SwapOperation const& op) -> gates::QuantumGate {
				auto const targets = op.target_qubits();
				return gates::ControlledSwapOperation(targets[0], targets[1], controls);
			},
			[&controls](gates::SqrtSwapOperation const& op) -> gates::QuantumGate {
				auto const targets = op.target_qubits();
				return gates::ControlledSqrtSwapOperation(targets[0], targets[1],
		                                              controls);
			},
			[&controls](
					gates::ControlledSwapOperation const& op) -> gates::QuantumGate {
				auto const targets = op.target_qubits();
				return gates::ControlledSwapOperation(
						targets[0], targets[1],
						prepend_controls(controls, op.control_qubits()));
			},
			[&controls](
					gates::ControlledSqrtSwapOperation const& op) -> gates::QuantumGate {
				auto const targets = op.target_qubits();
				return gates::ControlledSqrtSwapOperation(
						targets[0], targets[1],
						prepend_controls(controls, op.control_qubits()));
			},
			[&controls](
					gates::MultiQubitPhaseFlipOperation const& op) -> gates::QuantumGate {
				auto targets = prepend_controls(controls, op.target_qubits());
				return gates::MultiQubitPhaseFlipOperation(std::move(targets));
			},
			[&controls](gates::MultiQubitPhaseShiftOperation const& op)
					-> gates::QuantumGate {
				auto targets = prepend_controls(controls, op.target_qubits());
				return gates::MultiQubitPhaseShiftOperation(std::move(targets),
		                                                op.angle());
			},
			[&controls](gates::PhaseGadgetOperation const& op) -> gates::QuantumGate {
				return gates::ControlledPhaseGadgetOperation(
						controls, op.target_qubits(), op.angle());
			},
			[&controls](gates::ControlledPhaseGadgetOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPhaseGadgetOperation(
						prepend_controls(controls, op.control_qubits()), op.target_qubits(),
						op.angle());
			},
			[&controls](gates::PauliStringOperation const& op) -> gates::QuantumGate {
				return gates::ControlledPauliStringOperation(controls, op.paulis(),
		                                                 op.target_qubits());
			},
			[&controls](gates::ControlledPauliStringOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPauliStringOperation(
						prepend_controls(controls, op.control_qubits()), op.paulis(),
						op.target_qubits());
			},
			[&controls](gates::PauliGadgetOperation const& op) -> gates::QuantumGate {
				return gates::ControlledPauliGadgetOperation(
						controls, op.paulis(), op.target_qubits(), op.angle());
			},
			[&controls](gates::ControlledPauliGadgetOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPauliGadgetOperation(
						prepend_controls(controls, op.control_qubits()), op.paulis(),
						op.target_qubits(), op.angle());
			},
			[&controls](
					gates::DiagonalMatrixOperation const& op) -> gates::QuantumGate {
				return gates::ControlledDiagonalMatrixOperation(
						controls, op.target_qubits(), op.diagonal());
			},
			[&controls](gates::ControlledDiagonalMatrixOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledDiagonalMatrixOperation(
						prepend_controls(controls, op.control_qubits()), op.target_qubits(),
						op.diagonal());
			},
			[](gates::BasisProjectorOperation const& op) -> gates::QuantumGate {
				return op;
			},
			[](gates::LogicalSubspaceProjectorOperation const& op)
					-> gates::QuantumGate { return op; },
			[&controls](
					gates::ProjectorPhaseOperation const& op) -> gates::QuantumGate {
				return gates::ProjectorPhaseOperation(
						prepend_controls(controls, op.control_qubits()),
						prepend_states(controls.size(), op.control_states()),
						op.target_qubits(), op.projector(), op.phase());
			},
			[&controls](
					gates::ProjectorReflectionOperation const& op) -> gates::QuantumGate {
				return gates::ProjectorReflectionOperation(
						prepend_controls(controls, op.control_qubits()),
						prepend_states(controls.size(), op.control_states()),
						op.target_qubits(), op.projector());
			}};
	return std::visit(control_visitor, gate);
}

}  // namespace detail
}  // namespace qsvt_tools::circuit

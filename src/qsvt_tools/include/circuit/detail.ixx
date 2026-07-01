module;

#include "config/eigen.hpp"

#include <spdlog/spdlog.h>
#include <bit>
#include <cmath>
#include <complex>
#include <expected>
#include <Eigen/Eigen>
#include <fmt/format.h>
#include <functional>
#include <numbers>
#include <range/v3/view/transform.hpp>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

export module qsvt.tools.circuit:impl;
import :core;
import :utils;
import qsvt.tools.encoding;
import qsvt.tools.encoding.projected;
import qsvt.tools.gates;
import conversion;
import quest;

export namespace qsvt_tools::circuit::detail {

template <typename... Callable>
struct gate_visitor : Callable... {
	using Callable::operator()...;
};

inline auto wx_to_reflection_phases(std::vector<double> const& phases,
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
                             LogicalSubspaceLayout const& layout) -> void {
	circuit.operations().emplace_back(gates::LogicalSubspaceProjectorOp(
			layout.ancilla_qubits, layout.ancilla_state, layout.query_qubits,
			layout.isometry));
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
		BuildFn&& build) -> std::optional<Circuit> {
	using block_encoding_type = block_encoding::BlockEncoding<Eigen::MatrixXcd>;

	auto resolve_block_encoding = [&]() -> std::optional<block_encoding_type> {
		return block_encoding_factory
		           ? block_encoding_factory(matrix)
		           : block_encoding::create_block_encoding(matrix);
	};

	return resolve_block_encoding()
	    .or_else([failure_message]() -> std::optional<block_encoding_type> {
				spdlog::error("{}", failure_message);
				return std::nullopt;
			})
	    .and_then([&](block_encoding_type const& original_encoding)
	                  -> std::optional<Circuit> {
				return std::invoke(std::forward<BuildFn>(build), original_encoding);
			});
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
			[offset](
					gates::StateControlledReflectionOp const& op) -> gates::QuantumGate {
				return gates::StateControlledReflectionOp(
						shifted_qubits(op.control_qubits(), offset), op.control_states(),
						shifted_qubits(op.target_qubits(), offset), op.isometry());
			},
			[offset](
					gates::StateControlledUnitaryOp const& op) -> gates::QuantumGate {
				return gates::StateControlledUnitaryOp(
						shifted_qubits(op.control_qubits(), offset), op.control_states(),
						shifted_qubits(op.target_qubits(), offset), op.unitary(),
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
			[offset](gates::ControlledAxisRotation const& op) -> gates::QuantumGate {
				return gates::ControlledAxisRotation(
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
			[offset](
					gates::LogicalSubspaceProjectorOp const& op) -> gates::QuantumGate {
				return gates::LogicalSubspaceProjectorOp(
						shifted_qubits(op.ancilla_qubits(), offset), op.ancilla_state(),
						shifted_qubits(op.query_qubits(), offset), op.isometry());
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
			[&controls](
					gates::StateControlledReflectionOp const& op) -> gates::QuantumGate {
				return gates::StateControlledReflectionOp(
						prepend_controls(controls, op.control_qubits()),
						prepend_states(controls.size(), op.control_states()),
						op.target_qubits(), op.isometry());
			},
			[&controls](
					gates::StateControlledUnitaryOp const& op) -> gates::QuantumGate {
				return gates::StateControlledUnitaryOp(
						prepend_controls(controls, op.control_qubits()),
						prepend_states(controls.size(), op.control_states()),
						op.target_qubits(), op.unitary(), op.conjugate_transpose());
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
				return gates::ControlledAxisRotation(op.target_qubits().front(),
		                                         controls, op.angle(), op.axis());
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
			[&controls](
					gates::ControlledAxisRotation const& op) -> gates::QuantumGate {
				return gates::ControlledAxisRotation(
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
			[](gates::LogicalSubspaceProjectorOp const& op) -> gates::QuantumGate {
				return op;
			}};
	return std::visit(control_visitor, gate);
}

}  // namespace qsvt_tools::circuit::detail
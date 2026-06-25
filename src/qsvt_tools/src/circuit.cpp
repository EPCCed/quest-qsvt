#include "circuit.hpp"
#include "circuit_utils.hpp"
#include "conversion.hpp"
#include "encoding/block_encoding.hpp"
#include "encoding/hermitianisation.hpp"
#include "encoding/projected_unitary_encoding.hpp"
#include "gates.hpp"

#include "config/eigen.hpp"

#include <spdlog/spdlog.h>
#include <bit>
#include <cmath>
#include <complex>
#include <expected>
#include <Eigen/Eigen>
#include <functional>
#include <numbers>
#include <range/v3/view/transform.hpp>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace qsvt_tools::circuit {

namespace {
template <typename... Callable>
struct gate_visitor : Callable... {
	using Callable::operator()...;
};

auto wx_to_reflection_phases(std::vector<double> const& phases, double lambda)
		-> std::vector<double> {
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

auto postselection_to_parity(qsvt_tools::GQSVTPostselection requested)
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

auto append_projector(Circuit& circuit,
                      LogicalSubspaceLayout const& layout) -> void {
	circuit.operations().emplace_back(gates::LogicalSubspaceProjectorOp(
			layout.ancilla_qubits, layout.ancilla_state, layout.query_qubits,
			layout.isometry));
}

auto make_direct_layout(
		encoding::ProjectedUnitaryEncodingCircuit const& projected_encoding,
		qsvt_tools::GQSVTStrategy strategy,
		qsvt_tools::GQSVTPostselection requested_postselection)
		-> GeneralizedCircuitLayout {
	GeneralizedCircuitLayout layout;
	layout.strategy = strategy;
	layout.parity = postselection_to_parity(requested_postselection);
	layout.query_qubits = contiguous_qubit_range(1, projected_encoding.num_qubits);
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

auto make_hermitianized_layout(
		encoding::ProjectedUnitaryEncodingCircuit const& projected_encoding,
		qsvt_tools::GQSVTPostselection requested_postselection)
		-> GeneralizedCircuitLayout {
	GeneralizedCircuitLayout layout;
	layout.strategy = qsvt_tools::GQSVTStrategy::Hermitianized;
	layout.parity = postselection_to_parity(requested_postselection);
	layout.query_qubits = contiguous_qubit_range(2, projected_encoding.num_qubits);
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

auto make_multiplication_layout(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		qsvt_tools::GQSVTPostselection requested_postselection)
		-> GeneralizedCircuitLayout {
	auto const query_qubits = contiguous_qubit_range(2, encoding.num_qubits);
	GeneralizedCircuitLayout layout;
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
				.isometry = requested_postselection ==
						             qsvt_tools::GQSVTPostselection::Odd
						     ? encoding.left.layout.isometry
						     : encoding.right.layout.isometry,
		};
	}
	return layout;
}

template <typename BuildFn>
auto with_block_encoding(
		Eigen::MatrixXcd const& matrix,
		std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
				Eigen::MatrixXcd const&)> const& block_encoding_factory,
		std::string_view failure_message,
		BuildFn&& build) -> std::optional<Circuit> {
	using block_encoding_type =
			block_encoding::BlockEncoding<Eigen::MatrixXcd>;

	auto resolve_block_encoding = [&]() -> std::optional<block_encoding_type> {
		return block_encoding_factory ? block_encoding_factory(matrix)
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

auto prepend_controls(std::vector<int> const& controls,
                      std::vector<int> const& existing_controls)
		-> std::vector<int> {
	auto updated = controls;
	updated.insert(updated.end(), existing_controls.begin(),
	               existing_controls.end());
	return updated;
}

auto prepend_states(std::size_t control_count,
                    std::vector<int> const& existing_states)
		-> std::vector<int> {
	std::vector<int> updated(control_count, 1);
	updated.insert(updated.end(), existing_states.begin(), existing_states.end());
	return updated;
}

auto shifted_gate(gates::QuantumGate const& gate, int offset)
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
			[offset](gates::StateControlledReflectionOp const& op)
					-> gates::QuantumGate {
				return gates::StateControlledReflectionOp(
						shifted_qubits(op.control_qubits(), offset),
						op.control_states(), shifted_qubits(op.target_qubits(), offset),
						op.isometry());
			},
			[offset](gates::StateControlledUnitaryOp const& op)
					-> gates::QuantumGate {
				return gates::StateControlledUnitaryOp(
						shifted_qubits(op.control_qubits(), offset),
						op.control_states(), shifted_qubits(op.target_qubits(), offset),
						op.unitary(), op.conjugate_transpose());
			},
			[offset](gates::ControlledRGateOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledRGateOperation(
						op.target_qubits().front() + offset,
						shifted_qubits(op.control_qubits(), offset), op.theta(), op.phi(),
						op.lambda());
			},
			[offset](gates::ControlledPauliXOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPauliXOperation(
						op.target_qubits().front() + offset,
						shifted_qubits(op.control_qubits(), offset));
			},
			[offset](gates::ControlledPauliYOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPauliYOperation(
						op.target_qubits().front() + offset,
						shifted_qubits(op.control_qubits(), offset));
			},
			[offset](gates::ControlledPauliZOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPauliZOperation(
						op.target_qubits().front() + offset,
						shifted_qubits(op.control_qubits(), offset));
			},
			[offset](gates::ControlledHadamardOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledHadamardOperation(
						op.target_qubits().front() + offset,
						shifted_qubits(op.control_qubits(), offset));
			},
			[offset](gates::ControlledPhaseOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPhaseOperation(
						op.target_qubits().front() + offset,
						shifted_qubits(op.control_qubits(), offset));
			},
			[offset](gates::ControlledTGateOperation const& op)
					-> gates::QuantumGate {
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
			[offset](gates::RotateAroundAxisOperation const& op)
					-> gates::QuantumGate {
				return gates::RotateAroundAxisOperation(
						op.target_qubits().front() + offset, op.angle(), op.axis());
			},
			[offset](gates::ControlledRotateXOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledRotateXOperation(
						op.target_qubits().front() + offset,
						shifted_qubits(op.control_qubits(), offset), op.angle());
			},
			[offset](gates::ControlledRotateYOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledRotateYOperation(
						op.target_qubits().front() + offset,
						shifted_qubits(op.control_qubits(), offset), op.angle());
			},
			[offset](gates::ControlledRotateZOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledRotateZOperation(
						op.target_qubits().front() + offset,
						shifted_qubits(op.control_qubits(), offset), op.angle());
			},
			[offset](gates::ControlledRotateAroundAxisOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledRotateAroundAxisOperation(
						op.target_qubits().front() + offset,
						shifted_qubits(op.control_qubits(), offset), op.angle(),
						op.axis());
			},
			[offset](gates::SwapOperation const& op) -> gates::QuantumGate {
				auto const targets = shifted_qubits(op.target_qubits(), offset);
				return gates::SwapOperation(targets[0], targets[1]);
			},
			[offset](gates::SqrtSwapOperation const& op) -> gates::QuantumGate {
				auto const targets = shifted_qubits(op.target_qubits(), offset);
				return gates::SqrtSwapOperation(targets[0], targets[1]);
			},
			[offset](gates::ControlledSwapOperation const& op)
					-> gates::QuantumGate {
				auto const targets = shifted_qubits(op.target_qubits(), offset);
				return gates::ControlledSwapOperation(
						targets[0], targets[1],
						shifted_qubits(op.control_qubits(), offset));
			},
			[offset](gates::ControlledSqrtSwapOperation const& op)
					-> gates::QuantumGate {
				auto const targets = shifted_qubits(op.target_qubits(), offset);
				return gates::ControlledSqrtSwapOperation(
						targets[0], targets[1],
						shifted_qubits(op.control_qubits(), offset));
			},
			[offset](gates::MultiQubitPhaseFlipOperation const& op)
					-> gates::QuantumGate {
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
			[offset](gates::PauliStringOperation const& op)
					-> gates::QuantumGate {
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
			[offset](gates::DiagonalMatrixOperation const& op)
					-> gates::QuantumGate {
				return gates::DiagonalMatrixOperation(
						shifted_qubits(op.target_qubits(), offset), op.diagonal());
			},
			[offset](gates::ControlledDiagonalMatrixOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledDiagonalMatrixOperation(
						shifted_qubits(op.control_qubits(), offset),
						shifted_qubits(op.target_qubits(), offset), op.diagonal());
			},
			[offset](gates::BasisProjectorOperation const& op)
					-> gates::QuantumGate {
				return gates::BasisProjectorOperation(
						shifted_qubits(op.target_qubits(), offset), op.outcomes());
			},
			[offset](gates::LogicalSubspaceProjectorOp const& op)
					-> gates::QuantumGate {
				return gates::LogicalSubspaceProjectorOp(
						shifted_qubits(op.ancilla_qubits(), offset), op.ancilla_state(),
						shifted_qubits(op.query_qubits(), offset), op.isometry());
			}};
	return std::visit(shift_visitor, gate);
}

auto controlled_gate_on_ones(gates::QuantumGate const& gate,
                             std::vector<int> const& controls)
		-> gates::QuantumGate {
	auto control_visitor = gate_visitor{
			[&controls](gates::RGateOperation const& op) -> gates::QuantumGate {
				return gates::ControlledRGateOperation(
						op.target_qubits().front(), controls, op.theta(), op.phi(),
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
			[&controls](gates::StateControlledReflectionOp const& op)
					-> gates::QuantumGate {
				return gates::StateControlledReflectionOp(
						prepend_controls(controls, op.control_qubits()),
						prepend_states(controls.size(), op.control_states()),
						op.target_qubits(), op.isometry());
			},
			[&controls](gates::StateControlledUnitaryOp const& op)
					-> gates::QuantumGate {
				return gates::StateControlledUnitaryOp(
						prepend_controls(controls, op.control_qubits()),
						prepend_states(controls.size(), op.control_states()),
						op.target_qubits(), op.unitary(), op.conjugate_transpose());
			},
			[&controls](gates::ControlledRGateOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledRGateOperation(
						op.target_qubits().front(),
						prepend_controls(controls, op.control_qubits()), op.theta(),
						op.phi(), op.lambda());
			},
			[&controls](gates::ControlledPauliXOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPauliXOperation(
						op.target_qubits().front(),
						prepend_controls(controls, op.control_qubits()));
			},
			[&controls](gates::ControlledPauliYOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPauliYOperation(
						op.target_qubits().front(),
						prepend_controls(controls, op.control_qubits()));
			},
			[&controls](gates::ControlledPauliZOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPauliZOperation(
						op.target_qubits().front(),
						prepend_controls(controls, op.control_qubits()));
			},
			[&controls](gates::ControlledHadamardOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledHadamardOperation(
						op.target_qubits().front(),
						prepend_controls(controls, op.control_qubits()));
			},
			[&controls](gates::ControlledPhaseOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPhaseOperation(
						op.target_qubits().front(),
						prepend_controls(controls, op.control_qubits()));
			},
			[&controls](gates::ControlledTGateOperation const& op)
					-> gates::QuantumGate {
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
			[&controls](gates::RotateAroundAxisOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledRotateAroundAxisOperation(
						op.target_qubits().front(), controls, op.angle(), op.axis());
			},
			[&controls](gates::ControlledRotateXOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledRotateXOperation(
						op.target_qubits().front(),
						prepend_controls(controls, op.control_qubits()), op.angle());
			},
			[&controls](gates::ControlledRotateYOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledRotateYOperation(
						op.target_qubits().front(),
						prepend_controls(controls, op.control_qubits()), op.angle());
			},
			[&controls](gates::ControlledRotateZOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledRotateZOperation(
						op.target_qubits().front(),
						prepend_controls(controls, op.control_qubits()), op.angle());
			},
			[&controls](gates::ControlledRotateAroundAxisOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledRotateAroundAxisOperation(
						op.target_qubits().front(),
						prepend_controls(controls, op.control_qubits()), op.angle(),
						op.axis());
			},
			[&controls](gates::SwapOperation const& op) -> gates::QuantumGate {
				auto const targets = op.target_qubits();
				return gates::ControlledSwapOperation(targets[0], targets[1],
				                                      controls);
			},
			[&controls](gates::SqrtSwapOperation const& op) -> gates::QuantumGate {
				auto const targets = op.target_qubits();
				return gates::ControlledSqrtSwapOperation(targets[0], targets[1],
				                                          controls);
			},
			[&controls](gates::ControlledSwapOperation const& op)
					-> gates::QuantumGate {
				auto const targets = op.target_qubits();
				return gates::ControlledSwapOperation(
						targets[0], targets[1],
						prepend_controls(controls, op.control_qubits()));
			},
			[&controls](gates::ControlledSqrtSwapOperation const& op)
					-> gates::QuantumGate {
				auto const targets = op.target_qubits();
				return gates::ControlledSqrtSwapOperation(
						targets[0], targets[1],
						prepend_controls(controls, op.control_qubits()));
			},
			[&controls](gates::MultiQubitPhaseFlipOperation const& op)
					-> gates::QuantumGate {
				auto targets = prepend_controls(controls, op.target_qubits());
				return gates::MultiQubitPhaseFlipOperation(std::move(targets));
			},
			[&controls](gates::MultiQubitPhaseShiftOperation const& op)
					-> gates::QuantumGate {
				auto targets = prepend_controls(controls, op.target_qubits());
				return gates::MultiQubitPhaseShiftOperation(std::move(targets),
				                                            op.angle());
			},
			[&controls](gates::PhaseGadgetOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPhaseGadgetOperation(
						controls, op.target_qubits(), op.angle());
			},
			[&controls](gates::ControlledPhaseGadgetOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPhaseGadgetOperation(
						prepend_controls(controls, op.control_qubits()),
						op.target_qubits(), op.angle());
			},
			[&controls](gates::PauliStringOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPauliStringOperation(
						controls, op.paulis(), op.target_qubits());
			},
			[&controls](gates::ControlledPauliStringOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPauliStringOperation(
						prepend_controls(controls, op.control_qubits()), op.paulis(),
						op.target_qubits());
			},
			[&controls](gates::PauliGadgetOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPauliGadgetOperation(
						controls, op.paulis(), op.target_qubits(), op.angle());
			},
			[&controls](gates::ControlledPauliGadgetOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledPauliGadgetOperation(
						prepend_controls(controls, op.control_qubits()), op.paulis(),
						op.target_qubits(), op.angle());
			},
			[&controls](gates::DiagonalMatrixOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledDiagonalMatrixOperation(
						controls, op.target_qubits(), op.diagonal());
			},
			[&controls](gates::ControlledDiagonalMatrixOperation const& op)
					-> gates::QuantumGate {
				return gates::ControlledDiagonalMatrixOperation(
						prepend_controls(controls, op.control_qubits()),
						op.target_qubits(), op.diagonal());
			},
			[](gates::BasisProjectorOperation const& op) -> gates::QuantumGate {
				return op;
			},
			[](gates::LogicalSubspaceProjectorOp const& op) -> gates::QuantumGate {
				return op;
			}};
	return std::visit(control_visitor, gate);
}
}  // namespace

auto LogicalSubspaceLayout::shifted(int offset) const -> LogicalSubspaceLayout {
	auto shifted_qubits = [offset](std::vector<int> const& qubits) {
		auto out = qubits;
		for (auto& qubit : out) {
			qubit += offset;
		}
		return out;
	};
	return LogicalSubspaceLayout{
			.ancilla_qubits = shifted_qubits(ancilla_qubits),
			.ancilla_state = ancilla_state,
			.query_qubits = shifted_qubits(query_qubits),
			.isometry = isometry,
	};
}

auto GeneralizedCircuitLayout::shifted(int offset) const
		-> GeneralizedCircuitLayout {
	auto shifted_query = query_qubits;
	for (auto& qubit : shifted_query) {
		qubit += offset;
	}
	return GeneralizedCircuitLayout{
			.strategy = strategy,
			.parity = parity,
			.query_qubits = std::move(shifted_query),
			.input = input.shifted(offset),
			.output = output ? std::optional<LogicalSubspaceLayout>{output->shifted(offset)}
			                 : std::nullopt,
	};
}

auto GeneralizedCircuitLayout::total_qubits() const -> int {
	int max_index = -1;
	auto visit_qubits = [&max_index](std::vector<int> const& qubits) {
		for (int qubit : qubits) {
			max_index = std::max(max_index, qubit);
		}
	};
	visit_qubits(query_qubits);
	visit_qubits(input.ancilla_qubits);
	visit_qubits(input.query_qubits);
	if (output) {
		visit_qubits(output->ancilla_qubits);
		visit_qubits(output->query_qubits);
	}
	return std::max(1, max_index + 1);
}

auto embed_logical_state(LogicalSubspaceLayout const& layout,
                         Eigen::VectorXcd const& logical_state,
                         int total_qubits) -> std::optional<Eigen::VectorXcd> {
	if (layout.query_qubits.empty() || layout.isometry.rows() == 0 ||
	    layout.isometry.cols() == 0 ||
	    logical_state.size() > layout.isometry.cols()) {
		return std::nullopt;
	}

	Eigen::VectorXcd logical =
			Eigen::VectorXcd::Zero(layout.isometry.cols());
	logical.head(logical_state.size()) = logical_state;
	Eigen::VectorXcd const embedded_query = (layout.isometry * logical).eval();

	Eigen::VectorXcd full =
			Eigen::VectorXcd::Zero(static_cast<Eigen::Index>(1ULL << total_qubits));
	auto const full_size = static_cast<std::size_t>(full.size());
	for (Eigen::Index basis = 0; basis < embedded_query.size(); ++basis) {
		std::size_t index = 0;
		for (std::size_t bit = 0; bit < layout.query_qubits.size(); ++bit) {
			if (((static_cast<std::size_t>(basis) >> bit) & 1U) != 0U) {
				index |= (std::size_t{1} << layout.query_qubits[bit]);
			}
		}
		for (std::size_t bit = 0; bit < layout.ancilla_qubits.size(); ++bit) {
			if (layout.ancilla_state[bit] == 1) {
				index |= (std::size_t{1} << layout.ancilla_qubits[bit]);
			}
		}
		if (index >= full_size) {
			return std::nullopt;
		}
		full(static_cast<Eigen::Index>(index)) = embedded_query(basis);
	}
	return full;
}

auto extract_logical_state(Eigen::VectorXcd const& state,
                           LogicalSubspaceLayout const& layout)
		-> std::optional<Eigen::VectorXcd> {
	if (layout.query_qubits.empty() || layout.isometry.rows() == 0 ||
	    layout.isometry.cols() == 0 || state.size() <= 0) {
		return std::nullopt;
	}

	auto const state_size = static_cast<std::uint64_t>(state.size());
	if (!std::has_single_bit(state_size)) {
		return std::nullopt;
	}

	Eigen::VectorXcd query_state =
			Eigen::VectorXcd::Zero(layout.isometry.rows());
	auto const state_size_limit = static_cast<std::size_t>(state.size());
	for (Eigen::Index basis = 0; basis < query_state.size(); ++basis) {
		std::size_t index = 0;
		for (std::size_t bit = 0; bit < layout.query_qubits.size(); ++bit) {
			if (((static_cast<std::size_t>(basis) >> bit) & 1U) != 0U) {
				index |= (std::size_t{1} << layout.query_qubits[bit]);
			}
		}
		for (std::size_t bit = 0; bit < layout.ancilla_qubits.size(); ++bit) {
			if (layout.ancilla_state[bit] == 1) {
				index |= (std::size_t{1} << layout.ancilla_qubits[bit]);
			}
		}
		if (index >= state_size_limit) {
			return std::nullopt;
		}
		query_state(basis) = state(static_cast<Eigen::Index>(index));
	}
	return (layout.isometry.adjoint() * query_state).eval();
}

auto postselect_logical_subspace(Qureg& qureg,
                                 LogicalSubspaceLayout const& layout,
                                 bool renormalize,
                                 double probability_tolerance) -> bool {
	if (!layout.ancilla_qubits.empty()) {
		auto outcomes = layout.ancilla_state;
		applyMultiQubitProjector(
				qureg, const_cast<int*>(layout.ancilla_qubits.data()), outcomes.data(),
				static_cast<int>(layout.ancilla_qubits.size()));
		double const prob = calcTotalProb(qureg);
		if (prob <= probability_tolerance) {
			return false;
		}
		if (renormalize) {
			setQuregToRenormalized(qureg);
		}
	}

	if (layout.isometry.size() != 0) {
		auto projector_matr =
				conversion::eigen_to_compmatr(projector_from_isometry(layout.isometry));
		leftapplyCompMatr(qureg, layout.query_qubits, projector_matr);
		destroyCompMatr(projector_matr);
		double const prob = calcTotalProb(qureg);
		if (prob <= probability_tolerance) {
			return false;
		}
		if (renormalize) {
			setQuregToRenormalized(qureg);
		}
	}
	return true;
}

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
	operations_.emplace_back(gates::ControlledRotateAroundAxisOperation(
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
			generalized_layout_ ? std::optional<GeneralizedCircuitLayout>{
					generalized_layout_->shifted(offset)}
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

std::optional<Circuit> Circuit::build_gqsvt_circuit(
		int gqsp_ancilla,
		int herm_ancilla,
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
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

std::optional<Circuit> Circuit::build_gqsvt_circuit(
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

std::optional<Circuit> Circuit::build_qsvt_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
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
	auto append_phase = [&circuit](encoding::ProjectorCircuit const& projector,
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

std::optional<Circuit> Circuit::build_qsvt_circuit(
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

std::optional<Circuit> Circuit::build_qubitized_qsp_circuit(
		int qsp_ancilla,
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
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

std::optional<Circuit> Circuit::build_qubitized_qsp_circuit(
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

std::optional<Circuit> Circuit::build_qubitized_qsp_circuit(
		int qsp_ancilla,
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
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

std::optional<Circuit> Circuit::build_qubitized_qsp_circuit(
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

// Helper visitor for applying gate operations
struct ApplyVisitor {
	Qureg& qureg;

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

void Circuit::apply(Qureg& qureg) const {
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
				return gates::ControlledRotateAroundAxisOperation(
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
					gates::ControlledRotateAroundAxisOperation const& op)
					-> gates::QuantumGate {
				auto updated_target = op.target_qubits().front() + index_shift;
				return gates::ControlledRotateAroundAxisOperation(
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
			generalized_layout_ ? std::optional<GeneralizedCircuitLayout>{
					generalized_layout_->shifted(index_shift)}
			                  : std::nullopt};
}

namespace {

auto build_direct_generalized_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<Eigen::Matrix2cd> const& control_gates,
		qsvt_tools::GQSVTPostselection requested_postselection)
		-> std::optional<Circuit> {
	auto circuit = Circuit::build_qubitized_qsp_circuit(0, encoding, control_gates);
	if (!circuit) {
		return std::nullopt;
	}
	circuit->set_generalized_layout(make_direct_layout(
			encoding, qsvt_tools::GQSVTStrategy::DirectHermitian,
			requested_postselection));
	return circuit;
}

auto build_hermitianized_generalized_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<Eigen::Matrix2cd> const& control_gates,
		qsvt_tools::GQSVTPostselection requested_postselection)
		-> std::optional<Circuit> {
	auto circuit = Circuit::build_gqsvt_circuit(0, 1, encoding, control_gates);
	if (!circuit) {
		return std::nullopt;
	}
	circuit->set_generalized_layout(
			make_hermitianized_layout(encoding, requested_postselection));
	return circuit;
}

auto build_multiplication_generalized_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& source_encoding,
		std::vector<Eigen::Matrix2cd> const& control_gates,
		qsvt_tools::GQSVTPostselection requested_postselection)
		-> std::optional<Circuit> {
	if (requested_postselection == qsvt_tools::GQSVTPostselection::None) {
		spdlog::error("Multiplication route requires odd or even postselection");
		return std::nullopt;
	}

	auto product_encoding = encoding::multiply_adjoint_self(source_encoding);
	if (!product_encoding) {
		spdlog::error("Failed to build circuit-native multiplication encoding");
		return std::nullopt;
	}

	auto circuit =
			Circuit::build_qubitized_qsp_circuit(0, *product_encoding, control_gates);
	if (!circuit) {
		return std::nullopt;
	}

	if (requested_postselection == qsvt_tools::GQSVTPostselection::Odd) {
		append_projector(*circuit, LogicalSubspaceLayout{
				                           .ancilla_qubits = {0, 1},
				                           .ancilla_state = {0, 0},
				                           .query_qubits =
						                           contiguous_qubit_range(2,
						                                                source_encoding.num_qubits),
				                           .isometry =
						                           source_encoding.right.layout.isometry,
		                           });
		circuit->append(source_encoding.unitary.shifted(2));
	}

	circuit->set_generalized_layout(
			make_multiplication_layout(source_encoding, requested_postselection));
	return circuit;
}

auto resolve_strategy(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::optional<qsvt_tools::GQSVTStrategy> {
	switch (requested_strategy) {
		case qsvt_tools::GQSVTStrategy::Auto:
			return encoding.projected_hermitian
					       ? std::optional{qsvt_tools::GQSVTStrategy::DirectHermitian}
					       : std::optional{qsvt_tools::GQSVTStrategy::Hermitianized};
		case qsvt_tools::GQSVTStrategy::DirectHermitian:
			if (!encoding.projected_hermitian) {
				spdlog::error(
						"Direct Hermitian GQSVT requested, but the projected-unitary encoding is not projected Hermitian");
				return std::nullopt;
			}
			return requested_strategy;
		case qsvt_tools::GQSVTStrategy::Hermitianized:
		case qsvt_tools::GQSVTStrategy::Multiplication:
			return requested_strategy;
	}
	return std::nullopt;
}

auto control_contract_error(qsvt_tools::GQSVTControls const& controls,
                            qsvt_tools::GQSVTPostselection postselection,
                            qsvt_tools::GQSVTStrategy strategy)
		-> std::expected<void, std::string_view> {
	if (controls.gates.empty()) {
		return std::unexpected("typed GQSVT controls cannot be empty");
	}

	if (controls.kind == qsvt_tools::GQSVTControlKind::DirectPolynomial) {
		if (strategy == qsvt_tools::GQSVTStrategy::Multiplication) {
			return std::unexpected(
					"direct-polynomial controls cannot be used on the multiplication route; use reduced multiplication controls");
		}
		return {};
	}

	if (controls.kind != qsvt_tools::GQSVTControlKind::MultiplicationReduced) {
		return std::unexpected("unknown typed GQSVT control kind");
	}

	if (strategy != qsvt_tools::GQSVTStrategy::Multiplication) {
		return std::unexpected(
				"reduced multiplication controls require the multiplication strategy");
	}

	if (controls.parity != qsvt_tools::GQSVTParity::Odd &&
	    controls.parity != qsvt_tools::GQSVTParity::Even) {
		return std::unexpected(
				"reduced multiplication controls require odd or even parity");
	}

	if (postselection == qsvt_tools::GQSVTPostselection::None) {
		return std::unexpected(
				"reduced multiplication controls require odd or even postselection");
	}

	if (postselection_to_parity(postselection) != controls.parity) {
		return std::unexpected(
				"reduced multiplication controls must match the requested postselection parity");
	}

	return {};
}

}  // namespace

std::optional<Circuit> create_gqsvt_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		qsvt_tools::GQSVTControls const& controls,
		qsvt_tools::GQSVTPostselection requested_postselection,
		qsvt_tools::GQSVTStrategy strategy) {
	auto const contract =
			control_contract_error(controls, requested_postselection, strategy);
	if (!contract) {
		spdlog::error("Invalid typed GQSVT controls: {}", contract.error());
		return std::nullopt;
	}
	return create_gqsvt_circuit(encoding, controls.gates,
	                            requested_postselection, strategy);
}

std::optional<Circuit> create_gqsvt_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<Eigen::Matrix2cd> const& control_gates,
		qsvt_tools::GQSVTPostselection requested_postselection,
		qsvt_tools::GQSVTStrategy strategy) {
	auto resolved_strategy = resolve_strategy(encoding, strategy);
	if (!resolved_strategy) {
		return std::nullopt;
	}

	switch (*resolved_strategy) {
		case qsvt_tools::GQSVTStrategy::DirectHermitian:
			spdlog::info("Building GQSVT circuit via direct Hermitian qubitization");
			return build_direct_generalized_circuit(
					encoding, control_gates, requested_postselection);
		case qsvt_tools::GQSVTStrategy::Hermitianized:
			spdlog::info("Building GQSVT circuit via circuit Hermitianisation");
			return build_hermitianized_generalized_circuit(
					encoding, control_gates, requested_postselection);
		case qsvt_tools::GQSVTStrategy::Multiplication:
			spdlog::info("Building GQSVT circuit via circuit multiplication");
			return build_multiplication_generalized_circuit(
					encoding, control_gates, requested_postselection);
		case qsvt_tools::GQSVTStrategy::Auto:
			break;
	}
	return std::nullopt;
}

std::optional<Circuit> create_gqsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		qsvt_tools::GQSVTControls const& controls,
		qsvt_tools::GQSVTPostselection requested_postselection,
		qsvt_tools::GQSVTStrategy strategy,
		double hermiticity_tolerance,
		std::function<
				std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
						Eigen::MatrixXcd const&)> block_encoding_factory) {
	return with_block_encoding(
			matrix, block_encoding_factory,
			"Failed to create block encoding of the input matrix",
			[&](auto const& original_encoding) {
				auto projected = encoding::from_block_encoding(
						original_encoding, hermiticity_tolerance);
				if (!projected) {
					return std::optional<Circuit>{std::nullopt};
				}
				return create_gqsvt_circuit(*projected, controls,
				                            requested_postselection, strategy);
			});
}

std::optional<Circuit> create_gqsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		std::vector<Eigen::Matrix2cd> const& control_gates,
		qsvt_tools::GQSVTPostselection requested_postselection,
		qsvt_tools::GQSVTStrategy strategy,
		double hermiticity_tolerance,
		std::function<
				std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
						Eigen::MatrixXcd const&)> block_encoding_factory) {
	return with_block_encoding(
			matrix, block_encoding_factory,
			"Failed to create block encoding of the input matrix",
			[&](auto const& original_encoding) {
				auto projected = encoding::from_block_encoding(
						original_encoding, hermiticity_tolerance);
				if (!projected) {
					return std::optional<Circuit>{std::nullopt};
				}
				return create_gqsvt_circuit(*projected, control_gates,
				                            requested_postselection, strategy);
			});
}

std::optional<Circuit> create_qsvt_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<double> const& phases,
		double lambda) {
	spdlog::info("Building standard QSVT circuit on projected-unitary encoding");
	return Circuit::build_qsvt_circuit(encoding, phases, lambda);
}

std::optional<Circuit> create_qsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		std::vector<double> const& phases,
		double lambda,
		std::function<
				std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
						Eigen::MatrixXcd const&)> block_encoding_factory) {
	spdlog::info("Building standard QSVT circuit on canonical block encoding");
	return with_block_encoding(
			matrix, block_encoding_factory,
			"Failed to create block encoding of the input matrix",
			[&](auto const& original_encoding) {
				return encoding::from_block_encoding(original_encoding)
						.and_then([&](auto const& encoding) {
							return Circuit::build_qsvt_circuit(encoding, phases, lambda);
						});
			});
}

std::optional<Circuit> create_qsvt_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<std::pair<double, double>> const& angles,
		double lambda) {
	spdlog::info(
			"Building qubitized standard-QSVT circuit on projected-unitary encoding");
	return Circuit::build_qubitized_qsp_circuit(0, encoding, angles, lambda);
}

std::optional<Circuit> create_qsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		std::vector<std::pair<double, double>> const& angles,
		double lambda,
		std::function<
				std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
						Eigen::MatrixXcd const&)> block_encoding_factory) {
	spdlog::info("Building qubitized standard-QSVT circuit on canonical block encoding");
	return with_block_encoding(
			matrix, block_encoding_factory,
			"Failed to create block encoding of the input matrix",
			[&](auto const& original_encoding) {
				return encoding::from_block_encoding(original_encoding)
						.and_then([&](auto const& encoding) {
							return Circuit::build_qubitized_qsp_circuit(0, encoding,
							                                            angles, lambda);
						});
			});
}

}  // namespace qsvt_tools::circuit

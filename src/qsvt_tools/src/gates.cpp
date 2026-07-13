//
// Created by Erich Essmann on 21/02/2025.
//
#include "gates.hpp"

#include "config/eigen.hpp"
#include "conversion.hpp"

#include <fmt/format.h>
#include <fmt/ranges.h>
#include <cmath>
#include <complex>
#include <Eigen/Eigen>
#include <numbers>
#include <string_view>
#include <utility>

namespace qsvt_tools::gates {

namespace {

template <typename SingleFn, typename ControlledFn, typename MultiControlledFn>
auto apply_single_target_gate(Qureg& qureg,
                              std::vector<int> const& controls,
                              int target,
                              SingleFn&& single_fn,
                              ControlledFn&& controlled_fn,
                              MultiControlledFn&& multi_controlled_fn) -> void {
	if (controls.empty()) {
		single_fn(qureg, target);
		return;
	}
	if (controls.size() == 1U) {
		controlled_fn(qureg, controls.front(), target);
		return;
	}
	multi_controlled_fn(qureg, controls, target);
}

template <typename SingleFn, typename ControlledFn, typename MultiControlledFn>
auto apply_single_target_angle_gate(Qureg& qureg,
                                    std::vector<int> const& controls,
                                    int target,
                                    double angle,
                                    SingleFn&& single_fn,
                                    ControlledFn&& controlled_fn,
                                    MultiControlledFn&& multi_controlled_fn)
		-> void {
	if (controls.empty()) {
		single_fn(qureg, target, angle);
		return;
	}
	if (controls.size() == 1U) {
		controlled_fn(qureg, controls.front(), target, angle);
		return;
	}
	multi_controlled_fn(qureg, controls, target, angle);
}

template <typename SingleFn, typename ControlledFn, typename MultiControlledFn>
auto apply_two_target_gate(Qureg& qureg,
                           std::vector<int> const& controls,
                           int qubit1,
                           int qubit2,
                           SingleFn&& single_fn,
                           ControlledFn&& controlled_fn,
                           MultiControlledFn&& multi_controlled_fn) -> void {
	if (controls.empty()) {
		single_fn(qureg, qubit1, qubit2);
		return;
	}
	if (controls.size() == 1U) {
		controlled_fn(qureg, controls.front(), qubit1, qubit2);
		return;
	}
	multi_controlled_fn(qureg, controls, qubit1, qubit2);
}

auto format_target_list(std::vector<int> const& qubits) -> std::string {
	return fmt::format("[{}]", fmt::join(qubits, ", "));
}

auto format_qubit_list(std::vector<int> const& qubits) -> std::string {
	std::vector<std::string> terms;
	terms.reserve(qubits.size());
	for (int qubit : qubits) {
		terms.push_back(fmt::format("q{}", qubit));
	}
	return fmt::format("[{}]", fmt::join(terms, ", "));
}

auto format_state_list(std::vector<int> const& qubits,
                       std::vector<int> const& states) -> std::string {
	std::vector<std::string> terms;
	terms.reserve(qubits.size());
	for (std::size_t idx = 0; idx < qubits.size(); ++idx) {
		if (idx < states.size()) {
			terms.push_back(fmt::format("q{}={}", qubits[idx], states[idx]));
		} else {
			terms.push_back(fmt::format("q{}=<missing>", qubits[idx]));
		}
	}
	if (qubits.size() == states.size()) {
		return fmt::format("[{}]", fmt::join(terms, ", "));
	}
	return fmt::format("[{}; mismatch qubits={} states={}]",
	                   fmt::join(terms, ", "), qubits.size(), states.size());
}

auto format_controlled_target(std::string_view label,
                              std::vector<int> const& controls,
                              int target) -> std::string {
	return fmt::format("{} @ q{} controlled by [{}]", label, target,
	                   fmt::join(controls, ", "));
}

auto format_controlled_targets(std::string_view label,
                               std::vector<int> const& controls,
                               std::vector<int> const& targets) -> std::string {
	return fmt::format("{} {} controlled by [{}]", label,
	                   format_target_list(targets), fmt::join(controls, ", "));
}

auto make_pauli_str(std::string const& paulis, std::vector<int> const& targets)
		-> PauliStr {
	return getPauliStr(paulis, targets);
}

auto expected_diagonal_size(std::size_t num_targets) -> Eigen::Index {
	return static_cast<Eigen::Index>(std::size_t{1} << num_targets);
}

auto apply_diagonal_with_controls(Qureg& qureg,
                                  std::vector<int> const& controls,
                                  std::vector<int> const& targets,
                                  Eigen::VectorXcd const& diagonal) -> void {
	if (targets.empty() ||
	    diagonal.size() != expected_diagonal_size(targets.size())) {
		return;
	}

	if (targets.size() == 1U) {
		Eigen::Vector<qcomp, 2> diag = diagonal;
		auto matr = conversion::eigen_to_diagmatr1(diag);
		if (controls.empty()) {
			applyDiagMatr1(qureg, targets.front(), matr);
		} else if (controls.size() == 1U) {
			applyControlledDiagMatr1(qureg, controls.front(), targets.front(), matr);
		} else {
			applyMultiControlledDiagMatr1(qureg, controls, targets.front(), matr);
		}
		return;
	}

	if (targets.size() == 2U) {
		Eigen::Vector<qcomp, 4> diag = diagonal;
		auto matr = conversion::eigen_to_diagmatr2(diag);
		if (controls.empty()) {
			applyDiagMatr2(qureg, targets[0], targets[1], matr);
		} else if (controls.size() == 1U) {
			applyControlledDiagMatr2(qureg, controls.front(), targets[0], targets[1],
			                         matr);
		} else {
			applyMultiControlledDiagMatr2(qureg, controls, targets[0], targets[1],
			                              matr);
		}
		return;
	}

	auto matr = conversion::eigen_to_diagmatr(diagonal);
	if (controls.empty()) {
		applyDiagMatr(qureg, targets, matr);
	} else if (controls.size() == 1U) {
		applyControlledDiagMatr(qureg, controls.front(), targets, matr);
	} else {
		applyMultiControlledDiagMatr(qureg, controls, targets, matr);
	}
	destroyDiagMatr(matr);
}

auto apply_multi_qubit_phase_flip(Qureg& qureg, std::vector<int> const& targets)
		-> void {
	if (targets.empty()) {
		return;
	}
	if (targets.size() == 1U) {
		applyPhaseFlip(qureg, targets.front());
		return;
	}
	if (targets.size() == 2U) {
		applyTwoQubitPhaseFlip(qureg, targets[0], targets[1]);
		return;
	}
	applyMultiQubitPhaseFlip(qureg, targets);
}

auto apply_multi_qubit_phase_shift(Qureg& qureg,
                                   std::vector<int> const& targets,
                                   double angle) -> void {
	if (targets.empty()) {
		return;
	}
	if (targets.size() == 1U) {
		applyPhaseShift(qureg, targets.front(), angle);
		return;
	}
	if (targets.size() == 2U) {
		applyTwoQubitPhaseShift(qureg, targets[0], targets[1], angle);
		return;
	}
	applyMultiQubitPhaseShift(qureg, targets, angle);
}

auto dense_projector(circuit::ProjectorDescriptor const& descriptor)
		-> Eigen::MatrixXcd {
	return std::visit(
			[](auto const& value) -> Eigen::MatrixXcd {
				using value_type = std::remove_cvref_t<decltype(value)>;
				if constexpr (std::same_as<value_type, circuit::CoordinateProjector>) {
					Eigen::MatrixXcd projector = Eigen::MatrixXcd::Zero(
							static_cast<Eigen::Index>(value.dimension),
							static_cast<Eigen::Index>(value.dimension));
					std::ranges::for_each(value.basis_indices, [&](std::size_t index) {
						projector(static_cast<Eigen::Index>(index),
				              static_cast<Eigen::Index>(index)) = 1.0;
					});
					return projector;
				} else if constexpr (std::same_as<value_type,
		                                      circuit::IsometryProjector>) {
					return (value.isometry->value * value.isometry->value.adjoint())
			        .eval();
				} else {
					return value.projector->value;
				}
			},
			descriptor.value);
}

auto apply_structural_projector_matrix(Qureg& qureg,
                                       std::vector<int> const& controls,
                                       std::vector<int> const& states,
                                       std::vector<int> const& targets,
                                       Eigen::MatrixXcd const& matrix) -> void {
	auto native = conversion::eigen_to_compmatr(matrix);
	if (controls.empty()) {
		applyCompMatr(qureg, targets, native);
	} else {
		applyMultiStateControlledCompMatr(qureg, controls, states, targets, native);
	}
	destroyCompMatr(native);
}

}  // namespace

auto qubit_r_gate_matrix(double theta, double phi, double lambda)
		-> Eigen::Matrix2cd {
	constexpr std::complex<double> im{0, 1};
	auto const c_theta = std::cos(theta);
	auto const s_theta = std::sin(theta);
	auto const ei_phi = std::exp(im * phi);
	auto const ei_lambda = std::exp(im * lambda);
	auto const ei_phi_lambda = std::exp(im * (phi + lambda));

	return Eigen::Matrix2cd{{ei_phi_lambda * c_theta, ei_phi * s_theta},
	                        {ei_lambda * s_theta, -c_theta}};
}

void RGateOperation::apply_impl(Qureg& qureg) const {
	auto const r_matrix = gates::qubit_r_gate_matrix(theta_, phi_, lambda_);
	auto quest_matrix = conversion::eigen_to_compmatr1(r_matrix);
	applyCompMatr1(qureg, target_qubits_.front(), quest_matrix);
}

std::string RGateOperation::to_string_impl() const {
	return fmt::format("R(θ={:.4f}, φ={:.4f}, λ={:.4f}) @ q{}", theta_, phi_,
	                   lambda_, target_qubits_.front());
}

void PauliXOperation::apply_impl(Qureg& qureg) const {
	applyPauliX(qureg, target_qubits_.front());
}

std::string PauliXOperation::to_string_impl() const {
	return fmt::format("X @ q{}", target_qubits_.front());
}

void PauliYOperation::apply_impl(Qureg& qureg) const {
	applyPauliY(qureg, target_qubits_.front());
}

std::string PauliYOperation::to_string_impl() const {
	return fmt::format("Y @ q{}", target_qubits_.front());
}

void PauliZOperation::apply_impl(Qureg& qureg) const {
	applyPauliZ(qureg, target_qubits_.front());
}

std::string PauliZOperation::to_string_impl() const {
	return fmt::format("Z @ q{}", target_qubits_.front());
}

void HadamardOperation::apply_impl(Qureg& qureg) const {
	applyHadamard(qureg, target_qubits_.front());
}

std::string HadamardOperation::to_string_impl() const {
	return fmt::format("H @ q{}", target_qubits_.front());
}

void PhaseOperation::apply_impl(Qureg& qureg) const {
	applyS(qureg, target_qubits_.front());
}

std::string PhaseOperation::to_string_impl() const {
	return fmt::format("S @ q{}", target_qubits_.front());
}

void TGateOperation::apply_impl(Qureg& qureg) const {
	applyT(qureg, target_qubits_.front());
}

std::string TGateOperation::to_string_impl() const {
	return fmt::format("T @ q{}", target_qubits_.front());
}

void ProjectorPhaseOperation::apply_impl(Qureg& qureg) const {
	auto const projector_matrix = dense_projector(*projector_);
	std::complex<double> const positive =
			std::exp(std::complex<double>{0.0, phase_});
	std::complex<double> const negative = std::conj(positive);
	auto const matrix =
			(negative * Eigen::MatrixXcd::Identity(projector_matrix.rows(),
	                                           projector_matrix.cols()) +
	     (positive - negative) * projector_matrix)
					.eval();
	apply_structural_projector_matrix(qureg, control_qubits_, control_states_,
	                                  target_qubits_, matrix);
}

auto ProjectorPhaseOperation::to_string_impl() const -> std::string {
	return fmt::format("ProjectorPhase({:.6g}) {}", phase_,
	                   format_target_list(target_qubits_));
}

void ProjectorReflectionOperation::apply_impl(Qureg& qureg) const {
	auto const projector_matrix = dense_projector(*projector_);
	auto const matrix = (2.0 * projector_matrix -
	                     Eigen::MatrixXcd::Identity(projector_matrix.rows(),
	                                                projector_matrix.cols()))
	                        .eval();
	apply_structural_projector_matrix(qureg, control_qubits_, control_states_,
	                                  target_qubits_, matrix);
}

auto ProjectorReflectionOperation::to_string_impl() const -> std::string {
	return fmt::format("ProjectorReflection {}",
	                   format_target_list(target_qubits_));
}

void CNOTOperation::apply_impl(Qureg& qureg) const {
	apply_single_target_gate(
			qureg, control_qubits_, target_qubits_.front(),
			[](Qureg reg, int target) { applyPauliX(reg, target); },
			[](Qureg reg, int control, int target) {
				applyControlledPauliX(reg, control, target);
			},
			[](Qureg reg, std::vector<int> const& controls, int target) {
				applyMultiControlledPauliX(reg, controls, target);
			});
}

std::string CNOTOperation::to_string_impl() const {
	return fmt::format("CNOT @ q{} controlled by q{}", target_qubits_.front(),
	                   control_qubits_.front());
}

void ControlledPauliYOperation::apply_impl(Qureg& qureg) const {
	apply_single_target_gate(
			qureg, control_qubits_, target_qubits_.front(),
			[](Qureg reg, int target) { applyPauliY(reg, target); },
			[](Qureg reg, int control, int target) {
				applyControlledPauliY(reg, control, target);
			},
			[](Qureg reg, std::vector<int> const& controls, int target) {
				applyMultiControlledPauliY(reg, controls, target);
			});
}

std::string ControlledPauliYOperation::to_string_impl() const {
	return format_controlled_target("CY", control_qubits_,
	                                target_qubits_.front());
}

void ControlledPauliZOperation::apply_impl(Qureg& qureg) const {
	apply_single_target_gate(
			qureg, control_qubits_, target_qubits_.front(),
			[](Qureg reg, int target) { applyPauliZ(reg, target); },
			[](Qureg reg, int control, int target) {
				applyControlledPauliZ(reg, control, target);
			},
			[](Qureg reg, std::vector<int> const& controls, int target) {
				applyMultiControlledPauliZ(reg, controls, target);
			});
}

std::string ControlledPauliZOperation::to_string_impl() const {
	return format_controlled_target("CZ", control_qubits_,
	                                target_qubits_.front());
}

void ControlledHadamardOperation::apply_impl(Qureg& qureg) const {
	apply_single_target_gate(
			qureg, control_qubits_, target_qubits_.front(),
			[](Qureg reg, int target) { applyHadamard(reg, target); },
			[](Qureg reg, int control, int target) {
				applyControlledHadamard(reg, control, target);
			},
			[](Qureg reg, std::vector<int> const& controls, int target) {
				applyMultiControlledHadamard(reg, controls, target);
			});
}

std::string ControlledHadamardOperation::to_string_impl() const {
	return format_controlled_target("CH", control_qubits_,
	                                target_qubits_.front());
}

void ControlledPhaseOperation::apply_impl(Qureg& qureg) const {
	apply_single_target_gate(
			qureg, control_qubits_, target_qubits_.front(),
			[](Qureg reg, int target) { applyS(reg, target); },
			[](Qureg reg, int control, int target) {
				applyControlledS(reg, control, target);
			},
			[](Qureg reg, std::vector<int> const& controls, int target) {
				applyMultiControlledS(reg, controls, target);
			});
}

std::string ControlledPhaseOperation::to_string_impl() const {
	return format_controlled_target("CS", control_qubits_,
	                                target_qubits_.front());
}

void ControlledTGateOperation::apply_impl(Qureg& qureg) const {
	apply_single_target_gate(
			qureg, control_qubits_, target_qubits_.front(),
			[](Qureg reg, int target) { applyT(reg, target); },
			[](Qureg reg, int control, int target) {
				applyControlledT(reg, control, target);
			},
			[](Qureg reg, std::vector<int> const& controls, int target) {
				applyMultiControlledT(reg, controls, target);
			});
}

std::string ControlledTGateOperation::to_string_impl() const {
	return format_controlled_target("CT", control_qubits_,
	                                target_qubits_.front());
}

void RotateXOperation::apply_impl(Qureg& qureg) const {
	applyRotateX(qureg, target_qubits_.front(), angle_);
}

std::string RotateXOperation::to_string_impl() const {
	return fmt::format("Rx({:.4f}) @ q{}", angle_, target_qubits_.front());
}

void RotateYOperation::apply_impl(Qureg& qureg) const {
	applyRotateY(qureg, target_qubits_.front(), angle_);
}

std::string RotateYOperation::to_string_impl() const {
	return fmt::format("Ry({:.4f}) @ q{}", angle_, target_qubits_.front());
}

void RotateZOperation::apply_impl(Qureg& qureg) const {
	applyRotateZ(qureg, target_qubits_.front(), angle_);
}

std::string RotateZOperation::to_string_impl() const {
	return fmt::format("Rz({:.4f}) @ q{}", angle_, target_qubits_.front());
}

void RotateAroundAxisOperation::apply_impl(Qureg& qureg) const {
	applyRotateAroundAxis(qureg, target_qubits_.front(), angle_, axis_.x(),
	                      axis_.y(), axis_.z());
}

std::string RotateAroundAxisOperation::to_string_impl() const {
	return fmt::format("Raxis({:.4f}; [{:.4f}, {:.4f}, {:.4f}]) @ q{}", angle_,
	                   axis_.x(), axis_.y(), axis_.z(), target_qubits_.front());
}

void ControlledRotateXOperation::apply_impl(Qureg& qureg) const {
	apply_single_target_angle_gate(
			qureg, control_qubits_, target_qubits_.front(), angle_,
			[](Qureg reg, int target, double angle) {
				applyRotateX(reg, target, angle);
			},
			[](Qureg reg, int control, int target, double angle) {
				applyControlledRotateX(reg, control, target, angle);
			},
			[](Qureg reg, std::vector<int> const& controls, int target,
	       double angle) {
				applyMultiControlledRotateX(reg, controls, target, angle);
			});
}

std::string ControlledRotateXOperation::to_string_impl() const {
	return fmt::format("CRx({:.4f}) @ q{} controlled by [{}]", angle_,
	                   target_qubits_.front(), fmt::join(control_qubits_, ", "));
}

void ControlledRotateYOperation::apply_impl(Qureg& qureg) const {
	apply_single_target_angle_gate(
			qureg, control_qubits_, target_qubits_.front(), angle_,
			[](Qureg reg, int target, double angle) {
				applyRotateY(reg, target, angle);
			},
			[](Qureg reg, int control, int target, double angle) {
				applyControlledRotateY(reg, control, target, angle);
			},
			[](Qureg reg, std::vector<int> const& controls, int target,
	       double angle) {
				applyMultiControlledRotateY(reg, controls, target, angle);
			});
}

std::string ControlledRotateYOperation::to_string_impl() const {
	return fmt::format("CRy({:.4f}) @ q{} controlled by [{}]", angle_,
	                   target_qubits_.front(), fmt::join(control_qubits_, ", "));
}

void ControlledRotateZOperation::apply_impl(Qureg& qureg) const {
	apply_single_target_angle_gate(
			qureg, control_qubits_, target_qubits_.front(), angle_,
			[](Qureg reg, int target, double angle) {
				applyRotateZ(reg, target, angle);
			},
			[](Qureg reg, int control, int target, double angle) {
				applyControlledRotateZ(reg, control, target, angle);
			},
			[](Qureg reg, std::vector<int> const& controls, int target,
	       double angle) {
				applyMultiControlledRotateZ(reg, controls, target, angle);
			});
}

std::string ControlledRotateZOperation::to_string_impl() const {
	return fmt::format("CRz({:.4f}) @ q{} controlled by [{}]", angle_,
	                   target_qubits_.front(), fmt::join(control_qubits_, ", "));
}

void ControlledAxisRotationOperation::apply_impl(Qureg& qureg) const {
	if (control_qubits_.empty()) {
		applyRotateAroundAxis(qureg, target_qubits_.front(), angle_, axis_.x(),
		                      axis_.y(), axis_.z());
		return;
	}
	if (control_qubits_.size() == 1U) {
		applyControlledRotateAroundAxis(qureg, control_qubits_.front(),
		                                target_qubits_.front(), angle_, axis_.x(),
		                                axis_.y(), axis_.z());
		return;
	}
	applyMultiControlledRotateAroundAxis(qureg, control_qubits_,
	                                     target_qubits_.front(), angle_,
	                                     axis_.x(), axis_.y(), axis_.z());
}

std::string ControlledAxisRotationOperation::to_string_impl() const {
	return fmt::format(
			"CRaxis({:.4f}; [{:.4f}, {:.4f}, {:.4f}]) @ q{} controlled by [{}]",
			angle_, axis_.x(), axis_.y(), axis_.z(), target_qubits_.front(),
			fmt::join(control_qubits_, ", "));
}

void SwapOperation::apply_impl(Qureg& qureg) const {
	applySwap(qureg, target_qubits_[0], target_qubits_[1]);
}

std::string SwapOperation::to_string_impl() const {
	return fmt::format("Swap {}", format_target_list(target_qubits_));
}

void SqrtSwapOperation::apply_impl(Qureg& qureg) const {
	applySqrtSwap(qureg, target_qubits_[0], target_qubits_[1]);
}

std::string SqrtSwapOperation::to_string_impl() const {
	return fmt::format("SqrtSwap {}", format_target_list(target_qubits_));
}

void ControlledSwapOperation::apply_impl(Qureg& qureg) const {
	apply_two_target_gate(
			qureg, control_qubits_, target_qubits_[0], target_qubits_[1],
			[](Qureg reg, int qubit1, int qubit2) { applySwap(reg, qubit1, qubit2); },
			[](Qureg reg, int control, int qubit1, int qubit2) {
				applyControlledSwap(reg, control, qubit1, qubit2);
			},
			[](Qureg reg, std::vector<int> const& controls, int qubit1, int qubit2) {
				applyMultiControlledSwap(reg, controls, qubit1, qubit2);
			});
}

std::string ControlledSwapOperation::to_string_impl() const {
	return format_controlled_targets("CSwap", control_qubits_, target_qubits_);
}

void ControlledSqrtSwapOperation::apply_impl(Qureg& qureg) const {
	apply_two_target_gate(
			qureg, control_qubits_, target_qubits_[0], target_qubits_[1],
			[](Qureg reg, int qubit1, int qubit2) {
				applySqrtSwap(reg, qubit1, qubit2);
			},
			[](Qureg reg, int control, int qubit1, int qubit2) {
				applyControlledSqrtSwap(reg, control, qubit1, qubit2);
			},
			[](Qureg reg, std::vector<int> const& controls, int qubit1, int qubit2) {
				applyMultiControlledSqrtSwap(reg, controls, qubit1, qubit2);
			});
}

std::string ControlledSqrtSwapOperation::to_string_impl() const {
	return format_controlled_targets("CSqrtSwap", control_qubits_,
	                                 target_qubits_);
}

void MultiQubitPhaseFlipOperation::apply_impl(Qureg& qureg) const {
	apply_multi_qubit_phase_flip(qureg, target_qubits_);
}

std::string MultiQubitPhaseFlipOperation::to_string_impl() const {
	return fmt::format("PhaseFlip {}", format_target_list(target_qubits_));
}

void MultiQubitPhaseShiftOperation::apply_impl(Qureg& qureg) const {
	apply_multi_qubit_phase_shift(qureg, target_qubits_, angle_);
}

std::string MultiQubitPhaseShiftOperation::to_string_impl() const {
	return fmt::format("PhaseShift({:.4f}) {}", angle_,
	                   format_target_list(target_qubits_));
}

void PhaseGadgetOperation::apply_impl(Qureg& qureg) const {
	applyPhaseGadget(qureg, target_qubits_, angle_);
}

std::string PhaseGadgetOperation::to_string_impl() const {
	return fmt::format("PhaseGadget({:.4f}) {}", angle_,
	                   format_target_list(target_qubits_));
}

void ControlledPhaseGadgetOperation::apply_impl(Qureg& qureg) const {
	if (control_qubits_.empty()) {
		applyPhaseGadget(qureg, target_qubits_, angle_);
		return;
	}
	if (control_qubits_.size() == 1U) {
		applyControlledPhaseGadget(qureg, control_qubits_.front(), target_qubits_,
		                           angle_);
		return;
	}
	applyMultiControlledPhaseGadget(qureg, control_qubits_, target_qubits_,
	                                angle_);
}

std::string ControlledPhaseGadgetOperation::to_string_impl() const {
	return fmt::format("CPhaseGadget({:.4f}) {} controlled by [{}]", angle_,
	                   format_target_list(target_qubits_),
	                   fmt::join(control_qubits_, ", "));
}

void PauliStringOperation::apply_impl(Qureg& qureg) const {
	if (paulis_.size() != target_qubits_.size()) {
		return;
	}
	applyPauliStr(qureg, make_pauli_str(paulis_, target_qubits_));
}

std::string PauliStringOperation::to_string_impl() const {
	return fmt::format("PauliStr({}) {}", paulis_,
	                   format_target_list(target_qubits_));
}

void ControlledPauliStringOperation::apply_impl(Qureg& qureg) const {
	if (paulis_.size() != target_qubits_.size()) {
		return;
	}
	auto const pauli_str = make_pauli_str(paulis_, target_qubits_);
	if (control_qubits_.empty()) {
		applyPauliStr(qureg, pauli_str);
		return;
	}
	if (control_qubits_.size() == 1U) {
		applyControlledPauliStr(qureg, control_qubits_.front(), pauli_str);
		return;
	}
	applyMultiControlledPauliStr(qureg, control_qubits_, pauli_str);
}

std::string ControlledPauliStringOperation::to_string_impl() const {
	return fmt::format("CPauliStr({}) {} controlled by [{}]", paulis_,
	                   format_target_list(target_qubits_),
	                   fmt::join(control_qubits_, ", "));
}

void PauliGadgetOperation::apply_impl(Qureg& qureg) const {
	if (paulis_.size() != target_qubits_.size()) {
		return;
	}
	applyPauliGadget(qureg, make_pauli_str(paulis_, target_qubits_), angle_);
}

std::string PauliGadgetOperation::to_string_impl() const {
	return fmt::format("PauliGadget({}; {:.4f}) {}", paulis_, angle_,
	                   format_target_list(target_qubits_));
}

void ControlledPauliGadgetOperation::apply_impl(Qureg& qureg) const {
	if (paulis_.size() != target_qubits_.size()) {
		return;
	}
	auto const pauli_str = make_pauli_str(paulis_, target_qubits_);
	if (control_qubits_.empty()) {
		applyPauliGadget(qureg, pauli_str, angle_);
		return;
	}
	if (control_qubits_.size() == 1U) {
		applyControlledPauliGadget(qureg, control_qubits_.front(), pauli_str,
		                           angle_);
		return;
	}
	applyMultiControlledPauliGadget(qureg, control_qubits_, pauli_str, angle_);
}

std::string ControlledPauliGadgetOperation::to_string_impl() const {
	return fmt::format("CPauliGadget({}; {:.4f}) {} controlled by [{}]", paulis_,
	                   angle_, format_target_list(target_qubits_),
	                   fmt::join(control_qubits_, ", "));
}

void DiagonalMatrixOperation::apply_impl(Qureg& qureg) const {
	apply_diagonal_with_controls(qureg, {}, target_qubits_, diagonal_);
}

std::string DiagonalMatrixOperation::to_string_impl() const {
	return fmt::format("Diag(size={}) {}", diagonal_.size(),
	                   format_target_list(target_qubits_));
}

void ControlledDiagonalMatrixOperation::apply_impl(Qureg& qureg) const {
	apply_diagonal_with_controls(qureg, control_qubits_, target_qubits_,
	                             diagonal_);
}

std::string ControlledDiagonalMatrixOperation::to_string_impl() const {
	return fmt::format("CDiag(size={}) {} controlled by [{}]", diagonal_.size(),
	                   format_target_list(target_qubits_),
	                   fmt::join(control_qubits_, ", "));
}

void BasisProjectorOperation::apply_impl(Qureg& qureg) const {
	if (target_qubits_.size() != outcomes_.size() || target_qubits_.empty()) {
		return;
	}
	if (target_qubits_.size() == 1U) {
		applyQubitProjector(qureg, target_qubits_.front(), outcomes_.front());
		return;
	}
	applyMultiQubitProjector(qureg, target_qubits_, outcomes_);
}

std::string BasisProjectorOperation::to_string_impl() const {
	return fmt::format("Project {}",
	                   format_state_list(target_qubits_, outcomes_));
}

void StateControlledReflectionOperation::apply_impl(Qureg& qureg) const {
	auto reflection = gates::reflection_matrix<
			Eigen::MatrixXcd, gates::reflection_convention::Negative>(isometry());

	auto quest_matrix = conversion::eigen_to_compmatr(reflection);
	applyMultiStateControlledCompMatr(
			qureg, const_cast<int*>(control_qubits_.data()),
			const_cast<int*>(control_states_.data()),
			static_cast<int>(control_qubits_.size()),
			const_cast<int*>(target_qubits_.data()),
			static_cast<int>(target_qubits_.size()), quest_matrix);
	destroyCompMatr(quest_matrix);
}

std::string StateControlledReflectionOperation::to_string_impl() const {
	return fmt::format("Reflection([{} x {}]) controlled by {} -> {}",
	                   isometry().rows(), isometry().cols(),
	                   format_state_list(control_qubits_, control_states_),
	                   format_qubit_list(target_qubits_));
}

void StateControlledUnitaryOperation::apply_impl(Qureg& qureg) const {
	Eigen::MatrixXcd const matrix_to_apply =
			conjugate_transpose_ ? unitary().adjoint() : unitary();

	auto quest_matrix = conversion::eigen_to_compmatr(matrix_to_apply);
	applyMultiStateControlledCompMatr(
			qureg, const_cast<int*>(control_qubits_.data()),
			const_cast<int*>(control_states_.data()),
			static_cast<int>(control_qubits_.size()),
			const_cast<int*>(target_qubits_.data()),
			static_cast<int>(target_qubits_.size()), quest_matrix);
	destroyCompMatr(quest_matrix);
}

std::string StateControlledUnitaryOperation::to_string_impl() const {
	return fmt::format("{}([{} x {}]) controlled by {} -> {}",
	                   conjugate_transpose_ ? "U†" : "U", unitary().rows(),
	                   unitary().cols(),
	                   format_state_list(control_qubits_, control_states_),
	                   format_qubit_list(target_qubits_));
}

void ControlledRGateOperation::apply_impl(Qureg& qureg) const {
	auto const r_matrix = gates::qubit_r_gate_matrix(theta_, phi_, lambda_);
	auto quest_matrix = conversion::eigen_to_compmatr1(r_matrix);
	applyMultiControlledCompMatr1(qureg, control_qubits_, target_qubits_.front(),
	                              quest_matrix);
}

auto ControlledRGateOperation::to_string_impl() const -> std::string {
	return fmt::format(
			"Controlled R(θ={:.4f}, φ={:.4f}, λ={:.4f}) @ q{} controlled by [{}]",
			theta_, phi_, lambda_, target_qubits_.front(),
			fmt::join(control_qubits_, ", "));
}

void ControlledPauliXOperation::apply_impl(Qureg& qureg) const {
	apply_single_target_gate(
			qureg, control_qubits_, target_qubits_.front(),
			[](Qureg reg, int target) { applyPauliX(reg, target); },
			[](Qureg reg, int control, int target) {
				applyControlledPauliX(reg, control, target);
			},
			[](Qureg reg, std::vector<int> const& controls, int target) {
				applyMultiControlledPauliX(reg, controls, target);
			});
}

auto ControlledPauliXOperation::to_string_impl() const -> std::string {
	return fmt::format("CX @ q{} controlled by [{}]", target_qubits_.front(),
	                   fmt::join(control_qubits_, ", "));
}

void LogicalSubspaceProjectorOperation::apply_impl(Qureg& qureg) const {
	if (!ancilla_qubits_.empty()) {
		auto outcomes = ancilla_state_;
		applyMultiQubitProjector(qureg, const_cast<int*>(ancilla_qubits_.data()),
		                         outcomes.data(),
		                         static_cast<int>(ancilla_qubits_.size()));
	}

	if (isometry_.size() != 0) {
		Eigen::MatrixXcd const projector = (isometry_ * isometry_.adjoint()).eval();
		auto projector_matr = conversion::eigen_to_compmatr(projector);
		leftapplyCompMatr(qureg, query_qubits_, projector_matr);
		destroyCompMatr(projector_matr);
	}
}

auto LogicalSubspaceProjectorOperation::to_string_impl() const -> std::string {
	return fmt::format("Projector ancilla {} query [{}] ({}x{})",
	                   format_state_list(ancilla_qubits_, ancilla_state_),
	                   fmt::join(query_qubits_, ", "), isometry_.rows(),
	                   isometry_.cols());
}

}  // namespace qsvt_tools::gates

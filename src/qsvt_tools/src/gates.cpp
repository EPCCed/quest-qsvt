//
// Created by Erich Essmann on 21/02/2025.
//
#include "gates.hpp"
#include "config/eigen.hpp"

#include <fmt/format.h>
#include <fmt/ranges.h>
#include <cmath>
#include <complex>
#include <Eigen/Eigen>

#include "conversion.hpp"

namespace qsvt_tools::gates {
auto qubit_r_gate_matrix(double theta, double phi, double lambda)
		-> Eigen::Matrix2cd {
	constexpr std::complex<double> im{0, 1};
	auto const c_theta = std::cos(theta);
	auto const s_theta = std::sin(theta);
	auto const ei_phi = std::exp(im * phi);
	auto const ei_lambda = std::exp(im * lambda);
	auto const ei_phi_lambda = std::exp(im * (phi + lambda));

	// GQSVT-specific R-gate matrix (NOT a standard quantum gate)
	// This parameterization is designed for GQSVT algorithms where:
	// - theta is used directly (not theta/2 as in standard rotations)
	// - lambda provides additional phase control (typically 0 except for first
	// gate)
	// - The matrix form matches Eq. C19 requirements from GQSVT paper
	return Eigen::Matrix2cd{{ei_phi_lambda * c_theta, ei_phi * s_theta},
	                        {ei_lambda * s_theta, -c_theta}};
}

// Implement RGateOperation
void RGateOperation::apply_impl(Qureg& qureg) const {
	auto r_matrix = gates::qubit_r_gate_matrix(theta_, phi_, lambda_);
	auto quest_matrix = conversion::eigen_to_compmatr1(r_matrix);
	applyCompMatr1(qureg, target_qubits_.front(), quest_matrix);
}

std::string RGateOperation::to_string_impl() const {
	return fmt::format("R(θ={:.4f}, φ={:.4f}, λ={:.4f}) @ q{}", theta_, phi_,
	                   lambda_, target_qubits_.front());
}

// Implement PauliXOperation
void PauliXOperation::apply_impl(Qureg& qureg) const {
	applyPauliX(qureg, target_qubits_.front());
}

std::string PauliXOperation::to_string_impl() const {
	return fmt::format("X @ q{}", target_qubits_.front());
}

// Implement PauliYOperation
void PauliYOperation::apply_impl(Qureg& qureg) const {
	applyPauliY(qureg, target_qubits_.front());
}

std::string PauliYOperation::to_string_impl() const {
	return fmt::format("Y @ q{}", target_qubits_.front());
}

// Implement PauliZOperation
void PauliZOperation::apply_impl(Qureg& qureg) const {
	applyPauliZ(qureg, target_qubits_.front());
}

std::string PauliZOperation::to_string_impl() const {
	return fmt::format("Z @ q{}", target_qubits_.front());
}

// Implement HadamardOperation
void HadamardOperation::apply_impl(Qureg& qureg) const {
	applyHadamard(qureg, target_qubits_.front());
}

std::string HadamardOperation::to_string_impl() const {
	return fmt::format("H @ q{}", target_qubits_.front());
}

// Implement PhaseOperation
void PhaseOperation::apply_impl(Qureg& qureg) const {
	applyS(qureg, target_qubits_.front());
}

std::string PhaseOperation::to_string_impl() const {
	return fmt::format("S @ q{}", target_qubits_.front());
}

// Implement TGateOperation
void TGateOperation::apply_impl(Qureg& qureg) const {
	applyT(qureg, target_qubits_.front());
}

std::string TGateOperation::to_string_impl() const {
	return fmt::format("T @ q{}", target_qubits_.front());
}

// Implement CNOTOperation
void CNOTOperation::apply_impl(Qureg& qureg) const {
	applyMultiControlledMultiQubitNot(qureg, control_qubits_, target_qubits_);
}

std::string CNOTOperation::to_string_impl() const {
	return fmt::format("CNOT controlled by q{} → @ q{}", control_qubits_.front(),
	                   target_qubits_.front());
}

// Implement MultiStateControlledReflectionOperation
void MultiStateControlledReflectionOperation::apply_impl(Qureg& qureg) const {
	// Compute the reflection matrix based on the isometry
	auto reflection = gates::reflection_matrix<
			Eigen::MatrixXcd, gates::reflection_convention::Negative>(isometry_);

	// Convert Eigen matrix to QuEST matrix
	auto quest_matrix = conversion::eigen_to_compmatr(reflection);

	// Apply multi-state controlled operation
	applyMultiStateControlledCompMatr(
			qureg, const_cast<int*>(control_qubits_.data()),
			const_cast<int*>(control_states_.data()),
			static_cast<int>(control_qubits_.size()),
			const_cast<int*>(target_qubits_.data()),
			static_cast<int>(target_qubits_.size()), quest_matrix);
	// Clean up
	destroyCompMatr(quest_matrix);
}

std::string MultiStateControlledReflectionOperation::to_string_impl() const {
	std::stringstream ss;
	ss << "Reflection([" << isometry_.rows() << " x " << isometry_.cols()
		 << "]) ";

	ss << "controlled by [";
	for (size_t i = 0; i < control_qubits_.size(); ++i) {
		if (i > 0)
			ss << ", ";
		ss << "q" << control_qubits_[i] << "=" << control_states_[i];
	}
	ss << "] → ";

	ss << "[";
	for (size_t i = 0; i < target_qubits_.size(); ++i) {
		if (i > 0)
			ss << ", ";
		ss << "q" << target_qubits_[i];
	}
	ss << "]";

	return ss.str();
}

// Implement MultiStateControlledUnitaryOperation
void MultiStateControlledUnitaryOperation::apply_impl(Qureg& qureg) const {
	// Use the unitary matrix directly or its conjugate transpose
	Eigen::MatrixXcd matrix_to_apply =
			conjugate_transpose_ ? unitary_.adjoint() : unitary_;

	// Convert Eigen matrix to QuEST matrix
	auto quest_matrix = conversion::eigen_to_compmatr(matrix_to_apply);

	// Apply multi-state controlled operation
	applyMultiStateControlledCompMatr(
			qureg, const_cast<int*>(control_qubits_.data()),
			const_cast<int*>(control_states_.data()),
			static_cast<int>(control_qubits_.size()),
			const_cast<int*>(target_qubits_.data()),
			static_cast<int>(target_qubits_.size()), quest_matrix);

	// Clean up
	destroyCompMatr(quest_matrix);
}

std::string MultiStateControlledUnitaryOperation::to_string_impl() const {
	std::stringstream ss;
	ss << (conjugate_transpose_ ? "U†" : "U") << "([" << unitary_.rows() << " x "
		 << unitary_.cols() << "]) ";

	ss << "controlled by [";
	for (size_t i = 0; i < control_qubits_.size(); ++i) {
		if (i > 0)
			ss << ", ";
		ss << "q" << control_qubits_[i] << "=" << control_states_[i];
	}
	ss << "] → ";

	ss << "[";
	for (size_t i = 0; i < target_qubits_.size(); ++i) {
		if (i > 0)
			ss << ", ";
		ss << "q" << target_qubits_[i];
	}
	ss << "]";

	return ss.str();
}
void ControlledRGateOperation::apply_impl(Qureg& qureg) const {
	auto r_matrix = gates::qubit_r_gate_matrix(theta_, phi_, lambda_);
	auto quest_matrix = conversion::eigen_to_compmatr1(r_matrix);
	applyMultiControlledCompMatr1(qureg, control_qubits_, target_qubits_.front(),
	                              quest_matrix);
}
auto ControlledRGateOperation::to_string_impl() const -> std::string {
	return fmt::format(
			"Controlled R(θ={:.4f}, φ={:.4f}, λ={:.4f}) @ q{} controlled by [{}]",
			theta_, phi_, lambda_, target_qubits_.front(), control_qubits());
}
void ControlledPauliXOperation::apply_impl(Qureg& qureg) const {
	applyMultiControlledPauliX(qureg, control_qubits_, target_qubits_.front());
}
auto ControlledPauliXOperation::to_string_impl() const -> std::string {
	return fmt::format("CX @ q{} controlled by [{}]", target_qubits_.front(),
	                   control_qubits_);
}
}  // namespace qsvt_tools::gates
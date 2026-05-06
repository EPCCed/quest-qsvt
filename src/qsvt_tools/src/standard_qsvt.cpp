//
// Created by Erich Essmann on 31/03/2025.
//
#include "standard_qsvt.hpp"
#include "qsvt.hpp"

#include <complex>
#include <numbers>
#include <vector>

namespace qsvt_tools {

namespace {

auto wx_to_runtime_conjugate_phases(std::vector<double> const& wx_phases)
		-> std::vector<double> {
	std::vector<double> shifted = wx_phases;
	if (shifted.empty()) {
		return shifted;
	}

	if (shifted.size() == 1U) {
		shifted.front() = std::numbers::pi - shifted.front();
		return shifted;
	}

	shifted.front() = std::numbers::pi / 2.0 - shifted.front();
	for (std::size_t idx = 1; idx + 1 < shifted.size(); ++idx) {
		shifted[idx] = std::numbers::pi - shifted[idx];
	}
	shifted.back() = std::numbers::pi / 2.0 - shifted.back();
	return shifted;
}

void append_circuit(circuit::Circuit& dst, circuit::Circuit const& src) {
	auto& dst_ops = dst.operations();
	auto const& src_ops = src.operations();
	dst_ops.insert(dst_ops.end(), src_ops.begin(), src_ops.end());
}

auto standard_qsvt_readout_phase(std::size_t phase_count) -> Eigen::Matrix2cd {
	using complex_t = std::complex<double>;
	double const degree =
			static_cast<double>(phase_count > 0U ? phase_count - 1U : 0U);
	double const angle = (degree - 1.0) * std::numbers::pi / 2.0;
	complex_t const plus = std::exp(complex_t{0.0, angle});
	complex_t const minus = std::conj(plus);
	return (Eigen::Matrix2cd{} << plus, 0.0, 0.0, minus).finished();
}

auto build_standard_polynomial_qsvt_circuit(
		circuit::Circuit const& positive_branch,
		circuit::Circuit const& conjugate_branch,
		std::size_t phase_count) -> circuit::Circuit {
	circuit::Circuit real_part;
	real_part.add_hadamard(0);
	real_part.add_pauli_x(0);
	append_circuit(real_part, positive_branch.make_controlled());
	real_part.add_pauli_x(0);
	append_circuit(real_part, conjugate_branch.make_controlled());
	// Remark 11 of arXiv:2302.14324 combines U_Φ and U_{-Φ} to expose the real
	// target polynomial. The shared NLFT/QSP export follows the Wx convention, so
	// we retain the fixed degree-dependent readout phase needed to compensate the
	// runtime reflection convention.
	real_part.add_unitary({0}, standard_qsvt_readout_phase(phase_count));
	real_part.add_hadamard(0);
	return real_part;
}

}  // namespace

bool apply_qsvt(Qureg& qureg,
                Eigen::MatrixXcd const& matrix,
                std::vector<double> const& qsvt_phases,
                double lambda,
                GQSVTPostselection postselection,
                std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
			                Eigen::MatrixXcd const&)> block_encoding_factory) {
	return apply_qsvt_checked(qureg, matrix, qsvt_phases, lambda, postselection,
	                          std::move(block_encoding_factory)) ==
	       QSVTApplyStatus::Success;
}

bool apply_qsvt(Qureg& qureg,
                Eigen::MatrixXcd const& matrix,
                std::vector<std::pair<double, double>> const& angles,
                double lambda,
                GQSVTPostselection postselection,
                std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
			                Eigen::MatrixXcd const&)> block_encoding_factory) {
	return apply_qsvt_checked(qureg, matrix, angles, lambda, postselection,
	                          std::move(block_encoding_factory)) ==
	       QSVTApplyStatus::Success;
}

bool apply_qsvt(Qureg& qureg,
                encoding::ProjectedUnitaryEncodingCircuit const& encoding,
                std::vector<double> const& qsvt_phases,
                double lambda,
                GQSVTPostselection postselection) {
	return apply_qsvt_checked(qureg, encoding, qsvt_phases, lambda,
	                          postselection) == QSVTApplyStatus::Success;
}

bool apply_qsvt(Qureg& qureg,
                encoding::ProjectedUnitaryEncodingCircuit const& encoding,
                std::vector<std::pair<double, double>> const& angles,
                double lambda,
                GQSVTPostselection postselection) {
	return apply_qsvt_checked(qureg, encoding, angles, lambda, postselection) ==
	       QSVTApplyStatus::Success;
}

QSVTApplyStatus apply_qsvt_checked(
		Qureg& qureg,
		Eigen::MatrixXcd const& matrix,
		std::vector<double> const& qsvt_phases,
		double lambda,
		GQSVTPostselection postselection,
		std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
				Eigen::MatrixXcd const&)> block_encoding_factory) {
	if (postselection != GQSVTPostselection::None) {
		return QSVTApplyStatus::UnsupportedPostselection;
	}
	return create_qsvt_circuit(matrix, qsvt_phases, lambda, 1e-12,
	                           std::move(block_encoding_factory))
			.transform([&](circuit::Circuit const& circuit) {
				circuit.apply(qureg);
				return QSVTApplyStatus::Success;
			})
			.value_or(QSVTApplyStatus::CircuitBuildFailed);
}

QSVTApplyStatus apply_qsvt_checked(
		Qureg& qureg,
		Eigen::MatrixXcd const& matrix,
		std::vector<std::pair<double, double>> const& angles,
		double lambda,
		GQSVTPostselection postselection,
		std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
				Eigen::MatrixXcd const&)> block_encoding_factory) {
	return circuit::create_qsvt_circuit(matrix, angles, lambda,
	                                    std::move(block_encoding_factory))
			.transform([&](circuit::Circuit const& circuit) {
				if (postselection != GQSVTPostselection::None) {
					return QSVTApplyStatus::UnsupportedPostselection;
				}
				circuit.apply(qureg);
				return QSVTApplyStatus::Success;
			})
			.value_or(QSVTApplyStatus::CircuitBuildFailed);
}

QSVTApplyStatus apply_qsvt_checked(
		Qureg& qureg,
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<double> const& qsvt_phases,
		double lambda,
		GQSVTPostselection postselection) {
	if (postselection != GQSVTPostselection::None) {
		return QSVTApplyStatus::UnsupportedPostselection;
	}
	return create_qsvt_circuit(encoding, qsvt_phases, lambda)
			.transform([&](circuit::Circuit const& circuit) {
				circuit.apply(qureg);
				return QSVTApplyStatus::Success;
			})
			.value_or(QSVTApplyStatus::CircuitBuildFailed);
}

QSVTApplyStatus apply_qsvt_checked(
		Qureg& qureg,
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<std::pair<double, double>> const& angles,
		double lambda,
		GQSVTPostselection postselection) {
	if (postselection != GQSVTPostselection::None) {
		return QSVTApplyStatus::UnsupportedPostselection;
	}
	return create_qsvt_circuit(encoding, angles, lambda)
			.transform([&](circuit::Circuit const& circuit) {
				circuit.apply(qureg);
				return QSVTApplyStatus::Success;
			})
			.value_or(QSVTApplyStatus::CircuitBuildFailed);
}

std::optional<circuit::Circuit> create_qsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		std::vector<double> const& qsvt_phases,
		double lambda,
		double hermiticity_tolerance,
	std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
				Eigen::MatrixXcd const&)> block_encoding_factory) {
	(void)hermiticity_tolerance;
	return circuit::create_qsvt_circuit(matrix, qsvt_phases, lambda,
	                                    block_encoding_factory)
			.and_then([&](circuit::Circuit const& positive_branch)
					          -> std::optional<circuit::Circuit> {
				return circuit::create_qsvt_circuit(
						matrix, wx_to_runtime_conjugate_phases(qsvt_phases), -lambda,
						block_encoding_factory)
						.transform([&](circuit::Circuit const& conjugate_branch) {
							return build_standard_polynomial_qsvt_circuit(
									positive_branch, conjugate_branch,
									qsvt_phases.size());
						});
			});
}

std::optional<circuit::Circuit> create_qsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		std::vector<std::pair<double, double>> const& angles,
		double lambda,
		double hermiticity_tolerance,
		std::function<std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
				Eigen::MatrixXcd const&)> block_encoding_factory) {
	(void)hermiticity_tolerance;
	return circuit::create_qsvt_circuit(matrix, angles, lambda,
	                                    std::move(block_encoding_factory));
}

std::optional<circuit::Circuit> create_qsvt_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<double> const& qsvt_phases,
		double lambda) {
	return circuit::create_qsvt_circuit(encoding, qsvt_phases, lambda)
			.and_then([&](circuit::Circuit const& positive_branch)
					          -> std::optional<circuit::Circuit> {
				return circuit::create_qsvt_circuit(
						encoding, wx_to_runtime_conjugate_phases(qsvt_phases), -lambda)
						.transform([&](circuit::Circuit const& conjugate_branch) {
							return build_standard_polynomial_qsvt_circuit(
									positive_branch, conjugate_branch,
									qsvt_phases.size());
						});
			});
}

std::optional<circuit::Circuit> create_qsvt_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<std::pair<double, double>> const& angles,
		double lambda) {
	return circuit::create_qsvt_circuit(encoding, angles, lambda);
}

}  // namespace qsvt_tools

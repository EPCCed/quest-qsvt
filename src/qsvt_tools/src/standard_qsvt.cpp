//
// Created by Erich Essmann on 31/03/2025.
//
#include "standard_qsvt.hpp"

#include <array>
#include <complex>
#include <numbers>

namespace qsvt_tools::detail {
namespace {

auto standard_qsvt_readout_phase(std::size_t phase_count) -> Eigen::Matrix2cd {
	using complex_t = std::complex<double>;
	std::size_t const degree = phase_count - 1U;
	double const angle = degree == 0U ? 0.0
	                                  : (static_cast<double>(degree) - 1.0) *
	                                        std::numbers::pi / 2.0;
	complex_t const plus = std::exp(complex_t{0.0, angle});
	return (Eigen::Matrix2cd{} << plus, 0.0, 0.0, std::conj(plus)).finished();
}

auto standard_poly_circuit(circuit::Circuit const& positive_branch,
                           circuit::Circuit const& conjugate_branch,
                           std::size_t phase_count)
		-> circuit::CircuitBuildResult {
	auto positive = positive_branch.shifted(1).controlled({0}, {1});
	auto conjugate = conjugate_branch.shifted(1).controlled({0}, {1});
	if (!positive || !conjugate) {
		return std::unexpected(!positive ? positive.error() : conjugate.error());
	}
	auto hadamard = circuit::Circuit::from_gate(gates::HadamardOperation(0));
	auto pauli_x = circuit::Circuit::from_gate(gates::PauliXOperation(0));
	auto readout =
			circuit::Circuit::from_gate(gates::StateControlledUnitaryOperation(
					{}, {}, {0}, standard_qsvt_readout_phase(phase_count)));
	if (!hadamard || !pauli_x || !readout) {
		return std::unexpected(!hadamard  ? hadamard.error()
		                       : !pauli_x ? pauli_x.error()
		                                  : readout.error());
	}
	auto nodes = std::array{
			*hadamard,
			*pauli_x,
			std::move(*positive),
			*pauli_x,
			std::move(*conjugate),
			std::move(*readout),
			*hadamard,
	};
	return circuit::Circuit::from_sequence(nodes);
}

}  // namespace

QSVTApplyStatus apply_qsvt_canonical_checked(
		Qureg& qureg,
		Eigen::MatrixXcd const& matrix,
		qsp_tools::solvers::CanonicalWxImagU00Phases<double> const& phases,
		GQSVTPostselection postselection,
		std::function<
				std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
						Eigen::MatrixXcd const&)> block_encoding_factory) {
	if (postselection != GQSVTPostselection::None) {
		return QSVTApplyStatus::UnsupportedPostselection;
	}
	return create_qsvt_canonical_circuit(matrix, phases, 1e-12,
	                                     std::move(block_encoding_factory))
	    .transform([&](circuit::Circuit const& circuit) {
				circuit.apply(qureg);
				return QSVTApplyStatus::Success;
			})
	    .value_or(QSVTApplyStatus::CircuitBuildFailed);
}

QSVTApplyStatus apply_qsvt_canonical_checked(
		Qureg& qureg,
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		qsp_tools::solvers::CanonicalWxImagU00Phases<double> const& phases,
		GQSVTPostselection postselection) {
	if (postselection != GQSVTPostselection::None) {
		return QSVTApplyStatus::UnsupportedPostselection;
	}
	return create_qsvt_canonical_circuit(encoding, phases)
	    .transform([&](circuit::Circuit const& circuit) {
				circuit.apply(qureg);
				return QSVTApplyStatus::Success;
			})
	    .value_or(QSVTApplyStatus::CircuitBuildFailed);
}

auto create_qsvt_canonical_circuit(
		Eigen::MatrixXcd const& matrix,
		qsp_tools::solvers::CanonicalWxImagU00Phases<double> const& phases,
		double hermiticity_tolerance,
		std::function<
				std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
						Eigen::MatrixXcd const&)> block_encoding_factory)
		-> circuit::CircuitBuildResult {
	(void)hermiticity_tolerance;
	return circuit::create_qsvt_circuit(matrix, phases, block_encoding_factory)
	    .and_then([&](circuit::Circuit const& positive_branch)
	                  -> circuit::CircuitBuildResult {
				auto conjugate =
						qsp_tools::solvers::canonical_wx_conjugate_response(phases);
				return circuit::create_qsvt_circuit(matrix, conjugate,
		                                        block_encoding_factory)
		        .and_then([&](circuit::Circuit const& conjugate_branch) {
							return standard_poly_circuit(positive_branch, conjugate_branch,
			                                     phases.values().size());
						});
			});
}

auto create_qsvt_canonical_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		qsp_tools::solvers::CanonicalWxImagU00Phases<double> const& phases)
		-> circuit::CircuitBuildResult {
	return circuit::create_qsvt_circuit(encoding, phases)
	    .and_then([&](circuit::Circuit const& positive_branch)
	                  -> circuit::CircuitBuildResult {
				auto conjugate =
						qsp_tools::solvers::canonical_wx_conjugate_response(phases);
				return circuit::create_qsvt_circuit(encoding, conjugate)
		        .and_then([&](circuit::Circuit const& conjugate_branch) {
							return standard_poly_circuit(positive_branch, conjugate_branch,
			                                     phases.values().size());
						});
			});
}

}  // namespace qsvt_tools::detail

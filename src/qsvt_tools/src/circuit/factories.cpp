#include "detail.hpp"

namespace qsvt_tools::circuit {
using namespace detail;

namespace {

auto build_direct_generalized_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<Eigen::Matrix2cd> const& control_gates,
		qsvt_tools::GQSVTPostselection requested_postselection)
		-> CircuitBuildResult {
	auto circuit = CircuitBuilderAccess::qubitized(0, encoding, control_gates);
	return circuit.transform([&](Circuit const& value) {
		return value.with_gqsvt_layout(
				make_direct_layout(encoding, qsvt_tools::GQSVTStrategy::DirectHermitian,
		                       requested_postselection));
	});
}

auto hermitianized_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<Eigen::Matrix2cd> const& control_gates,
		qsvt_tools::GQSVTPostselection requested_postselection)
		-> CircuitBuildResult {
	auto circuit =
			CircuitBuilderAccess::generalized(0, 1, encoding, control_gates);
	return circuit.transform([&](Circuit const& value) {
		return value.with_gqsvt_layout(
				make_hermitianized_layout(encoding, requested_postselection));
	});
}

auto multiplication_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& source_encoding,
		std::vector<Eigen::Matrix2cd> const& control_gates,
		qsvt_tools::GQSVTPostselection requested_postselection)
		-> CircuitBuildResult {
	if (requested_postselection == qsvt_tools::GQSVTPostselection::None) {
		spdlog::error("Multiplication route requires odd or even postselection");
		return std::unexpected(CircuitBuildError::InvalidRouteContract);
	}

	auto product_encoding = encoding::multiply_adjoint_self(source_encoding);
	if (!product_encoding) {
		spdlog::error("Failed to build circuit-native multiplication encoding");
		return std::unexpected(CircuitBuildError::InvalidEncoding);
	}

	auto circuit =
			CircuitBuilderAccess::qubitized(0, *product_encoding, control_gates);
	if (!circuit) {
		return std::unexpected(circuit.error());
	}

	if (requested_postselection == qsvt_tools::GQSVTPostselection::Odd) {
		if (auto appended = append_projector(
						*circuit,
						LogicalSubspaceLayout{
								.ancilla_qubits = {0, 1},
								.ancilla_state = {0, 0},
								.query_qubits =
										contiguous_qubit_range(2, source_encoding.num_qubits),
								.isometry = source_encoding.right.layout.isometry,
						});
		    !appended) {
			return std::unexpected(appended.error());
		}
		auto sequence = Circuit::from_sequence(
				std::array{*circuit, source_encoding.unitary.shifted(2)});
		if (!sequence) {
			return std::unexpected(sequence.error());
		}
		*circuit = std::move(*sequence);
	}

	*circuit = circuit->with_gqsvt_layout(
			make_multiplication_layout(source_encoding, requested_postselection));
	return std::move(*circuit);
}

auto resolve_strategy(encoding::ProjectedUnitaryEncodingCircuit const& encoding,
                      qsvt_tools::GQSVTPostselection requested_postselection,
                      qsvt_tools::GQSVTStrategy requested_strategy)
		-> std::expected<qsvt_tools::GQSVTStrategy, CircuitBuildError> {
	switch (requested_strategy) {
		case qsvt_tools::GQSVTStrategy::Auto:
			return encoding.projected_hermitian &&
			               requested_postselection ==
			                   qsvt_tools::GQSVTPostselection::None
			           ? qsvt_tools::GQSVTStrategy::DirectHermitian
			           : qsvt_tools::GQSVTStrategy::Hermitianized;
		case qsvt_tools::GQSVTStrategy::DirectHermitian:
			if (!encoding.projected_hermitian) {
				spdlog::error(
						"Direct Hermitian GQSVT requested, but the projected-unitary "
						"encoding is not projected Hermitian");
				return std::unexpected(CircuitBuildError::UnsupportedRoute);
			}
			return requested_strategy;
		case qsvt_tools::GQSVTStrategy::Hermitianized:
		case qsvt_tools::GQSVTStrategy::Multiplication:
			return requested_strategy;
	}
	return std::unexpected(CircuitBuildError::UnsupportedRoute);
}

auto control_contract_error(qsvt_tools::GQSVTControls const& controls,
                            qsvt_tools::GQSVTPostselection postselection,
                            qsvt_tools::GQSVTStrategy strategy)
		-> std::expected<void, CircuitBuildError> {
	if (controls.sequence().gates.empty()) {
		return std::unexpected(CircuitBuildError::EmptyControlSequence);
	}

	if (controls.kind() == qsvt_tools::GQSVTControlKind::Direct) {
		if (strategy == qsvt_tools::GQSVTStrategy::Multiplication) {
			return std::unexpected(CircuitBuildError::InvalidRouteContract);
		}
		if (strategy == qsvt_tools::GQSVTStrategy::DirectHermitian &&
		    postselection != qsvt_tools::GQSVTPostselection::None) {
			return std::unexpected(CircuitBuildError::InvalidRouteContract);
		}
		return {};
	}

	if (controls.kind() != qsvt_tools::GQSVTControlKind::Reduced) {
		return std::unexpected(CircuitBuildError::InvalidRouteContract);
	}

	if (strategy != qsvt_tools::GQSVTStrategy::Multiplication) {
		return std::unexpected(CircuitBuildError::InvalidRouteContract);
	}

	if (controls.parity() != qsvt_tools::GQSVTParity::Odd &&
	    controls.parity() != qsvt_tools::GQSVTParity::Even) {
		return std::unexpected(CircuitBuildError::InvalidRouteContract);
	}

	if (postselection == qsvt_tools::GQSVTPostselection::None) {
		return std::unexpected(CircuitBuildError::InvalidRouteContract);
	}

	if (postselection_to_parity(postselection) != controls.parity()) {
		return std::unexpected(CircuitBuildError::InvalidRouteContract);
	}

	return {};
}

}  // namespace

CircuitBuildResult create_gqsvt_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		qsvt_tools::GQSVTControls const& controls,
		qsvt_tools::GQSVTPostselection requested_postselection,
		qsvt_tools::GQSVTStrategy strategy) {
	auto resolved_strategy =
			resolve_strategy(encoding, requested_postselection, strategy);
	if (!resolved_strategy) {
		return std::unexpected(resolved_strategy.error());
	}
	auto const contract = control_contract_error(
			controls, requested_postselection, *resolved_strategy);
	if (!contract) {
		spdlog::error("Invalid typed GQSVT controls: {}",
		              circuit_build_error_label(contract.error()));
		return std::unexpected(contract.error());
	}

	switch (*resolved_strategy) {
		case qsvt_tools::GQSVTStrategy::DirectHermitian:
			spdlog::info("Building GQSVT circuit via direct Hermitian qubitization");
			return build_direct_generalized_circuit(
					encoding, controls.sequence().gates, requested_postselection);
		case qsvt_tools::GQSVTStrategy::Hermitianized:
			spdlog::info("Building GQSVT circuit via circuit Hermitianization");
			return hermitianized_circuit(encoding, controls.sequence().gates,
			                             requested_postselection);
		case qsvt_tools::GQSVTStrategy::Multiplication:
			spdlog::info("Building GQSVT circuit via circuit multiplication");
			return multiplication_circuit(encoding, controls.sequence().gates,
			                              requested_postselection);
		case qsvt_tools::GQSVTStrategy::Auto:
			break;
	}
	return std::unexpected(CircuitBuildError::UnsupportedRoute);
}

CircuitBuildResult create_gqsvt_circuit(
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
				auto projected = encoding::from_block_encoding(original_encoding,
		                                                   hermiticity_tolerance);
				if (!projected) {
					return CircuitBuildResult{
							std::unexpected(CircuitBuildError::InvalidEncoding)};
				}
				return create_gqsvt_circuit(*projected, controls,
		                                requested_postselection, strategy);
			});
}

CircuitBuildResult create_qsvt_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		qsp_tools::solvers::CanonicalWxImagU00Phases<double> const& phases) {
	spdlog::info("Building standard QSVT circuit on projected-unitary encoding");
	return CircuitBuilderAccess::standard(encoding, phases);
}

CircuitBuildResult create_qsvt_circuit(
		Eigen::MatrixXcd const& matrix,
		qsp_tools::solvers::CanonicalWxImagU00Phases<double> const& phases,
		std::function<
				std::optional<block_encoding::BlockEncoding<Eigen::MatrixXcd>>(
						Eigen::MatrixXcd const&)> block_encoding_factory) {
	spdlog::info("Building standard QSVT circuit on canonical block encoding");
	return with_block_encoding(
			matrix, block_encoding_factory,
			"Failed to create block encoding of the input matrix",
			[&](auto const& original_encoding) -> CircuitBuildResult {
				auto encoding = encoding::from_block_encoding(original_encoding);
				if (!encoding) {
					return std::unexpected(CircuitBuildError::InvalidEncoding);
				}
				return CircuitBuilderAccess::standard(*encoding, phases);
			});
}

}  // namespace qsvt_tools::circuit

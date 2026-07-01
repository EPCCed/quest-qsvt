module;
#include <expected>
#include <vector>
#include <optional>

#include <Eigen/Dense>
#include <spdlog/spdlog.h>

module qsvt.tools.circuit;
import :core;
import :utils;
import :impl;
import qsvt.tools.encoding;
import qsvt.tools.encoding.projected;


namespace qsvt_tools::circuit {
using namespace qsvt_tools::circuit::detail;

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
	circuit->set_gqsvt_layout(make_direct_layout(
			encoding, qsvt_tools::GQSVTStrategy::DirectHermitian,
			requested_postselection));
	return circuit;
}

auto hermitianized_circuit(
		encoding::ProjectedUnitaryEncodingCircuit const& encoding,
		std::vector<Eigen::Matrix2cd> const& control_gates,
		qsvt_tools::GQSVTPostselection requested_postselection)
		-> std::optional<Circuit> {
	auto circuit = Circuit::build_gqsvt_circuit(0, 1, encoding, control_gates);
	if (!circuit) {
		return std::nullopt;
	}
	circuit->set_gqsvt_layout(
			make_hermitianized_layout(encoding, requested_postselection));
	return circuit;
}

auto multiplication_circuit(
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

	circuit->set_gqsvt_layout(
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

	if (controls.kind == qsvt_tools::GQSVTControlKind::Direct) {
		if (strategy == qsvt_tools::GQSVTStrategy::Multiplication) {
			return std::unexpected(
					"direct-polynomial controls cannot be used on the multiplication route; use reduced multiplication controls");
		}
		return {};
	}

	if (controls.kind != qsvt_tools::GQSVTControlKind::Reduced) {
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
			return hermitianized_circuit(
					encoding, control_gates, requested_postselection);
		case qsvt_tools::GQSVTStrategy::Multiplication:
			spdlog::info("Building GQSVT circuit via circuit multiplication");
			return multiplication_circuit(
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

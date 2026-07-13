#include "encoding/projected_unitary_encoding.hpp"

#include "circuit_utils.hpp"
#include "gates.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <memory>
#include <ranges>
#include <type_traits>
#include <vector>

namespace qsvt_tools::encoding {
namespace {

auto projector_complement_flag_flip(Eigen::MatrixXcd const& projector)
		-> Eigen::MatrixXcd {
	auto const dim = projector.rows();
	Eigen::MatrixXcd const identity = Eigen::MatrixXcd::Identity(dim, dim);
	Eigen::MatrixXcd const complement = (identity - projector).eval();

	Eigen::MatrixXcd flip = Eigen::MatrixXcd::Zero(2 * dim, 2 * dim);
	flip.topLeftCorner(dim, dim) = projector;
	flip.topRightCorner(dim, dim) = complement;
	flip.bottomLeftCorner(dim, dim) = complement;
	flip.bottomRightCorner(dim, dim) = projector;
	return flip;
}

auto coordinate_projector(Eigen::MatrixXcd const& isometry, double tolerance)
		-> std::optional<circuit::CoordinateProjector> {
	std::vector<std::size_t> indices;
	indices.reserve(static_cast<std::size_t>(isometry.cols()));
	for (Eigen::Index col = 0; col < isometry.cols(); ++col) {
		Eigen::Index row = 0;
		isometry.col(col).cwiseAbs().maxCoeff(&row);
		if (std::abs(std::abs(isometry(row, col)) - 1.0) > tolerance) {
			return std::nullopt;
		}
		for (Eigen::Index check = 0; check < isometry.rows(); ++check) {
			if (check != row && std::abs(isometry(check, col)) > tolerance) {
				return std::nullopt;
			}
		}
		indices.push_back(static_cast<std::size_t>(row));
	}
	std::ranges::sort(indices);
	if (std::ranges::adjacent_find(indices) != indices.end()) {
		return std::nullopt;
	}
	return circuit::CoordinateProjector{
			.dimension = static_cast<std::size_t>(isometry.rows()),
			.basis_indices = std::move(indices),
	};
}

auto make_projector_descriptor(Eigen::MatrixXcd const& isometry)
		-> circuit::ProjectorDescriptorHandle {
	auto value = [&]() -> circuit::ProjectorDescriptorValue {
		if (auto coordinate = coordinate_projector(isometry, 1e-12)) {
			return std::move(*coordinate);
		}
		return circuit::IsometryProjector{
				std::make_shared<circuit::MatrixPayload const>(
						circuit::MatrixPayload{isometry})};
	}();
	return std::make_shared<circuit::ProjectorDescriptor const>(
			circuit::ProjectorDescriptor{std::move(value)});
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

auto make_projector_circuit(Eigen::MatrixXcd isometry,
                            std::vector<int> query_qubits)
		-> std::optional<ProjectorCircuit> {
	auto descriptor = make_projector_descriptor(isometry);
	auto reflection = circuit::Circuit::from_gate(
			gates::ProjectorReflectionOperation(query_qubits, descriptor));
	if (!reflection) {
		return std::nullopt;
	}
	return ProjectorCircuit{
			.layout =
					circuit::LogicalSubspaceLayout{
							.query_qubits = query_qubits,
							.isometry = std::move(isometry),
					},
			.descriptor = descriptor,
			.reflection = std::move(*reflection),
			.flag_flip_factory = [descriptor, query_qubits](int flag_qubit)
					-> std::optional<circuit::Circuit> {
				auto targets = query_qubits;
				targets.push_back(flag_qubit);
				auto payload = circuit::make_matrix_payload(
						projector_complement_flag_flip(dense_projector(*descriptor)));
				if (!payload) {
					return std::nullopt;
				}
				auto circuit = circuit::Circuit::from_gate(
						gates::StateControlledUnitaryOperation({}, {}, targets, *payload));
				return circuit ? std::optional{std::move(*circuit)} : std::nullopt;
			},
	};
}

auto make_product_projector_circuit(
		ProjectedUnitaryEncodingCircuit const& encoding)
		-> std::optional<ProjectorCircuit> {
	auto query_qubits = circuit::contiguous_qubit_range(1, encoding.num_qubits);
	auto product_targets = query_qubits;
	product_targets.push_back(0);

	auto const product_descriptor = std::visit(
			[&](auto const& value) -> circuit::ProjectorDescriptorHandle {
				using value_type = std::remove_cvref_t<decltype(value)>;
				if constexpr (std::same_as<value_type, circuit::CoordinateProjector>) {
					return std::make_shared<circuit::ProjectorDescriptor const>(
							circuit::ProjectorDescriptor{circuit::CoordinateProjector{
									.dimension = 2U * value.dimension,
									.basis_indices = value.basis_indices}});
				} else {
					auto const& source = encoding.right.layout.isometry;
					Eigen::MatrixXcd product =
							Eigen::MatrixXcd::Zero(2 * source.rows(), source.cols());
					product.topRows(source.rows()) = source;
					return make_projector_descriptor(product);
				}
			},
			encoding.right.descriptor->value);
	auto reflection = circuit::Circuit::from_gate(
			gates::ProjectorReflectionOperation(product_targets, product_descriptor));
	if (!reflection) {
		return std::nullopt;
	}
	return ProjectorCircuit{
			.layout =
					circuit::LogicalSubspaceLayout{
							.ancilla_qubits = {0},
							.ancilla_state = {0},
							.query_qubits = query_qubits,
							.isometry = encoding.right.layout.isometry,
					},
			.descriptor = std::move(product_descriptor),
			.reflection = std::move(*reflection),
			.flag_flip_factory = {},
	};
}

auto is_projected_hermitian(
		block_encoding::BlockEncoding<Eigen::MatrixXcd> const& block_encoding,
		double tolerance) -> bool {
	if (block_encoding.PiL.cols() != block_encoding.PiR.cols()) {
		return false;
	}
	auto const u_diff =
			(block_encoding.U - block_encoding.U.adjoint()).lpNorm<Eigen::Infinity>();
	auto const pi_diff =
			(block_encoding.PiL - block_encoding.PiR).lpNorm<Eigen::Infinity>();
	return u_diff <= tolerance && pi_diff <= tolerance;
}

}  // namespace

auto ProjectorCircuit::phase(double angle) const
		-> std::optional<circuit::Circuit> {
	if (!descriptor) {
		return std::nullopt;
	}
	auto circuit = circuit::Circuit::from_gate(
			gates::ProjectorPhaseOperation(layout.query_qubits, descriptor, angle));
	return circuit ? std::optional{std::move(*circuit)} : std::nullopt;
}

auto ProjectorCircuit::mark_complement(int flag_qubit) const
		-> std::optional<circuit::Circuit> {
	if (!flag_flip_factory) {
		return std::nullopt;
	}
	return flag_flip_factory(flag_qubit);
}

auto from_block_encoding(
		block_encoding::BlockEncoding<Eigen::MatrixXcd> const& block_encoding,
		double hermiticity_tolerance)
		-> std::optional<ProjectedUnitaryEncodingCircuit> {
	auto const num_qubits =
			circuit::qubits_for_dimension(block_encoding.U.rows());
	if (!num_qubits || block_encoding.U.rows() != block_encoding.U.cols()) {
		return std::nullopt;
	}

	auto query_qubits = circuit::contiguous_qubit_range(0, *num_qubits);
	auto payload = circuit::make_matrix_payload(block_encoding.U);
	if (!payload) {
		return std::nullopt;
	}
	auto unitary = circuit::Circuit::from_gate(
			gates::StateControlledUnitaryOperation({}, {}, query_qubits, *payload));
	if (!unitary) {
		return std::nullopt;
	}
	auto left = make_projector_circuit(block_encoding.PiL, query_qubits);
	auto right = make_projector_circuit(block_encoding.PiR, query_qubits);
	if (!left || !right) {
		return std::nullopt;
	}

	return ProjectedUnitaryEncodingCircuit{
			.num_qubits = *num_qubits,
			.unitary = *unitary,
			.adjoint = unitary->adjoint(),
			.left = std::move(*left),
			.right = std::move(*right),
			.alpha = block_encoding.alpha,
			.projected_hermitian =
					is_projected_hermitian(block_encoding, hermiticity_tolerance),
	};
}

auto create_projected_unitary_encoding(Eigen::MatrixXcd const& matrix,
                                       double hermiticity_tolerance)
		-> std::optional<ProjectedUnitaryEncodingCircuit> {
	return block_encoding::create_block_encoding(matrix).and_then(
			[hermiticity_tolerance](auto const& block_encoding)
					-> std::optional<ProjectedUnitaryEncodingCircuit> {
				return from_block_encoding(block_encoding, hermiticity_tolerance);
			});
}

auto multiply_adjoint_self(ProjectedUnitaryEncodingCircuit const& encoding)
		-> std::optional<ProjectedUnitaryEncodingCircuit> {
	if (encoding.num_qubits <= 0) {
		return std::nullopt;
	}

	auto flag_flip_targets =
			circuit::contiguous_qubit_range(1, encoding.num_qubits);
	flag_flip_targets.push_back(0);
	auto flag_flip_payload =
			circuit::make_matrix_payload(projector_complement_flag_flip(
					dense_projector(*encoding.left.descriptor)));
	if (!flag_flip_payload) {
		return std::nullopt;
	}
	auto left_flag_flip =
			circuit::Circuit::from_gate(gates::StateControlledUnitaryOperation(
					{}, {}, flag_flip_targets, *flag_flip_payload));
	if (!left_flag_flip) {
		return std::nullopt;
	}
	auto sequence = std::array{encoding.unitary.shifted(1), *left_flag_flip,
	                           encoding.adjoint.shifted(1)};
	auto unitary = circuit::Circuit::from_sequence(sequence);
	if (!unitary) {
		return std::nullopt;
	}

	auto product_projector_circuit = make_product_projector_circuit(encoding);
	if (!product_projector_circuit) {
		return std::nullopt;
	}
	return ProjectedUnitaryEncodingCircuit{
			.num_qubits = encoding.num_qubits + 1,
			.unitary = *unitary,
			.adjoint = unitary->adjoint(),
			.left = *product_projector_circuit,
			.right = std::move(*product_projector_circuit),
			.alpha = encoding.alpha * encoding.alpha,
			.projected_hermitian = true,
	};
}

}  // namespace qsvt_tools::encoding

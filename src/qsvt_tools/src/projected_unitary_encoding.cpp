#include "encoding/projected_unitary_encoding.hpp"

#include "gates.hpp"

#include <bit>
#include <cmath>
#include <complex>
#include <cstdint>
#include <numbers>
#include <vector>

namespace qsvt_tools::encoding {
namespace {

auto contiguous_qubit_range(int count) -> std::vector<int> {
	std::vector<int> qubits(static_cast<std::size_t>(count));
	for (int idx = 0; idx < count; ++idx) {
		qubits[static_cast<std::size_t>(idx)] = idx;
	}
	return qubits;
}

auto log2_power_of_two(Eigen::Index dim) -> std::optional<int> {
	if (dim <= 0) {
		return std::nullopt;
	}
	auto const unsigned_dim = static_cast<std::uint64_t>(dim);
	if (!std::has_single_bit(unsigned_dim)) {
		return std::nullopt;
	}
	return static_cast<int>(std::countr_zero(unsigned_dim));
}

auto projector_from_isometry(Eigen::MatrixXcd const& isometry) -> Eigen::MatrixXcd {
	return (isometry * isometry.adjoint()).eval();
}

auto projector_phase_unitary(Eigen::MatrixXcd const& projector, double phase)
		-> Eigen::MatrixXcd {
	std::complex<double> const plus = std::exp(std::complex<double>{0.0, phase});
	std::complex<double> const minus =
			std::exp(std::complex<double>{0.0, -phase});
	return (minus * Eigen::MatrixXcd::Identity(projector.rows(), projector.cols()) +
	        (plus - minus) * projector)
			.eval();
}

auto projector_complement_flag_flip(Eigen::MatrixXcd const& projector)
		-> Eigen::MatrixXcd {
	auto const dim = projector.rows();
	Eigen::MatrixXcd const identity =
			Eigen::MatrixXcd::Identity(dim, dim);
	Eigen::MatrixXcd const complement = (identity - projector).eval();

	Eigen::MatrixXcd flip = Eigen::MatrixXcd::Zero(2 * dim, 2 * dim);
	flip.topLeftCorner(dim, dim) = projector;
	flip.topRightCorner(dim, dim) = complement;
	flip.bottomLeftCorner(dim, dim) = complement;
	flip.bottomRightCorner(dim, dim) = projector;
	return flip;
}

auto product_projector(Eigen::MatrixXcd const& right_projector)
		-> Eigen::MatrixXcd {
	auto const dim = right_projector.rows();
	Eigen::MatrixXcd projector = Eigen::MatrixXcd::Zero(2 * dim, 2 * dim);
	projector.topLeftCorner(dim, dim) = right_projector;
	return projector;
}

auto make_projector_circuit(Eigen::MatrixXcd isometry,
                            std::vector<int> query_qubits)
		-> ProjectorCircuit {
	auto const projector = projector_from_isometry(isometry);

	circuit::Circuit reflection;
	reflection.add_unitary(
			query_qubits,
			gates::reflection_matrix<
					Eigen::MatrixXcd, gates::reflection_convention::Negative>(
					isometry));

	return ProjectorCircuit{
			.layout =
					circuit::LogicalSubspaceLayout{
							.query_qubits = query_qubits,
							.isometry = std::move(isometry),
					},
			.reflection = std::move(reflection),
			.phase_factory =
					[projector, query_qubits](double phase)
							-> std::optional<circuit::Circuit> {
						circuit::Circuit circuit;
						circuit.add_unitary(query_qubits,
						                    projector_phase_unitary(projector, phase));
						return circuit;
					},
			.flag_flip_factory =
					[projector, query_qubits](int flag_qubit)
							-> std::optional<circuit::Circuit> {
						auto targets = query_qubits;
						targets.push_back(flag_qubit);
						circuit::Circuit circuit;
						circuit.add_unitary(targets,
						                    projector_complement_flag_flip(projector));
						return circuit;
					},
	};
}

auto make_product_projector_circuit(
		ProjectedUnitaryEncodingCircuit const& encoding) -> ProjectorCircuit {
	auto query_qubits = contiguous_qubit_range(encoding.num_qubits);
	for (auto& qubit : query_qubits) {
		++qubit;
	}
	auto const product_targets = [&] {
		auto targets = query_qubits;
		targets.push_back(0);
		return targets;
	}();

	Eigen::MatrixXcd const right_projector =
			projector_from_isometry(encoding.right.layout.isometry);
	Eigen::MatrixXcd const product = product_projector(right_projector);

	circuit::Circuit reflection;
	reflection.add_multi_qubit_phase_shift({0}, std::numbers::pi);
	reflection.append_controlled(encoding.right.reflection.shifted(1), {0}, {0});

	return ProjectorCircuit{
			.layout =
					circuit::LogicalSubspaceLayout{
							.ancilla_qubits = {0},
							.ancilla_state = {0},
							.query_qubits = query_qubits,
							.isometry = encoding.right.layout.isometry,
					},
			.reflection = std::move(reflection),
			.phase_factory =
					[product, product_targets](double phase)
							-> std::optional<circuit::Circuit> {
						circuit::Circuit circuit;
						circuit.add_unitary(product_targets,
						                    projector_phase_unitary(product, phase));
						return circuit;
					},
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
	if (!phase_factory) {
		return std::nullopt;
	}
	return phase_factory(angle);
}

auto ProjectorCircuit::flip_complement_into_flag(int flag_qubit) const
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
	auto const num_qubits = log2_power_of_two(block_encoding.U.rows());
	if (!num_qubits || block_encoding.U.rows() != block_encoding.U.cols()) {
		return std::nullopt;
	}

	auto query_qubits = contiguous_qubit_range(*num_qubits);
	circuit::Circuit unitary;
	unitary.add_unitary(query_qubits, block_encoding.U);

	circuit::Circuit adjoint;
	adjoint.add_unitary(query_qubits, block_encoding.U, true);

	return ProjectedUnitaryEncodingCircuit{
			.num_qubits = *num_qubits,
			.unitary = std::move(unitary),
			.adjoint = std::move(adjoint),
			.left = make_projector_circuit(block_encoding.PiL, query_qubits),
			.right = make_projector_circuit(block_encoding.PiR, std::move(query_qubits)),
			.alpha = block_encoding.alpha,
			.projected_hermitian =
					is_projected_hermitian(block_encoding, hermiticity_tolerance),
	};
}

auto create_projected_unitary_encoding(Eigen::MatrixXcd const& matrix,
                                       double hermiticity_tolerance)
		-> std::optional<ProjectedUnitaryEncodingCircuit> {
	return block_encoding::create_block_encoding(matrix)
			.and_then([hermiticity_tolerance](auto const& block_encoding)
					          -> std::optional<ProjectedUnitaryEncodingCircuit> {
				return from_block_encoding(block_encoding, hermiticity_tolerance);
			});
}

auto multiply_adjoint_self(ProjectedUnitaryEncodingCircuit const& encoding)
		-> std::optional<ProjectedUnitaryEncodingCircuit> {
	if (encoding.num_qubits <= 0) {
		return std::nullopt;
	}

	auto query_qubits = contiguous_qubit_range(encoding.num_qubits);
	for (auto& qubit : query_qubits) {
		++qubit;
	}
	auto flag_flip_targets = query_qubits;
	flag_flip_targets.push_back(0);

	circuit::Circuit left_flag_flip;
	left_flag_flip.add_unitary(
			flag_flip_targets,
			projector_complement_flag_flip(
					projector_from_isometry(encoding.left.layout.isometry)));

	circuit::Circuit unitary;
	unitary.append(encoding.unitary.shifted(1));
	unitary.append(left_flag_flip);
	unitary.append(encoding.adjoint.shifted(1));

	circuit::Circuit adjoint;
	adjoint.append(encoding.unitary.shifted(1));
	adjoint.append(left_flag_flip);
	adjoint.append(encoding.adjoint.shifted(1));

	auto product_projector_circuit = make_product_projector_circuit(encoding);
	return ProjectedUnitaryEncodingCircuit{
			.num_qubits = encoding.num_qubits + 1,
			.unitary = std::move(unitary),
			.adjoint = std::move(adjoint),
			.left = product_projector_circuit,
			.right = std::move(product_projector_circuit),
			.alpha = encoding.alpha * encoding.alpha,
			.projected_hermitian = true,
	};
}

}  // namespace qsvt_tools::encoding

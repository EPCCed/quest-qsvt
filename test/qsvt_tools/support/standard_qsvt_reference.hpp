#pragma once

#include <standard_qsvt.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <Eigen/SVD>
#include <functional>
#include <numbers>
#include <span>
#include <vector>

namespace test::standard_qsvt_reference {

using complex_t = std::complex<double>;

[[nodiscard]] inline auto phase(double angle) -> Eigen::Matrix2cd {
	return (Eigen::Matrix2cd{} << std::polar(1.0, angle), 0.0, 0.0,
	        std::polar(1.0, -angle))
	    .finished();
}

[[nodiscard]] inline auto wx_signal(double x) -> Eigen::Matrix2cd {
	auto const complement = std::sqrt(std::max(0.0, 1.0 - x * x));
	return (Eigen::Matrix2cd{} << x, complex_t{0.0, complement},
	        complex_t{0.0, complement}, x)
	    .finished();
}

/** py-qsp's public Wx product, evaluated without production phase lowering. */
[[nodiscard]] inline auto raw_wx_product(std::span<double const> angles,
                                         double x) -> Eigen::Matrix2cd {
	auto product = phase(angles.front());
	for (std::size_t index = 1U; index < angles.size(); ++index) {
		product = (product * wx_signal(x) * phase(angles[index])).eval();
	}
	return product;
}

[[nodiscard]] inline auto raw_response(std::span<double const> angles,
                                       bool symmetric,
                                       double x) -> double {
	auto const product = raw_wx_product(angles, x);
	if (symmetric) {
		return std::imag(product(0, 0));
	}
	return std::real(product.sum()) / 2.0;
}

[[nodiscard]] inline auto projector_phases(
		std::span<double const> public_angles,
		bool laurent) -> std::vector<double> {
	auto phases = std::vector<double>{public_angles.begin(), public_angles.end()};
	if (laurent) {
		phases.front() += std::numbers::pi / 2.0;
	}
	if (phases.size() == 1U) {
		phases.front() -= std::numbers::pi / 2.0;
		return phases;
	}
	phases.front() -= std::numbers::pi / 4.0;
	for (std::size_t index = 1U; index + 1U < phases.size(); ++index) {
		phases[index] -= std::numbers::pi / 2.0;
	}
	phases.back() -= std::numbers::pi / 4.0;
	return phases;
}

[[nodiscard]] inline auto projected_phase(Eigen::MatrixXcd const& isometry,
                                          double angle) -> Eigen::MatrixXcd {
	auto const projector = (isometry * isometry.adjoint()).eval();
	auto const identity =
			Eigen::MatrixXcd::Identity(projector.rows(), projector.cols());
	return (std::polar(1.0, -angle) * identity +
	        (std::polar(1.0, angle) - std::polar(1.0, -angle)) * projector)
	    .eval();
}

[[nodiscard]] inline auto branch(Eigen::MatrixXcd const& oracle,
                                 Eigen::MatrixXcd const& left,
                                 Eigen::MatrixXcd const& right,
                                 std::span<double const> phases)
		-> Eigen::MatrixXcd {
	auto const degree = phases.size() - 1U;
	Eigen::MatrixXcd result =
			Eigen::MatrixXcd::Identity(oracle.rows(), oracle.cols());
	for (std::size_t k = degree;; --k) {
		auto const& isometry = (k % 2U) == (degree % 2U) ? right : left;
		result = (projected_phase(isometry, phases[k]) * result).eval();
		if (k == 0U) {
			break;
		}
		Eigen::MatrixXcd const next_oracle = [&]() -> Eigen::MatrixXcd {
			if ((k % 2U) == (degree % 2U)) {
				return oracle;
			}
			return oracle.adjoint();
		}();
		result = (next_oracle * result).eval();
	}
	return result;
}

[[nodiscard]] inline auto response_gate(Eigen::Matrix2cd const& gate,
                                        Eigen::Index source_dimension)
		-> Eigen::MatrixXcd {
	Eigen::MatrixXcd result =
			Eigen::MatrixXcd::Zero(2 * source_dimension, 2 * source_dimension);
	for (Eigen::Index source = 0; source < source_dimension; ++source) {
		result.block<2, 2>(2 * source, 2 * source) = gate;
	}
	return result;
}

[[nodiscard]] inline auto controlled_response_one(Eigen::MatrixXcd const& gate)
		-> Eigen::MatrixXcd {
	auto const source_dimension = gate.rows();
	Eigen::MatrixXcd result =
			Eigen::MatrixXcd::Identity(2 * source_dimension, 2 * source_dimension);
	for (Eigen::Index row = 0; row < source_dimension; ++row) {
		for (Eigen::Index column = 0; column < source_dimension; ++column) {
			result(2 * row + 1, 2 * column + 1) = gate(row, column);
		}
	}
	return result;
}

/** Dense Remark-11 transform in QuEST's little-endian response-qubit order. */
[[nodiscard]] inline auto full_transform(Eigen::MatrixXcd const& oracle,
                                         Eigen::MatrixXcd const& left,
                                         Eigen::MatrixXcd const& right,
                                         std::span<double const> public_angles,
                                         bool laurent) -> Eigen::MatrixXcd {
	auto const phases = projector_phases(public_angles, laurent);
	auto conjugate = phases;
	std::ranges::transform(conjugate, conjugate.begin(), std::negate<>{});
	auto const positive = branch(oracle, left, right, phases);
	auto const negative = branch(oracle, left, right, conjugate);
	auto const dimension = oracle.rows();
	auto const inverse_sqrt_two = 1.0 / std::sqrt(2.0);
	auto const hadamard = (Eigen::Matrix2cd{} << inverse_sqrt_two,
	                       inverse_sqrt_two, inverse_sqrt_two, -inverse_sqrt_two)
	                          .finished();
	auto const pauli_x = (Eigen::Matrix2cd{} << 0.0, 1.0, 1.0, 0.0).finished();
	auto const degree = public_angles.size() - 1U;
	auto const reduced = degree == 0U ? 0U : (degree - 1U) % 4U;
	auto const rz_angle = -static_cast<double>(reduced) * std::numbers::pi;
	auto const rotate_z = (Eigen::Matrix2cd{} << std::polar(1.0, -rz_angle / 2.0),
	                       0.0, 0.0, std::polar(1.0, rz_angle / 2.0))
	                          .finished();

	Eigen::MatrixXcd result =
			Eigen::MatrixXcd::Identity(2 * dimension, 2 * dimension);
	auto const append = [&](Eigen::MatrixXcd const& operation) {
		result = (operation * result).eval();
	};
	append(response_gate(hadamard, dimension));
	append(response_gate(pauli_x, dimension));
	append(controlled_response_one(positive));
	append(response_gate(pauli_x, dimension));
	append(controlled_response_one(negative));
	append(response_gate(rotate_z, dimension));
	append(response_gate(hadamard, dimension));
	return result;
}

[[nodiscard]] inline auto physical_basis_index(
		qsvt_tools::LogicalSubspaceLayout const& layout,
		std::size_t query_basis) -> std::size_t {
	auto index = std::size_t{0};
	for (auto const control : layout.ancillas().values()) {
		if (control.on) {
			index |= std::size_t{1} << control.qubit.value;
		}
	}
	for (std::size_t bit = 0U; bit < layout.query().size(); ++bit) {
		if (((query_basis >> bit) & 1U) != 0U) {
			index |= std::size_t{1} << layout.query()[bit].value;
		}
	}
	return index;
}

[[nodiscard]] inline auto embed(qsvt_tools::LogicalSubspaceLayout const& layout,
                                Eigen::VectorXcd const& logical,
                                std::uint32_t total_qubits)
		-> Eigen::VectorXcd {
	auto const ambient = (layout.isometry()->value() * logical).eval();
	Eigen::VectorXcd physical = Eigen::VectorXcd::Zero(
			static_cast<Eigen::Index>(std::size_t{1} << total_qubits));
	for (Eigen::Index row = 0; row < ambient.rows(); ++row) {
		physical(static_cast<Eigen::Index>(physical_basis_index(
				layout, static_cast<std::size_t>(row)))) = ambient(row);
	}
	return physical;
}

[[nodiscard]] inline auto extract(
		qsvt_tools::LogicalSubspaceLayout const& layout,
		Eigen::VectorXcd const& physical) -> Eigen::VectorXcd {
	Eigen::VectorXcd ambient =
			Eigen::VectorXcd::Zero(layout.isometry()->value().rows());
	for (Eigen::Index row = 0; row < ambient.rows(); ++row) {
		ambient(row) = physical(static_cast<Eigen::Index>(
				physical_basis_index(layout, static_cast<std::size_t>(row))));
	}
	return (layout.isometry()->value().adjoint() * ambient).eval();
}

[[nodiscard]] inline auto svd_transform(Eigen::MatrixXcd const& matrix,
                                        double alpha,
                                        std::span<double const> public_angles,
                                        bool symmetric) -> Eigen::MatrixXcd {
	auto const normalized = (matrix / alpha).eval();
	Eigen::JacobiSVD<Eigen::MatrixXcd> svd(
			normalized, Eigen::ComputeThinU | Eigen::ComputeThinV);
	auto const singular_values = svd.singularValues();
	auto transformed = Eigen::VectorXcd{singular_values.size()};
	for (Eigen::Index index = 0; index < singular_values.size(); ++index) {
		transformed(index) =
				raw_response(public_angles, symmetric, singular_values(index));
	}
	auto const degree = public_angles.size() - 1U;
	if ((degree % 2U) != 0U) {
		return (svd.matrixU() * transformed.asDiagonal() * svd.matrixV().adjoint())
		    .eval();
	}
	auto const p_zero = raw_response(public_angles, symmetric, 0.0);
	auto correction = transformed.array() - p_zero;
	return (p_zero * Eigen::MatrixXcd::Identity(matrix.cols(), matrix.cols()) +
	        svd.matrixV() * correction.matrix().asDiagonal() *
	            svd.matrixV().adjoint())
	    .eval();
}

[[nodiscard]] inline auto max_error(Eigen::MatrixXcd const& left,
                                    Eigen::MatrixXcd const& right) -> double {
	return (left - right).cwiseAbs().maxCoeff();
}

}  // namespace test::standard_qsvt_reference

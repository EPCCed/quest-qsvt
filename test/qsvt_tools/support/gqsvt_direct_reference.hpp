#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <Eigen/Core>
#include <numbers>
#include <span>
#include <vector>

namespace test::gqsvt_direct_reference {

using complex_t = std::complex<double>;

[[nodiscard]] inline auto target_upper_left() -> Eigen::Matrix2cd {
	return (Eigen::Matrix2cd{} << 0.0, -1.0, 1.0, 0.0).finished();
}

/** Ni et al. Eq. (12), evaluated independently of typed gate lowering. */
[[nodiscard]] inline auto ni_gate(double psi, double phi) -> Eigen::Matrix2cd {
	auto constexpr imaginary = complex_t{0.0, 1.0};
	auto const cosine = std::cos(psi);
	auto const sine = std::sin(psi);
	return (Eigen::Matrix2cd{} << cosine, std::exp(imaginary * phi) * sine,
	        -std::exp(-imaginary * phi) * sine, cosine)
	    .finished();
}

/** K-absorbed sequence convention used by GQSPControlSequence. */
[[nodiscard]] inline auto ni_controls(std::span<double const> psi,
                                      std::span<double const> phi)
		-> std::vector<Eigen::Matrix2cd> {
	auto result = std::vector<Eigen::Matrix2cd>{};
	result.reserve(psi.size());
	for (std::size_t index = 0U; index < psi.size(); ++index) {
		result.push_back(ni_gate(psi[index], phi[index]));
	}
	result.back() = (result.back() * target_upper_left()).eval();
	return result;
}

[[nodiscard]] inline auto response_gate(Eigen::Matrix2cd const& gate,
                                        Eigen::Index source_dimension)
		-> Eigen::MatrixXcd {
	auto result =
			Eigen::MatrixXcd::Zero(2 * source_dimension, 2 * source_dimension).eval();
	for (Eigen::Index source = 0; source < source_dimension; ++source) {
		result.block<2, 2>(2 * source, 2 * source) = gate;
	}
	return result;
}

[[nodiscard]] inline auto open_controlled_source(Eigen::MatrixXcd const& gate)
		-> Eigen::MatrixXcd {
	auto const source_dimension = gate.rows();
	auto result =
			Eigen::MatrixXcd::Identity(2 * source_dimension, 2 * source_dimension)
					.eval();
	for (Eigen::Index row = 0; row < source_dimension; ++row) {
		for (Eigen::Index column = 0; column < source_dimension; ++column) {
			result(2 * row, 2 * column) = gate(row, column);
		}
	}
	return result;
}

[[nodiscard]] inline auto closed_controlled_source(Eigen::MatrixXcd const& gate)
		-> Eigen::MatrixXcd {
	auto const source_dimension = gate.rows();
	auto result =
			Eigen::MatrixXcd::Identity(2 * source_dimension, 2 * source_dimension)
					.eval();
	for (Eigen::Index row = 0; row < source_dimension; ++row) {
		for (Eigen::Index column = 0; column < source_dimension; ++column) {
			result(2 * row + 1, 2 * column + 1) = gate(row, column);
		}
	}
	return result;
}

[[nodiscard]] inline auto projector_reflection(Eigen::MatrixXcd const& isometry)
		-> Eigen::MatrixXcd {
	auto const projector = (isometry * isometry.adjoint()).eval();
	return (2.0 * projector -
	        Eigen::MatrixXcd::Identity(projector.rows(), projector.cols()))
	    .eval();
}

/**
 * Direct Definition-2/C5 circuit in physical column-state execution order.
 *
 * The expected value is built from the admitted matrices themselves, not from
 * typed rotation factors or the production expression graph.
 */
[[nodiscard]] inline auto full_transform(
		Eigen::MatrixXcd const& oracle,
		Eigen::MatrixXcd const& isometry,
		std::span<Eigen::Matrix2cd const> k_absorbed_controls) -> Eigen::MatrixXcd {
	auto const reflection = projector_reflection(isometry);
	auto result =
			Eigen::MatrixXcd::Identity(2 * oracle.rows(), 2 * oracle.rows()).eval();
	auto const append = [&](Eigen::MatrixXcd const& operation) {
		result = (operation * result).eval();
	};

	// Physically K then raw G_d is exactly the stored G_d K operation.
	append(response_gate(k_absorbed_controls.back(), oracle.rows()));
	for (auto index = k_absorbed_controls.size() - 1U; index-- > 0U;) {
		append(open_controlled_source(oracle));
		append(open_controlled_source(reflection));
		append(response_gate(k_absorbed_controls[index], oracle.rows()));
	}
	return result;
}

/** The known-defective legacy/forward physical traversal, for a negative
 * witness. */
[[nodiscard]] inline auto forward_physical_transform(
		Eigen::MatrixXcd const& oracle,
		Eigen::MatrixXcd const& isometry,
		std::span<Eigen::Matrix2cd const> k_absorbed_controls) -> Eigen::MatrixXcd {
	auto const reflection = projector_reflection(isometry);
	auto result =
			Eigen::MatrixXcd::Identity(2 * oracle.rows(), 2 * oracle.rows()).eval();
	auto const append = [&](Eigen::MatrixXcd const& operation) {
		result = (operation * result).eval();
	};
	append(response_gate(k_absorbed_controls.front(), oracle.rows()));
	for (std::size_t index = 1U; index < k_absorbed_controls.size(); ++index) {
		append(open_controlled_source(oracle));
		append(open_controlled_source(reflection));
		append(response_gate(k_absorbed_controls[index], oracle.rows()));
	}
	return result;
}

[[nodiscard]] inline auto effective_block(Eigen::MatrixXcd const& full,
                                          Eigen::MatrixXcd const& isometry)
		-> Eigen::MatrixXcd {
	auto response_zero = Eigen::MatrixXcd{isometry.rows(), isometry.rows()};
	for (Eigen::Index row = 0; row < isometry.rows(); ++row) {
		for (Eigen::Index column = 0; column < isometry.rows(); ++column) {
			response_zero(row, column) = full(2 * row, 2 * column);
		}
	}
	return (isometry.adjoint() * response_zero * isometry).eval();
}

[[nodiscard]] inline auto chebyshev_transform(
		Eigen::MatrixXcd const& normalized_hermitian,
		std::span<complex_t const> coefficients) -> Eigen::MatrixXcd {
	auto const identity = Eigen::MatrixXcd::Identity(normalized_hermitian.rows(),
	                                                 normalized_hermitian.cols())
	                          .eval();
	auto result = (coefficients.front() * identity).eval();
	if (coefficients.size() == 1U) {
		return result.eval();
	}
	auto previous = identity.eval();
	auto current = normalized_hermitian.eval();
	result += coefficients[1] * current;
	for (std::size_t degree = 2U; degree < coefficients.size(); ++degree) {
		auto next = (2.0 * normalized_hermitian * current - previous).eval();
		result += coefficients[degree] * next;
		previous = std::move(current);
		current = std::move(next);
	}
	return result.eval();
}

[[nodiscard]] inline auto max_error(Eigen::MatrixXcd const& left,
                                    Eigen::MatrixXcd const& right) -> double {
	return (left - right).cwiseAbs().maxCoeff();
}

}  // namespace test::gqsvt_direct_reference

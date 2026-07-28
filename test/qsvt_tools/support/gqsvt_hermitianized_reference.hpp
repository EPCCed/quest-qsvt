#pragma once

#include "gqsvt_direct_reference.hpp"

#include <algorithm>
#include <complex>
#include <cstddef>
#include <Eigen/Core>
#include <Eigen/SVD>
#include <span>
#include <vector>

namespace test::gqsvt_hermitianized_reference {

namespace direct = test::gqsvt_direct_reference;
using complex_t = std::complex<double>;

[[nodiscard]] inline auto sector_gate(Eigen::MatrixXcd const& gate,
                                      bool sector_one) -> Eigen::MatrixXcd {
	auto const dimension = gate.rows();
	auto result = Eigen::MatrixXcd::Identity(2 * dimension, 2 * dimension).eval();
	auto const sector = Eigen::Index{sector_one ? 1 : 0};
	for (Eigen::Index row = 0; row < dimension; ++row) {
		for (Eigen::Index column = 0; column < dimension; ++column) {
			result(2 * row + sector, 2 * column + sector) = gate(row, column);
		}
	}
	return result;
}

[[nodiscard]] inline auto sector_x(Eigen::Index source_dimension)
		-> Eigen::MatrixXcd {
	auto result =
			Eigen::MatrixXcd::Zero(2 * source_dimension, 2 * source_dimension).eval();
	for (Eigen::Index source = 0; source < source_dimension; ++source) {
		result(2 * source + 1, 2 * source) = 1.0;
		result(2 * source, 2 * source + 1) = 1.0;
	}
	return result;
}

/** B16/B18, assembled directly as a dense test oracle. */
[[nodiscard]] inline auto barred_oracle(Eigen::MatrixXcd const& source)
		-> Eigen::MatrixXcd {
	return (sector_gate(source.adjoint(), true) * sector_gate(source, false) *
	        sector_x(source.rows()))
	    .eval();
}

/** B17/B19 in physical column-state execution order. */
[[nodiscard]] inline auto barred_walk(Eigen::MatrixXcd const& source,
                                      Eigen::MatrixXcd const& pi_left,
                                      Eigen::MatrixXcd const& pi_right)
		-> Eigen::MatrixXcd {
	auto const left = direct::projector_reflection(pi_left);
	auto const right = direct::projector_reflection(pi_right);
	return (sector_gate(right, true) * sector_gate(left, false) *
	        barred_oracle(source))
	    .eval();
}

[[nodiscard]] inline auto full_transform(
		Eigen::MatrixXcd const& source,
		Eigen::MatrixXcd const& pi_left,
		Eigen::MatrixXcd const& pi_right,
		std::span<Eigen::Matrix2cd const> k_absorbed_controls) -> Eigen::MatrixXcd {
	auto const walk = barred_walk(source, pi_left, pi_right);
	auto result =
			Eigen::MatrixXcd::Identity(2 * walk.rows(), 2 * walk.rows()).eval();
	auto const append = [&](Eigen::MatrixXcd const& operation) {
		result = (operation * result).eval();
	};
	append(direct::response_gate(k_absorbed_controls.back(), walk.rows()));
	for (auto index = k_absorbed_controls.size() - 1U; index-- > 0U;) {
		append(direct::open_controlled_source(walk));
		append(direct::response_gate(k_absorbed_controls[index], walk.rows()));
	}
	return result;
}

[[nodiscard]] inline auto j_left(Eigen::MatrixXcd const& pi_left)
		-> Eigen::MatrixXcd {
	auto result =
			Eigen::MatrixXcd::Zero(4 * pi_left.rows(), pi_left.cols()).eval();
	for (Eigen::Index row = 0; row < pi_left.rows(); ++row) {
		result.row(4 * row) = pi_left.row(row);
	}
	return result;
}

[[nodiscard]] inline auto j_right(Eigen::MatrixXcd const& pi_right)
		-> Eigen::MatrixXcd {
	auto result =
			Eigen::MatrixXcd::Zero(4 * pi_right.rows(), pi_right.cols()).eval();
	for (Eigen::Index row = 0; row < pi_right.rows(); ++row) {
		result.row(4 * row + 2) = pi_right.row(row);
	}
	return result;
}

[[nodiscard]] inline auto j_bar(Eigen::MatrixXcd const& pi_left,
                                Eigen::MatrixXcd const& pi_right)
		-> Eigen::MatrixXcd {
	auto result = Eigen::MatrixXcd::Zero(4 * pi_left.rows(),
	                                     pi_left.cols() + pi_right.cols())
	                  .eval();
	result.leftCols(pi_left.cols()) = j_left(pi_left);
	result.rightCols(pi_right.cols()) = j_right(pi_right);
	return result;
}

[[nodiscard]] inline auto extract(Eigen::MatrixXcd const& full,
                                  Eigen::MatrixXcd const& output,
                                  Eigen::MatrixXcd const& input)
		-> Eigen::MatrixXcd {
	return (output.adjoint() * full * input).eval();
}

[[nodiscard]] inline auto chebyshev_value(
		double x,
		std::span<complex_t const> coefficients,
		bool odd) -> complex_t {
	auto result = complex_t{};
	auto previous = 1.0;
	for (std::size_t degree = 0; degree < coefficients.size(); ++degree) {
		auto value = previous;
		if (degree == 1U)
			value = x;
		if (degree >= 2U) {
			auto before = 1.0;
			auto current = x;
			for (std::size_t index = 2U; index <= degree; ++index) {
				auto next = 2.0 * x * current - before;
				before = current;
				current = next;
			}
			value = current;
		}
		if ((degree % 2U == 1U) == odd)
			result += coefficients[degree] * value;
	}
	return result;
}

[[nodiscard]] inline auto odd_singular_transform(
		Eigen::MatrixXcd const& matrix,
		std::span<complex_t const> coefficients) -> Eigen::MatrixXcd {
	Eigen::JacobiSVD<Eigen::MatrixXcd> svd(
			matrix, Eigen::ComputeFullU | Eigen::ComputeFullV);
	auto values = Eigen::MatrixXcd::Zero(matrix.rows(), matrix.cols()).eval();
	for (Eigen::Index index = 0; index < svd.singularValues().size(); ++index) {
		values(index, index) =
				chebyshev_value(svd.singularValues()(index), coefficients, true);
	}
	return (svd.matrixU() * values * svd.matrixV().adjoint()).eval();
}

[[nodiscard]] inline auto even_right_singular_transform(
		Eigen::MatrixXcd const& matrix,
		std::span<complex_t const> coefficients) -> Eigen::MatrixXcd {
	Eigen::JacobiSVD<Eigen::MatrixXcd> svd(
			matrix, Eigen::ComputeFullU | Eigen::ComputeFullV);
	auto values = Eigen::MatrixXcd::Identity(matrix.cols(), matrix.cols()).eval();
	values *= chebyshev_value(0.0, coefficients, false);
	for (Eigen::Index index = 0; index < svd.singularValues().size(); ++index) {
		values(index, index) =
				chebyshev_value(svd.singularValues()(index), coefficients, false);
	}
	return (svd.matrixV() * values * svd.matrixV().adjoint()).eval();
}

[[nodiscard]] inline auto chebyshev_matrix_transform(
		Eigen::MatrixXcd const& matrix,
		std::span<complex_t const> coefficients) -> Eigen::MatrixXcd {
	auto const identity =
			Eigen::MatrixXcd::Identity(matrix.rows(), matrix.cols());
	auto result = (coefficients.front() * identity).eval();
	if (coefficients.size() == 1U)
		return result;
	auto previous = identity.eval();
	auto current = matrix.eval();
	result += coefficients[1] * current;
	for (std::size_t degree = 2U; degree < coefficients.size(); ++degree) {
		auto next = (2.0 * matrix * current - previous).eval();
		result += coefficients[degree] * next;
		previous = std::move(current);
		current = std::move(next);
	}
	return result.eval();
}

}  // namespace test::gqsvt_hermitianized_reference

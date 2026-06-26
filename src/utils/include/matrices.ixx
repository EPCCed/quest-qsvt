//
// Created by Erich Essmann on 11/02/2025.
//
module;
#include "config/eigen.hpp"

#include <bit>
#include <cstdint>
#include <Eigen/Eigen>
#include <type_traits>

export module utils.matrix;

export namespace utils::matrix {

/**
 * @brief Check if a matrix is Hermitian (within a numerical tolerance).
 *
 * For real matrices, "Hermitian" is the same as "symmetric".
 *
 * @tparam Derived An Eigen matrix type (real or complex).
 * @param M          The matrix to test.
 * @param tol        Numerical tolerance for element-wise comparison.
 * @return true if M is (approximately) Hermitian, false otherwise.
 */
template <typename Derived>
bool is_hermitian(Eigen::EigenBase<Derived> const& M,
                  typename Derived::RealScalar tol = 1e-12) {
	// Must be square
	if (M.rows() != M.cols()) {
		return false;
	}

	// Compute the difference between M and its adjoint (conjugate transpose).
	auto diff =
			(M.derived() - M.derived().adjoint()).template lpNorm<Eigen::Infinity>();

	// If the max absolute difference in the off-diagonal (and imaginary parts) is
	// small, we consider it Hermitian.
	return diff < tol;
}

/**
 * @brief Check if a matrix is Unitary (within a numerical tolerance).
 *
 * A matrix \f$U\f$ is unitary if \f$U * U^\dagger = I\f$ (to within numerical
 * tolerance). If U is real, then this is the same as orthogonal: \f$U * U^T =
 * I\f$.
 *
 * @tparam Derived An Eigen matrix type (real or complex).
 * @param U   The matrix to test.
 * @param tol Numerical tolerance for element-wise comparison.
 * @return true if U is (approximately) unitary, false otherwise.
 */
template <typename Derived>
bool is_unitary(Eigen::EigenBase<Derived> const& U,
                typename Derived::RealScalar tol = 1e-12) {
	using MatrixType = typename Derived::PlainObject;
	// Must be square
	if (U.rows() != U.cols()) {
		return false;
	}

	// Compute U * U^\dagger
	auto I_computed = U.derived() * U.derived().adjoint();
	// Compare with the identity
	auto I = MatrixType::Identity(U.rows(), U.cols());

	// We can compare norms:
	auto diff = (I_computed - I).template lpNorm<Eigen::Infinity>();
	return diff < tol;
}

/**
 * @brief Convert an Eigen expression (real or complex) into a complex-valued
 * expression.
 *
 * If the matrix is already complex<std::real_type>, return it as-is (no-op).
 * Otherwise, cast from real to std::complex<...>.
 *
 * This preserves fixed-size vs. dynamic dimensions, as well as
 * row-major vs. col-major, etc., because Eigen's .cast<>() does so.
 *
 * @tparam Derived An Eigen expression type (e.g. MatrixXd, MatrixXcd, etc.).
 * @param mat      The Eigen expression.
 * @return         An Eigen expression (possibly a cast) whose scalar type is
 * std::complex<RealScalar>.
 */
template <typename Derived>
auto to_complex(Eigen::EigenBase<Derived> const& mat) {
	using Scalar = typename Derived::Scalar;
	using RealScalar = typename Derived::RealScalar;
	using ComplexScalar = std::complex<RealScalar>;

	// If it's already std::complex<RealScalar>, just return the original
	// expression.
	if constexpr (std::is_same_v<Scalar, ComplexScalar>) {
		// Return as an expression. If you want a concrete Matrix, use .eval()
		// afterwards.
		return mat.derived();
	} else {
		// Cast from real -> complex
		return mat.derived().template cast<ComplexScalar>();
	}
}

/**
 * @brief Check if a number is a power of 2
 *
 * @param n The number to check
 * @return true if n is a power of 2, false otherwise
 */
template <std::integral T>
bool is_power_of_2(T n) {
	using unsigned_T = std::make_unsigned_t<T>;
	if (n <= 0) {
		return false;
	}
	return std::has_single_bit(static_cast<unsigned_T>(n));
}

}  // namespace utils::matrix
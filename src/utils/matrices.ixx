//
// Created by Erich Essmann on 11/02/2025.
//
module;
#include <Eigen/Eigen>

export module utils:matrices;
export namespace utils::matrix {

/**
 * @brief Check if a matrix is Hermitian (within a numerical tolerance).
 *
 * For real matrices, "Hermitian" is the same as "symmetric".
 *
 * @tparam MatrixType An Eigen matrix type (real or complex).
 * @param M          The matrix to test.
 * @param tol        Numerical tolerance for element-wise comparison.
 * @return true if M is (approximately) Hermitian, false otherwise.
 */
template <typename MatrixType>
bool is_hermitian(MatrixType const& M,
				 typename MatrixType::RealScalar tol = 1e-12) {
  // Must be square
  if (M.rows() != M.cols()) {
	return false;
  }

  // Compute the difference between M and its adjoint (conjugate transpose).
  auto diff = (M - M.adjoint()).template lpNorm<Eigen::Infinity>();

  // If the max absolute difference in the off-diagonal (and imaginary parts) is
  // small, we consider it Hermitian.
  return diff < tol;
}

/**
 * @brief Check if a matrix is Unitary (within a numerical tolerance).
 *
 * A matrix U is unitary if U * U^\dagger = I (to within numerical tolerance).
 * If U is real, then this is the same as orthogonal: U * U^T = I.
 *
 * @tparam MatrixType An Eigen matrix type (real or complex).
 * @param U   The matrix to test.
 * @param tol Numerical tolerance for element-wise comparison.
 * @return true if U is (approximately) unitary, false otherwise.
 */
template <typename MatrixType>
bool is_unitary(MatrixType const& U,
			   typename MatrixType::RealScalar tol = 1e-12) {
  // Must be square
  if (U.rows() != U.cols()) {
	return false;
  }

  // Compute U * U^\dagger
  auto I_computed = U * U.adjoint();
  // Compare with the identity
  auto I = MatrixType::Identity(U.rows(), U.cols());

  // We can compare norms:
  auto diff = (I_computed - I).template lpNorm<Eigen::Infinity>();
  return diff < tol;
}

}  // namespace utils::matrix
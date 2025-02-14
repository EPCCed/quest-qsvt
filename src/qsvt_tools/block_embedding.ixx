module;
#include <cmath>
#include <complex>
#include <Eigen/Eigen>
#include <optional>

export module qsvt_tools:embedding;
import utils;

/*******************************************************************************
 *                           Private API                                       *
 ******************************************************************************/

namespace qsvt_tools::block_embedding {

template <typename Derived>
auto spectral_norm(Eigen::MatrixBase<Derived> const& mat)
	-> std::optional<typename Eigen::MatrixBase<Derived>::RealScalar> {
  Eigen::BDCSVD<Eigen::MatrixBase<Derived>> svd(mat);
  auto const alpha = svd.singularValues()[0];
  if (alpha < 1e-12) {
	return {};
  }
  return alpha;
}

export namespace qsvt_tools::block_embedding {

auto matrix_sqrt(Eigen::Matrix4cd const& mat) -> std::optional<Eigen::Matrix4cd> {

  return {};
}


/**
 * A small struct to hold the results of the block-encoding:
 *  - U:    The (m+n) x (m+n) block-encoding matrix
 *  - PiL:  The (m+n) x m  isometry
 *  - PiR:  The (m+n) x n  isometry
 *  - alpha (largest singular value used to normalize)
 */
template <typename Derived>
struct BlockEncoding {
  Eigen::MatrixBase<Derived> U;
  Eigen::MatrixBase<Derived> PiL;
  Eigen::MatrixBase<Derived> PiR;
  typename Eigen::MatrixBase<Derived>::RealScalar alpha;
};

/**
 * create_block_encoding replicates the Mathematica module:
 *
 *   1. Compute alpha = largest singular value of A.
 *   2. Define A' = A / alpha.
 *   3. Construct PiL and PiR as tall isometries of dimensions (m+n) x m and
 * (m+n) x n.
 *   4. Form B = I - A' * A'^dagger (size m x m).
 *   5. Form C = I - A'^dagger * A' (size n x n).
 *   6. Diagonalize B and C to form sqrtB and sqrtC.
 *   7. Build the (m+n) x (m+n) block matrix:
 *
 *         U = [  A'            sqrtB ]
 *             [  sqrtC  - (A')^dagger ]
 *
 *  This version uses Eigen's SelfAdjointEigenSolver for B and C
 *  (which should be Hermitian if A is real or complex).
 *
 */

template <typename Derived>
auto create_block_encoding(Eigen::MatrixBase<Derived> const& A)
	-> std::optional<BlockEncoding<Derived>> {
  using MatrixType = Eigen::MatrixBase<Derived>;
  using Scalar = typename MatrixType::Scalar;
  using RealScalar = typename MatrixType::RealScalar;

  // Dimensions of A:
  auto const m = A.rows();
  auto const n = A.cols();

  // Step 1: Find the spectal norm of A
  auto alpha = RealScalar(0);
  if (auto spec_norm = spectral_norm(A)) {
	alpha = spec_norm.value();
  } else {
	// Matrix A is singular return early
	return {};
  }

  // Step 2: A' = A / alpha
  MatrixType Aprime = A / alpha;

  // We'll define (m+n) once, for convenience:
  auto const M = m + n;

  // Step 3: Construct PiL and PiR, both dimension (m+n) x m, (m+n) x n,
  // respectively.
  //         PiL = [I_{m}; 0_{n}] of shape (m+n) x m
  //         PiR = [I_{n}; 0_{m}] of shape (m+n) x n
  MatrixType PiL = MatrixType::Zero(M, m);
  PiL.block(0, 0, m, m) = MatrixType::Identity(m, m);

  MatrixType PiR = MatrixType::Zero(M, n);
  PiR.block(0, 0, n, n) = MatrixType::Identity(n, n);

  // Step 4: B = I_{m} - (A')(A')^\dagger
  auto AprimeDagger = Aprime.adjoint();  // shape n x m, if A is m x n
  auto B = MatrixType::Identity(m, m) - (Aprime * Aprime.adjoint());

  // Step 5: C = I_{n} - (A')^\dagger (A')
  auto C = MatrixType::Identity(n, n) - (Aprime.adjoint() * Aprime);

  // Steps 6: Diagonalize B and C to form sqrtB and sqrtC.
  //          B and C should be Hermitian (or symmetric if real).
  //          We use SelfAdjointEigenSolver.

  return {};
}

}  // namespace qsvt_tools::block_embedding

}  // namespace qsvt_tools::block_embedding
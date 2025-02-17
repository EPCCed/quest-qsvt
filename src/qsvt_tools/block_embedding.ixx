module;
#include <spdlog/spdlog.h>
#include <cmath>
#include <complex>
#include <Eigen/Eigen>
#include <optional>
#include <ranges>

export module qsvt_tools:embedding;
import utils;

namespace qsvt_tools::block_embedding {
/// If A != Dynamic and B != Dynamic, returns A+B; else returns Dynamic.
constexpr int sum_or_dynamic(int A, int B) {
  return (A != Eigen::Dynamic && B != Eigen::Dynamic) ? (A + B)
													  : Eigen::Dynamic;
}

/// Returns `ctDim` if it's != Dynamic, otherwise returns `rtDim`.
constexpr int compiletime_or_runtime(int ctDim, int rtDim) {
  return (ctDim == Eigen::Dynamic) ? rtDim : ctDim;
}

}  // namespace qsvt_tools::block_embedding

export namespace qsvt_tools::block_embedding {

template <typename Derived>
auto spectral_norm(Eigen::MatrixBase<Derived> const& mat, double tol = 1e-12)
	-> std::optional<typename Derived::RealScalar> {
  Eigen::BDCSVD<Derived> svd(mat);
  auto const alpha = svd.singularValues()[0];
  if (alpha < tol) {
	return {};
  }
  return alpha;
}

/**
 * @brief Compute the "matrix square root" of a Hermitian (or real symmetric)
 *        positive-semidefinite matrix.  If the matrix has eigenvalues
 *        < -tol, we return nullopt.  Otherwise, negative eigenvalues
 *        above -tol are clamped to zero, and the rest are sqrt'ed.
 *
 * @tparam Derived     An Eigen matrix type (e.g. MatrixXd or MatrixXcd).
 * @param mat          The input matrix (must be square and
 * Hermitian/symmetric).
 * @param tol          Numerical tolerance for deciding "too negative".
 * @return std::optional<MatrixType>
 *         - Has a value if the operation succeeds,
 *         - nullopt if the matrix is not decomposable or is not approx PSD.
 */
template <typename Derived>
auto matrix_sqrt(Eigen::EigenBase<Derived> const& mat, double tol = 1e-12)
	-> std::optional<typename Derived::PlainObject> {
  using MatrixType = typename Derived::PlainObject;

  // Must be hermitian
  if (!utils::matrix::is_hermitian(mat)) {
	return std::nullopt;
  }

  // 1) Eigen-decompose using SelfAdjointEigenSolver
  Eigen::SelfAdjointEigenSolver<MatrixType> es(mat);
  if (es.info() != Eigen::Success) {
	// Decomposition failed
	return std::nullopt;
  }

  // 2) Inspect the eigenvalues
  auto eigenVals = es.eigenvalues();  // length = M.rows()

  // If any eigenvalue is < -tol => definitely negative => not semidef
  if (std::ranges::any_of(eigenVals, [tol](auto x) { return x < -tol; })) {
	spdlog::error("Matrix is not PSD, square root is ill defined");
	return std::nullopt;
  }

  // Additionally, if |z| < tol, clamp to 0 to avoid sqrt of negative round-off.

  auto sqrtVal =
	  eigenVals.unaryExpr([tol](auto x) { return (std::abs(x) < tol) ? 0 : x; })
		  .cwiseSqrt();

  // 3) Reconstruct sqrt(M) = V * diag(sqrt(evals)) * V^dagger
  auto V = es.eigenvectors();  // orthonormal for SelfAdjointEigenSolver
  auto D = sqrtVal.asDiagonal();

  return V * D * V.adjoint();
}

/**
 * A struct to hold the results of the block-encoding:
 *  - U:    The (m+n) x (m+n) block-encoding matrix
 *  - PiL:  The (m+n) x m  isometry
 *  - PiR:  The (m+n) x n  isometry
 *  - alpha (largest singular value used to normalize)
 */
template <typename Derived>
struct BlockEncoding {
  using Scalar = typename Derived::Scalar;
  using RealScalar = typename Derived::RealScalar;

  static constexpr int M_ = Derived::RowsAtCompileTime;
  static constexpr int N_ = Derived::ColsAtCompileTime;
  static constexpr int MN_ = sum_or_dynamic(M_, N_);

  static constexpr int Options = Derived::Options;

  using UMatrix = Eigen::Matrix<Scalar, MN_, MN_, Options>;
  using PiLMatrix = Eigen::Matrix<Scalar, MN_, M_, Options>;
  using PiRMatrix = Eigen::Matrix<Scalar, MN_, N_, Options>;

  UMatrix U{};
  PiLMatrix PiL{};
  PiRMatrix PiR{};
  RealScalar alpha;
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
auto create_block_encoding(Eigen::EigenBase<Derived> const& A_in)
	-> std::optional<BlockEncoding<Derived>> {
  using InputMatrix = Derived;
  using Scalar = typename InputMatrix::Scalar;
  using RealScalar = typename Eigen::NumTraits<Scalar>::Real;
  constexpr int M_ = InputMatrix::RowsAtCompileTime;
  constexpr int N_ = InputMatrix::ColsAtCompileTime;
  constexpr int Options = InputMatrix::Options;
  using WorkingMatrix = typename Derived::PlainObject;

  WorkingMatrix A = A_in.derived();  // force evaluation into that shape

  // Dimensions of A:
  auto const m = A.rows();
  auto const n = A.cols();

  // Step 1: Find the spectal norm of A
  auto alphaOpt = spectral_norm(A);
  if (!alphaOpt) {
	spdlog::error("Matrix is effectively singular. Largest SVD < tol");
	return std::nullopt;
  }
  RealScalar alpha = *alphaOpt;

  // Step 2: A' = A / alpha
  WorkingMatrix Aprime = A / alpha;

  /// 3) B = I_m - A' * A'^dagger  => dimension m x m
  //    We need a matrix type that's (M_ x M_) if M_ != Dynamic
  using BMatrix = Eigen::Matrix<Scalar, M_, M_, Options>;
  BMatrix B;
  // If M_ is Dynamic, we need to .resize(m, m). If it's fixed, we leave it as
  // is.
  if constexpr (M_ == Eigen::Dynamic) {
	B.resize(m, m);
	B.setIdentity(m, m);  // sets an identity of shape m x m
	B -= Aprime * Aprime.adjoint();
  } else {
	B = BMatrix::Identity() - Aprime * Aprime.adjoint();
  }

  // 4) C = I_n - A'^dagger * A' => dimension n x n
  using CMatrix = Eigen::Matrix<Scalar, N_, N_, Options>;
  CMatrix C;
  if constexpr (N_ == Eigen::Dynamic) {
	C.resize(n, n);
	C.setIdentity(n, n);
	C -= Aprime.adjoint() * Aprime;
  } else {
	C = CMatrix::Identity() - Aprime.adjoint() * Aprime;
  }

  // 5) sqrt(B), sqrt(C)
  auto sqrtB_opt = matrix_sqrt(B);
  if (!sqrtB_opt) {
	spdlog::error("sqrt(B) failed (B is not PSD).");
	return std::nullopt;
  }
  auto const& sqrtB = *sqrtB_opt;

  auto sqrtC_opt = matrix_sqrt(C);
  if (!sqrtC_opt) {
	spdlog::error("sqrt(C) failed (C is not PSD).");
	return std::nullopt;
  }
  auto const& sqrtC = *sqrtC_opt;

  // 6) Build PiL, PiR, and U
  using ResultT = BlockEncoding<Derived>;

  // Let's define the runtime dimension for (m+n):
  auto const mnRun = m + n;
  // We'll build the result object
  ResultT result;

  // In case M_+N_ is Dynamic, we need to .resize(...) each:
  if constexpr (ResultT::MN_ == Eigen::Dynamic) {
	result.U.resize(mnRun, mnRun);
	result.PiL.resize(mnRun, m);
	result.PiR.resize(mnRun, n);
  } else {
	// If it's fixed-size, no resize necessary (but you must ensure m+n
	// matches M_+N_ at runtime!)
  }

  // Now set them to zero:
  result.U.setZero(mnRun, mnRun);
  result.PiL.setZero(mnRun, m);
  result.PiR.setZero(mnRun, n);

  // PiL = [ I_{m};  0_{n} ]
  // PiR = [ I_{n};  0_{m} ]
  // blocks:
  result.PiL.block(0, 0, m, m).setIdentity();
  result.PiR.block(0, 0, n, n).setIdentity();

  // Fill U in blocks:
  //  top-left  (m x n)
  result.U.block(0, 0, m, n) = Aprime;
  //  top-right (m x m)
  result.U.block(0, n, m, m) = sqrtB;
  //  bottom-left (n x n)
  result.U.block(m, 0, n, n) = sqrtC;
  //  bottom-right (n x m)
  result.U.block(m, n, n, m) = -Aprime.adjoint();

  result.alpha = alpha;
  return result;
}

}  // namespace qsvt_tools::block_embedding

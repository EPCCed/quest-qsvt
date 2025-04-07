#pragma once
#include "config/eigen.hpp"

#include <bit>
#include <cmath>
#include <complex>
#include <optional>
#include <Eigen/Eigen>
#include <spdlog/spdlog.h>

#include "base.hpp"
#include "matrices.hpp"

namespace qsvt_tools::encoding {

/**
 * @brief Pad a matrix to have dimensions that are powers of 2
 *
 * @tparam Derived Type of the input matrix
 * @param matrix The matrix to pad
 * @return A padded matrix with dimensions that are powers of 2
 */
template <typename Derived>
auto pad_matrix_to_power_of_2(const Eigen::MatrixBase<Derived>& matrix) {
	using InputMatrix = Derived;
	using Scalar = typename InputMatrix::Scalar;
	constexpr int M_ = InputMatrix::RowsAtCompileTime;
	constexpr int N_ = InputMatrix::ColsAtCompileTime;
	constexpr int Options = InputMatrix::Options;
	constexpr int M_padded = []() -> int  {
		if (M_ != Eigen::Dynamic) {
			return std::bit_ceil(static_cast<uint64_t>(M_));
		} else {
			return Eigen::Dynamic;
		}
	}();
	constexpr int N_padded = []() -> int  {
		if (N_ != Eigen::Dynamic) {
			return std::bit_ceil(static_cast<uint64_t>(N_));
		} else {
			return Eigen::Dynamic;
		}
	}();
	using Padded_Matrix = Eigen::Matrix<Scalar, M_padded, N_padded, Options>;

    // Get current dimensions
    Eigen::Index const current_rows = matrix.rows();
    Eigen::Index const current_cols = matrix.cols();

    // Calculate target dimensions (next power of 2)
    auto const target_rows = static_cast<Eigen::Index>(std::bit_ceil(static_cast<uint64_t>(current_rows)));
    auto const target_cols = static_cast<Eigen::Index>(std::bit_ceil(static_cast<uint64_t>(current_cols)));

    // Create padded matrix initialized to zero
    Padded_Matrix padded_matrix = Padded_Matrix::Zero(target_rows, target_cols);

    // Copy original matrix to top-left corner
    padded_matrix.topLeftCorner(current_rows, current_cols) = matrix;

    return padded_matrix;
}

/**
 * @brief Pad an isometry to match the padded matrix dimensions
 *
 * @tparam Derived Type of the input isometry
 * @param isometry The isometry to pad
 * @param target_rows Target number of rows (power of 2)
 * @param original_cols Original number of columns
 * @return A padded isometry
 */
template <typename Derived>
auto pad_isometry_to_power_of_2(
    const Eigen::MatrixBase<Derived>& isometry,
    Eigen::Index target_rows,
    Eigen::Index original_cols) {
	using InputMatrix = Derived;
	using Scalar = typename InputMatrix::Scalar;
	constexpr int M_ = InputMatrix::RowsAtCompileTime;
	constexpr int N_ = InputMatrix::ColsAtCompileTime;
	constexpr int Options = InputMatrix::Options;
	constexpr int M_padded = []() -> int  {
		if (M_ != Eigen::Dynamic) {
			return std::bit_ceil(static_cast<uint64_t>(M_));
		} else {
			return Eigen::Dynamic;
		}
	}();
	constexpr int N_padded = []() -> int  {
		if (N_ != Eigen::Dynamic) {
			return std::bit_ceil(static_cast<uint64_t>(N_));
		} else {
			return Eigen::Dynamic;
		}
	}();
	using Padded_Matrix = Eigen::Matrix<Scalar, M_padded, N_padded, Options>;

    // Get current dimensions
    Eigen::Index current_rows = isometry.rows();
    Eigen::Index current_cols = isometry.cols();

    // Calculate target dimensions for columns (next power of 2)
    auto const target_cols = static_cast<Eigen::Index>(std::bit_ceil(static_cast<uint64_t>(original_cols)));

    // Create padded isometry initialized to zero
    Padded_Matrix padded_isometry = Padded_Matrix::Zero(target_rows, target_cols);

    // Copy original isometry to top-left corner
    padded_isometry.topLeftCorner(current_rows, current_cols) = isometry;

    return padded_isometry;
}

template <typename Derived>
auto spectral_norm(Eigen::MatrixBase<Derived> const& mat, double tol = 1e-12)
	-> std::optional<typename Derived::RealScalar> {
  using MatrixType = typename Derived::PlainObject;
  using RealScalar = typename MatrixType::RealScalar;

  Eigen::BDCSVD<MatrixType> svd(mat.derived());
  RealScalar const alpha = svd.singularValues()[0];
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
  // If any eigenvalue is < -tol => definitely negative => not semidef
  if (std::ranges::any_of(es.eigenvalues(), [tol](auto x) { return x < -tol; })) {
	spdlog::error("Matrix is not PSD, square root is ill defined");
	return std::nullopt;
  }

  // Additionally, if |z| < tol, clamp to 0 to avoid sqrt of negative round-off.

  auto sqrtVal =
	  es.eigenvalues().unaryExpr([tol](auto x) { return (std::abs(x) < tol) ? 0 : x; })
		  .cwiseSqrt();

  // 3) Reconstruct sqrt(M) = V * diag(sqrt(evals)) * V^dagger
  return (es.eigenvectors() * sqrtVal.asDiagonal() *
		  es.eigenvectors().adjoint())
	  .eval();
}

/**
 * A struct to hold the results of the block-encoding:
 *  - U:    The (m+n) x (m+n) block-encoding matrix
 *  - PiL:  The (m+n) x m  isometry
 *  - PiR:  The (m+n) x n  isometry
 *  - alpha (largest singular value used to normalize)
 */
template <StoredMatrix Derived>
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

namespace detail {
    // Helper function to compute padded dimension at compile time
    static constexpr int get_padded_compile_time_dim(int dim) {
        if (dim == Eigen::Dynamic) {
            return Eigen::Dynamic;
        } else if (dim <= 0) {
            // Handle non-positive dimensions if necessary, maybe return Dynamic or 0?
            // Eigen typically uses Dynamic for invalid compile-time sizes.
             return Eigen::Dynamic; // Or throw static_assert? Returning Dynamic seems safer.
        } else {
            // std::bit_ceil is constexpr since C++20
            return static_cast<int>(std::bit_ceil(static_cast<std::uint64_t>(dim)));
        }
    }
} // namespace detail

/**
 * @brief Metafunction to compute the return type of create_block_encoding.
 *
 * Given an input Eigen matrix type `InputMatrix`, this struct computes the
 * resulting type std::optional<BlockEncoding<PaddedMatrixType>>.
 *
 * @tparam InputMatrix The type of the matrix passed *into* create_block_encoding.
 * Must satisfy Eigen matrix concepts (have Scalar, RowsAtCompileTime etc.)
 */
template <typename InputMatrix>
// You could add a concept here to ensure InputMatrix is an Eigen type
// requires std::derived_from<InputMatrix, Eigen::EigenBase<InputMatrix>> // Requires C++20
struct CreateBlockEncodingReturnType {
private:
    // 1. Extract properties from the input matrix type
    using Scalar_ = typename InputMatrix::Scalar;
    static constexpr int M_in_ = InputMatrix::RowsAtCompileTime;
    static constexpr int N_in_ = InputMatrix::ColsAtCompileTime;
    static constexpr int Options_ = InputMatrix::Options;

    // 2. Calculate the compile-time padded dimensions
    static constexpr int M_padded_ = detail::get_padded_compile_time_dim(M_in_);
    static constexpr int N_padded_ = detail::get_padded_compile_time_dim(N_in_);

    // 3. Define the type of the Padded_Matrix used within create_block_encoding
    using Padded_Matrix_ = Eigen::Matrix<Scalar_, M_padded_, N_padded_, Options_>;

    // 4. Define the specific BlockEncoding instantiation based on Padded_Matrix_
    using BlockEncodingResult_ = BlockEncoding<Padded_Matrix_>;

public:
    /**
     * @brief The computed return type of create_block_encoding<InputMatrix>(...).
     *
     * This will be std::optional<BlockEncoding<Padded_Matrix_Type>>.
     */
    using type = std::optional<BlockEncodingResult_>;

    // Optional: expose intermediate types if useful
    using PaddedMatrixType = Padded_Matrix_;
    using BlockEncodingType = BlockEncodingResult_;
};

/**
 * @brief Alias template for convenience to get the return type directly.
 *
 * @tparam InputMatrix The type of the matrix passed *into* create_block_encoding.
 */
template <typename InputMatrix>
using create_block_encoding_return_t = typename CreateBlockEncodingReturnType<InputMatrix>::type;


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
auto create_block_encoding(Eigen::EigenBase<Derived> const& A_in) -> create_block_encoding_return_t<Derived> {

	using InputMatrix = Derived;
	using Scalar = typename InputMatrix::Scalar;
	using RealScalar = typename InputMatrix::RealScalar;
	constexpr int M_ = InputMatrix::RowsAtCompileTime;
	constexpr int N_ = InputMatrix::ColsAtCompileTime;
	constexpr int Options = InputMatrix::Options;
	constexpr int M_padded = []() -> int  {
		if (M_ != Eigen::Dynamic) {
			return std::bit_ceil(static_cast<uint64_t>(M_));
		} else {
			return Eigen::Dynamic;
		}
	}();
	constexpr int N_padded = []() -> int  {
		if (N_ != Eigen::Dynamic) {
			return std::bit_ceil(static_cast<uint64_t>(N_));
		} else {
			return Eigen::Dynamic;
		}
	}();
	using Padded_Matrix = Eigen::Matrix<Scalar, M_padded, N_padded, Options>;
  using WorkingMatrix = typename Derived::PlainObject;

  // Force evaluation into a matrix of that shape
  WorkingMatrix A_orig = A_in.derived();

  // Dimensions of A:
  auto const original_m = A_orig.rows();
  auto const original_n = A_orig.cols();

  // Check if dimensions are powers of 2, pad if not
  bool requires_padding = !utils::matrix::is_power_of_2(original_m) ||
                          !utils::matrix::is_power_of_2(original_n);

	Padded_Matrix A;
  if (requires_padding) {
    spdlog::info("Matrix dimensions ({} x {}) are not powers of 2, applying padding",
                original_m, original_n);

    // Pad the matrix to power of 2 dimensions
    A = pad_matrix_to_power_of_2(A_orig);
  } else {
  	auto const m_padded = static_cast<Eigen::Index>(std::bit_ceil(static_cast<uint64_t>(original_m)));
  	auto const n_padded = static_cast<Eigen::Index>(std::bit_ceil(static_cast<uint64_t>(original_m)));

  	A = Padded_Matrix::Zero(m_padded, n_padded);

  	// Copy original matrix to top-left corner
  	A.topLeftCorner(original_m, original_n) = A_orig;
  }

  // Get the new dimensions after potential padding
  auto const m = A.rows();
  auto const n = A.cols();

  spdlog::debug("Creating block encoding for {}x{} matrix", m, n);

  // Step 1: Find the spectral norm of A
  auto alphaOpt = spectral_norm(A);
  if (!alphaOpt) {
	spdlog::error("Matrix is effectively singular. Largest SVD < tol");
	return std::nullopt;
  }
  RealScalar alpha = *alphaOpt;

  // Step 2: A' = A / alpha
  Padded_Matrix Aprime = A / alpha;

  /// 3) B = I_m - A' * A'^dagger  => dimension m x m
  //    We need a matrix type that's (M_ x M_) if M_ != Dynamic
  using BMatrix = Eigen::Matrix<Scalar, M_padded, M_padded, Options>;
  BMatrix B = BMatrix::Identity(m, m) - Aprime * Aprime.adjoint();

  // 4) C = I_n - A'^dagger * A' => dimension n x n
  using CMatrix = Eigen::Matrix<Scalar, N_padded, N_padded, Options>;
  CMatrix C = CMatrix::Identity(n, n) - Aprime.adjoint() * Aprime;

  // 5) sqrt(B), sqrt(C)
  auto sqrtB_opt = matrix_sqrt(B);
  if (!sqrtB_opt) {
	spdlog::error("sqrt(B) failed (B is not PSD).");
	return std::nullopt;
  }
  BMatrix const sqrtB = sqrtB_opt.value();

  auto sqrtC_opt = matrix_sqrt(C);
  if (!sqrtC_opt) {
	spdlog::error("sqrt(C) failed (C is not PSD).");
	return std::nullopt;
  }
  CMatrix const sqrtC = sqrtC_opt.value();

  // 6) Build PiL, PiR, and U
  using encoding_t = BlockEncoding<Padded_Matrix>;
  using u_matrix_t = typename encoding_t::UMatrix;
  using pi_l_t = typename encoding_t::PiLMatrix;
  using pi_r_t = typename encoding_t::PiRMatrix;

  // Let's define the runtime dimension for (m+n):
  auto const mnRun = m + n;
  // We'll build the result object
  encoding_t result;

  // Now set them to zero:
  result.U = u_matrix_t::Zero(mnRun, mnRun);

  // For PiL and PiR, we need to account for the original dimensions if padding was applied
  if (requires_padding) {
    // Create isometries with the padded dimensions
    pi_l_t original_PiL = pi_l_t::Zero(mnRun, original_m);
    pi_r_t original_PiR = pi_r_t::Zero(mnRun, original_n);

    // Set identity blocks for the original dimensions
    original_PiL.block(0, 0, original_m, original_m) = BMatrix::Identity(original_m, original_m);
    original_PiR.block(0, 0, original_n, original_n) = CMatrix::Identity(original_n, original_n);

    // Pad the isometries to match the padded matrix dimensions
    result.PiL = pad_isometry_to_power_of_2(original_PiL, mnRun, original_m);
    result.PiR = pad_isometry_to_power_of_2(original_PiR, mnRun, original_n);
  } else {
    // No padding needed, use standard isometries
    result.PiL = pi_l_t::Zero(mnRun, m);
    result.PiR = pi_r_t::Zero(mnRun, n);

    // PiL = [ I_{m};  0_{n} ]
    // PiR = [ I_{n};  0_{m} ]
    // blocks:
    result.PiL.block(0, 0, m, m) = BMatrix::Identity(m, m);
    result.PiR.block(0, 0, n, n) = CMatrix::Identity(n, n);
  }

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

  if (requires_padding) {
    spdlog::info("Created block encoding for padded {}x{} matrix (original: {}x{})",
                 m, n, original_m, original_n);
  }

  return result;
}

}  // namespace qsvt_tools::encoding

//
// Block-encoding construction and helpers for QSVT.
//
#pragma once
#include "config/eigen.hpp"

#include <bit>
#include <cmath>
#include <complex>
#include <Eigen/Dense>
#include <optional>
#include <range/v3/algorithm/any_of.hpp>
#include <range/v3/core.hpp>

#include "base.hpp"
#include "matrices.hpp"

namespace qsvt_tools::block_encoding {

constexpr auto next_power_of_two_or_dynamic(auto dim) {
	return (dim == Eigen::Dynamic || dim <= 0)
	           ? Eigen::Dynamic
	           : static_cast<int>(std::bit_ceil(static_cast<std::uint64_t>(dim)));
}

/**
 * @file encoding/block_encoding.hpp
 * @brief Utilities to construct block-encodings and related matrix ops.
 *
 * Provides:
 * - Power-of-two padding helpers for matrices and isometries.
 * - Numerically robust spectral norm estimation and PSD matrix square root.
 * - `BlockEncoding` result type and `create_block_encoding` to assemble the
 *   canonical block unitary from an input matrix A and lift it into a
 *   power-of-two ambient space when needed.
 *
 * The block-encoding realised is
 * \f[
 *	U = \begin{bmatrix}
 *			\frac{A}{\alpha} & \sqrt{\text{I} - \frac{1}{\alpha^2}A A^{\dagger}} \\
 *			\sqrt{\text{I} - \frac{1}{\alpha^2}A^{\dagger} A} &
 * -\frac{A^{\dagger}}{\alpha}
 *		\end{bmatrix},
 * \f]
 *
 * where \f$\alpha\f$ is the spectral norm of A, except zero/effectively-zero
 * matrices are encoded with \f$\alpha=1\f$ to keep the block encoding
 * well-defined.
 * Padding to nearest powers of two is applied to dimensions when needed for
 * quantum register compatibility, and the resulting canonical
 * \f$(m+n)\times(m+n)\f$ unitary is identity-extended to the next
 * power-of-two ambient size when \f$m+n\f$ is not itself a power of two.
 */

/**
 * @brief Pad a matrix to the next powers of two in rows and columns.
 *
 * Copies the input into the top-left block of a zero-initialised matrix with
 * dimensions padded up to the next power of two for each axis.
 *
 * @tparam Derived  Eigen matrix base type.
 * @param matrix    Matrix to pad.
 * @return Zero-padded matrix of size \f$(2^{\left\lceil \log_{2}{m}
 * \right\rceil} ) \times (2^{\left\lceil \log_{2}{n} \right\rceil})\f$.
 */
template <typename Derived>
auto pad_matrix_to_power_of_2(Eigen::MatrixBase<Derived> const& matrix) {
	using InputMatrix = Derived;
	using Scalar = typename InputMatrix::Scalar;
	constexpr int M_ = InputMatrix::RowsAtCompileTime;
	constexpr int N_ = InputMatrix::ColsAtCompileTime;
	constexpr int Options = InputMatrix::Options;
	constexpr int M_padded = []() -> int {
		if (M_ != Eigen::Dynamic) {
			return static_cast<int>(std::bit_ceil(static_cast<std::uint32_t>(M_)));
		} else {
			return Eigen::Dynamic;
		}
	}();
	constexpr int N_padded = []() -> int {
		if (N_ != Eigen::Dynamic) {
			return static_cast<int>(std::bit_ceil(static_cast<std::uint32_t>(N_)));
		} else {
			return Eigen::Dynamic;
		}
	}();
	using Padded_Matrix = Eigen::Matrix<Scalar, M_padded, N_padded, Options>;

	// Get current dimensions
	Eigen::Index const current_rows = matrix.rows();
	Eigen::Index const current_cols = matrix.cols();

	// Calculate target dimensions (next power of 2)
	auto const target_rows = static_cast<Eigen::Index>(
			std::bit_ceil(static_cast<uint64_t>(current_rows)));
	auto const target_cols = static_cast<Eigen::Index>(
			std::bit_ceil(static_cast<uint64_t>(current_cols)));

	// Create padded matrix initialized to zero
	Padded_Matrix padded_matrix = Padded_Matrix::Zero(target_rows, target_cols);

	// Copy original matrix to top-left corner
	padded_matrix.topLeftCorner(current_rows, current_cols) = matrix;

	return padded_matrix;
}

/**
 * @brief Pad an isometry to target rows and next power-of-two columns.
 *
 * Writes the given isometry into the top-left of a zero matrix with
 * `target_rows` rows and `next_pow2(original_cols)` columns.
 *
 * @tparam Derived       Eigen matrix base type.
 * @param isometry       Isometry to pad (tall or square).
 * @param target_rows    Target row count (power of two).
 * @param original_cols  Original column count to be rounded up.
 * @return Zero-padded isometry of shape `target_rows ×
 * next_pow2(original_cols)`.
 */
template <typename Derived>
auto pad_isometry_to_power_of_2(Eigen::MatrixBase<Derived> const& isometry,
                                Eigen::Index target_rows,
                                Eigen::Index original_cols) {
	using InputMatrix = Derived;
	using Scalar = typename InputMatrix::Scalar;
	constexpr int M_ = InputMatrix::RowsAtCompileTime;
	constexpr int N_ = InputMatrix::ColsAtCompileTime;
	constexpr int Options = InputMatrix::Options;
	constexpr int M_padded = []() -> int {
		if (M_ != Eigen::Dynamic) {
			return std::bit_ceil(static_cast<uint64_t>(M_));
		} else {
			return Eigen::Dynamic;
		}
	}();
	constexpr int N_padded = []() -> int {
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
	auto const target_cols = static_cast<Eigen::Index>(
			std::bit_ceil(static_cast<uint64_t>(original_cols)));

	// Create padded isometry initialized to zero
	Padded_Matrix padded_isometry = Padded_Matrix::Zero(target_rows, target_cols);

	// Copy original isometry to top-left corner
	padded_isometry.topLeftCorner(current_rows, current_cols) = isometry;

	return padded_isometry;
}

/**
 * @brief Estimate spectral norm \f$\left\|A\right\|_{2}\f$ via largest singular
 * value.
 *
 * Uses BDCSVD to compute \f$\sigma_{\text{max}}\f$. Returns nullopt for an
 * empty or non-finite matrix, an invalid tolerance, decomposition failure, or
 * \f$\sigma_{\text{max}} < tol\f$.
 *
 * @tparam Derived Eigen matrix base type.
 * @param mat     Input matrix.
 * @param tol     Threshold under which the matrix is considered singular.
 * @return Optional real value of \f$\sigma_{\text{max}}\f$, or nullopt when
 * validation or decomposition fails or the result is below `tol`.
 */
template <typename Derived>
auto spectral_norm(Eigen::MatrixBase<Derived> const& mat, double tol = 1e-12)
		-> std::optional<typename Derived::RealScalar> {
	using MatrixType = typename Derived::PlainObject;
	using RealScalar = typename MatrixType::RealScalar;

	if (mat.rows() <= 0 || mat.cols() <= 0 || !std::isfinite(tol) || tol < 0.0 ||
	    !mat.array().isFinite().all()) {
		return std::nullopt;
	}
	Eigen::BDCSVD<MatrixType> svd(mat.derived());
	if (svd.info() != Eigen::Success || svd.singularValues().size() == 0) {
		return std::nullopt;
	}
	RealScalar const alpha = svd.singularValues().maxCoeff();
	if (!std::isfinite(alpha) || alpha < tol) {
		return std::nullopt;
	}
	return alpha;
}

/**
 * @brief Compute the "matrix square root" of a Hermitian (or real symmetric)
 *        positive-semidefinite matrix.  If the matrix has eigenvalues
 *        < -tol, we return nullopt.  Otherwise, negative eigenvalues
 *        at or above -tol are clamped to zero; positive eigenvalues are
 *        preserved when taking their square roots.
 *
 * @tparam Derived     An Eigen matrix type (e.g. MatrixXd or MatrixXcd).
 * @param mat          The input matrix (must be square and
 * Hermitian/symmetric).
 * @param tol          Finite nonnegative tolerance for deciding "too negative".
 * @return std::optional<MatrixType>
 *         - Has a value if the operation succeeds,
 *         - nullopt for an invalid tolerance, decomposition failure, or a
 *           matrix that is not approximately PSD.
 */
template <typename Derived>
auto matrix_sqrt(Eigen::EigenBase<Derived> const& mat, double tol = 1e-12)
		-> std::optional<typename Derived::PlainObject> {
	using MatrixType = typename Derived::PlainObject;
	using RealScalar = typename MatrixType::RealScalar;

	if (!std::isfinite(tol) || tol < 0.0) {
		return std::nullopt;
	}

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
	if (ranges::any_of(es.eigenvalues(), [tol](auto x) { return x < -tol; })) {
		return std::nullopt;
	}

	// Clip only admitted negative roundoff, including the -tol endpoint.
	auto const sqrt_values =
			es.eigenvalues().cwiseMax(RealScalar{0}).cwiseSqrt().eval();

	// 3) Reconstruct sqrt(M) = V * diag(sqrt(evals)) * V^dagger
	return (es.eigenvectors() * sqrt_values.asDiagonal() *
	        es.eigenvectors().adjoint())
	    .eval();
}

/**
 * @brief Result of the block-encoding construction.
 *
 * - U:   ambient power-of-two unitary containing the canonical
 *   \f$(m+n)\times(m+n)\f$ block encoding in its top-left corner.
 * - PiL: ambient-dimension-by-\f$m\f$ left isometry selecting the top
 *   \f$m\f$ components.
 * - PiR: ambient-dimension-by-\f$n\f$ right isometry selecting the top
 *   \f$n\f$ components.
 * - alpha: Normalisation factor \f$\alpha = \left\|A\right\|_{2}\f$.
 */
template <stored_matrix Derived>
struct BlockEncoding {
	using Scalar = typename Derived::Scalar;
	using RealScalar = typename Derived::RealScalar;

	static constexpr int M_ = Derived::RowsAtCompileTime;
	static constexpr int N_ = Derived::ColsAtCompileTime;
	static constexpr int MN_ =
			next_power_of_two_or_dynamic(sum_or_dynamic(M_, N_));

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
/**
 * @brief Compute next power-of-two dimension at compile time when possible.
 */
static consteval int get_padded_compile_time_dim(int dim) {
	if (dim == Eigen::Dynamic) {
		return Eigen::Dynamic;
	} else if (dim <= 0) {
		return Eigen::Dynamic;
	} else {
		return static_cast<int>(std::bit_ceil(static_cast<std::uint64_t>(dim)));
	}
}
}  // namespace detail

/**
 * @brief Metafunction to compute the return type of create_block_encoding.
 *
 * Given an input Eigen matrix type `InputMatrix`, this struct computes the
 * resulting type std::optional<BlockEncoding<PaddedMatrixType>>.
 *
 * @tparam InputMatrix  Eigen matrix-like type (with Scalar and fixed dims).
 */
template <typename InputMatrix>
// You could add a concept here to ensure InputMatrix is an Eigen type
// requires std::derived_from<InputMatrix, Eigen::EigenBase<InputMatrix>> //
// Requires C++20
struct BlockEncodingReturnTraits {
 private:
	using Scalar_ = typename InputMatrix::Scalar;
	static constexpr int M_in_ = InputMatrix::RowsAtCompileTime;
	static constexpr int N_in_ = InputMatrix::ColsAtCompileTime;
	static constexpr int Options_ = InputMatrix::Options;

	static constexpr int M_padded_ = detail::get_padded_compile_time_dim(M_in_);
	static constexpr int N_padded_ = detail::get_padded_compile_time_dim(N_in_);

	using Padded_Matrix_ = Eigen::Matrix<Scalar_, M_padded_, N_padded_, Options_>;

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
 * @brief Convenience alias for the create_block_encoding return type.
 */
template <typename InputMatrix>
using block_encoding_return_t =
		typename BlockEncodingReturnTraits<InputMatrix>::type;

/**
 * @brief Build a canonical block-encoding U for a matrix A.
 *
 * Steps:
 * - Compute \f$\alpha = \left\|A\right\|_{2}\f$ via SVD and form \f$A' =
 * \frac{A}{\alpha}\f$; zero/effectively-zero matrices use \f$\alpha=1\f$.
 * - \f$B = \text{I}_m − A^{\prime} A^{\prime\dagger}, C = \text{I}_n −
 * A^{\prime\dagger} A^{\prime}\f$ (Hermitian, PSD) and take principal square
 * roots \f$\sqrt{B}\f$, \f$\sqrt{C}\f$ using the same singular values and
 * left/right singular vectors from the normalization SVD.
 * - Assemble
 *  \f[
 *  U = \begin{bmatrix}
 *			A^{\prime} & \sqrt{B} \\
 *			\sqrt{C} & -A^{\prime\dagger}
 *		\end{bmatrix}.
 *  \f]
 * - If \f$m+n\f$ is not a power of two, place that canonical block unitary in
 *   the top-left corner of a larger identity matrix of size
 *   \f$2^{\lceil \log_2(m+n)\rceil}\f$.
 *
 * If m or n are not powers of two, A is zero‑padded in the top-left to the
 * next powers of two before the construction (return types reflect padded
 * compile‑time dimensions when available).
 *
 * @tparam Derived  Eigen matrix base type of A.
 * @param A_in      Input matrix A (real or complex).
 * @return Optional BlockEncoding with U, PiL, PiR and \f$\alpha\f$; nullopt on
 * invalid matrix data, decomposition failure, or invalid normalization.
 */
template <typename Derived>
auto create_block_encoding(Eigen::EigenBase<Derived> const& A_in)
		-> block_encoding_return_t<Derived> {
	using InputMatrix = Derived;
	using Scalar = typename InputMatrix::Scalar;
	using RealScalar = typename InputMatrix::RealScalar;
	constexpr int Options = InputMatrix::Options;

	using encoding_t =
			typename BlockEncodingReturnTraits<InputMatrix>::BlockEncodingType;
	using Padded_Matrix =
			typename BlockEncodingReturnTraits<InputMatrix>::PaddedMatrixType;
	constexpr int M_padded = Padded_Matrix::RowsAtCompileTime;
	constexpr int N_padded = Padded_Matrix::ColsAtCompileTime;
	using WorkingMatrix = typename InputMatrix::PlainObject;

	// Force evaluation into a matrix of that shape
	WorkingMatrix A_orig = A_in;

	// Dimensions of A:
	auto const original_m = A_orig.rows();
	auto const original_n = A_orig.cols();

	// Check if dimensions are powers of 2, pad if not
	bool requires_padding = !utils::matrix::is_power_of_2(original_m) ||
	                        !utils::matrix::is_power_of_2(original_n);

	Padded_Matrix A;
	if (requires_padding) {
		// Pad the matrix to power of 2 dimensions
		A = pad_matrix_to_power_of_2(A_orig);
	} else {
		A = Padded_Matrix::Zero(original_m, original_n);

		// Copy original matrix to top-left corner
		A.topLeftCorner(original_m, original_n) = A_orig;
	}

	// Get the new dimensions after potential padding
	auto const m = A.rows();
	auto const n = A.cols();

	constexpr RealScalar norm_tolerance = RealScalar{1e-12};
	if (A.size() == 0 || !A.allFinite()) {
		return std::nullopt;
	}
	Eigen::BDCSVD<Padded_Matrix> svd(A,
	                                 Eigen::ComputeFullU | Eigen::ComputeFullV);
	if (svd.info() != Eigen::Success || svd.singularValues().size() == 0) {
		return std::nullopt;
	}
	RealScalar alpha = svd.singularValues().maxCoeff();
	if (!std::isfinite(alpha)) {
		return std::nullopt;
	}
	if (alpha < norm_tolerance) {
		if (A.cwiseAbs().maxCoeff() > norm_tolerance) {
			return std::nullopt;
		}
		alpha = RealScalar{1};
	}

	Padded_Matrix Aprime = A / alpha;

	// Both complements must intertwine with Aprime. Independent eigensolves
	// of I-AA* and I-A*A amplify inconsistent endpoint roundoff through sqrt.
	// The shared singular values give matching roots and exact zero at
	// sigma=alpha.
	auto const complements =
			svd.singularValues()
					.unaryExpr([alpha](RealScalar sigma) {
						return std::sqrt(((alpha - sigma) / alpha) *
						                 (RealScalar{1} + sigma / alpha));
					})
					.eval();
	auto left_complements =
			Eigen::Matrix<RealScalar, M_padded, 1>::Ones(m).eval();
	auto right_complements =
			Eigen::Matrix<RealScalar, N_padded, 1>::Ones(n).eval();
	left_complements.head(complements.size()) = complements;
	right_complements.head(complements.size()) = complements;

	using BMatrix = Eigen::Matrix<Scalar, M_padded, M_padded, Options>;
	BMatrix const sqrtB =
			svd.matrixU() * left_complements.asDiagonal() * svd.matrixU().adjoint();
	using CMatrix = Eigen::Matrix<Scalar, N_padded, N_padded, Options>;
	CMatrix const sqrtC =
			svd.matrixV() * right_complements.asDiagonal() * svd.matrixV().adjoint();

	using u_matrix_t = typename encoding_t::UMatrix;
	using pi_l_t = typename encoding_t::PiLMatrix;
	using pi_r_t = typename encoding_t::PiRMatrix;

	auto const canonical_dim = m + n;
	auto const ambient_dim = static_cast<Eigen::Index>(
			std::bit_ceil(static_cast<std::uint64_t>(canonical_dim)));
	encoding_t result;

	result.U = u_matrix_t::Identity(ambient_dim, ambient_dim);

	result.PiL = pi_l_t::Zero(ambient_dim, m);
	result.PiR = pi_r_t::Zero(ambient_dim, n);

	// PiL = [ I_{m};  0_{n} ]
	// PiR = [ I_{n};  0_{m} ]
	// blocks:
	result.PiL.block(0, 0, m, m) = BMatrix::Identity(m, m);
	result.PiR.block(0, 0, n, n) = CMatrix::Identity(n, n);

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

/** @cond INTERNAL */
#ifndef QUEST_QSVT_DEFINING_BLOCK_ENCODING
extern template auto spectral_norm<Eigen::MatrixXd>(
		Eigen::MatrixBase<Eigen::MatrixXd> const&, double) -> std::optional<double>;
extern template auto spectral_norm<Eigen::MatrixXcd>(
		Eigen::MatrixBase<Eigen::MatrixXcd> const&, double) -> std::optional<double>;

extern template auto matrix_sqrt<Eigen::MatrixXd>(
		Eigen::EigenBase<Eigen::MatrixXd> const&, double)
		-> std::optional<Eigen::MatrixXd>;
extern template auto matrix_sqrt<Eigen::MatrixXcd>(
		Eigen::EigenBase<Eigen::MatrixXcd> const&, double)
		-> std::optional<Eigen::MatrixXcd>;

extern template auto create_block_encoding<Eigen::MatrixXd>(
		Eigen::EigenBase<Eigen::MatrixXd> const&)
		-> block_encoding_return_t<Eigen::MatrixXd>;
extern template auto create_block_encoding<Eigen::MatrixXcd>(
		Eigen::EigenBase<Eigen::MatrixXcd> const&)
		-> block_encoding_return_t<Eigen::MatrixXcd>;
#endif
/** @endcond */

}  // namespace qsvt_tools::block_encoding

#pragma once
#include "config/eigen.hpp"

#include <Eigen/Eigen>
#include <spdlog/spdlog.h>

#include "base.hpp"
#include "encoding.hpp"

/**
 * @brief Namespace for Hermitianisation operations in Quantum Singular Value Transformation
 * 
 * This namespace contains utilities for converting non-Hermitian matrices and
 * operators into Hermitian ones, which is often necessary for quantum algorithms
 * that require Hermitian input matrices.
 */
namespace qsvt_tools::hermitianise {

/**
 * @brief Struct representing a Hermitianized block encoding of a matrix
 * 
 * This structure holds the components of a Hermitianized block encoding:
 *   - Ubar:  2(M+N) x 2(M+N) unitary operator
 *   - PiBar: 2(M+N) x (M+N) projection operator
 *   - alpha: Scaling factor (same as in the original encoding)
 *
 * @tparam Derived The matrix type for the encoded operator
 */
template <StoredMatrix Derived>
struct HermitianizedBlockEncoding {
  using Scalar = typename Derived::Scalar;
  using RealScalar = typename Derived::RealScalar;

  /// The same compile-time dimensions as in BlockEncoding<Derived>
  /// M_, N_ are from the original A (M x N).  MN_ = M+N.
  static constexpr auto M_ = Derived::RowsAtCompileTime;
  static constexpr auto N_ = Derived::ColsAtCompileTime;
  static constexpr auto MN_ = sum_or_dynamic(M_, N_);

  // For the "barred" operators, we have dimension 2*MN_ if MN_ is known at
  // compile time
  static constexpr auto MBAR_ =
	  (MN_ == Eigen::Dynamic) ? Eigen::Dynamic : 2 * MN_;

  static constexpr auto Options = Derived::Options;

  /// Ubar is 2(M+N) x 2(M+N)
  using UBarMatrix = Eigen::Matrix<Scalar, MBAR_, MBAR_, Options>;

  /// PiBar is 2(M+N) x (M+N).
  /// columns = sum_or_dynamic(M_, N_) => (M+N).
  using PiBarMatrix = Eigen::Matrix<Scalar, MBAR_, MN_, Options>;

  UBarMatrix Ubar{};     ///< The hermitianized unitary operator
  PiBarMatrix PiBar{};   ///< The hermitianized projection operator
  RealScalar alpha{};    ///< Scaling factor from the original encoding
};

/**
 * @brief Creates a Hermitianized block encoding from a standard block encoding
 *
 * Given a BlockEncoding<Derived> with:
 *   - U   ( (m+n) x (m+n) ) - Unitary operator
 *   - PiL ( (m+n) x m )     - Left projection
 *   - PiR ( (m+n) x n )     - Right projection
 *   - alpha                 - Scaling factor
 *
 * This produces the Hermitianised block encoding:
 *
 *   Ubar = [  0         ,   U        ]
 *          [  U^dagger  ,   0        ]
 *    (dimension: 2(m+n) x 2(m+n))
 *
 *   PiBar = blockdiag(PiL, PiR) =
 *          [ PiL     0  ]
 *          [  0     PiR ]
 *    (dimension: 2(m+n) x (m+n))
 *
 * with the same alpha.
 * 
 * @tparam Derived The matrix type for the encoded operator
 * @param block_enc The original block encoding to hermitianize
 * @return std::optional<HermitianizedBlockEncoding<typename Derived::PlainObject>> 
 *         The hermitianized encoding, or nullopt if validation fails
 */
template <typename Derived>
auto hermitianise_block_encoding(encoding::BlockEncoding<Derived> const& block_enc)
	-> std::optional<HermitianizedBlockEncoding<typename Derived::PlainObject>> {
  using ReturnT = HermitianizedBlockEncoding<typename Derived::PlainObject>;

  // Convenience references
  auto const& U = block_enc.U;      // (m+n) x (m+n)
  auto const& PiL = block_enc.PiL;  // (m+n) x m
  auto const& PiR = block_enc.PiR;  // (m+n) x n
  auto const alpha = block_enc.alpha;

  // Actual runtime dims
  auto const bigDim = U.rows();  // should be m+n
  // Basic checks: U must be square of dimension bigDim
  if (U.cols() != bigDim) {
	spdlog::error("BlockEncoding U must be square ({} x {}).", bigDim, bigDim);
	return std::nullopt;
  }
  // PiL, PiR must each have 'bigDim' rows
  if (PiL.rows() != bigDim) {
	spdlog::error("PiL must have {} rows, but has {}.", bigDim, PiL.rows());
	return std::nullopt;
  }
  if (PiR.rows() != bigDim) {
	spdlog::error("PiR must have {} rows, but has {}.", bigDim, PiR.rows());
	return std::nullopt;
  }

  // We'll define the new dimension: 2*(m+n)
  auto const bigDimBar = 2 * bigDim;  // 2(MN_)

  // Build the result
  ReturnT result;
  using ubar_matrix_t = typename ReturnT::UBarMatrix;
  using pi_bar_t = typename ReturnT::PiBarMatrix;

  result.Ubar = ubar_matrix_t::Zero(bigDimBar, bigDimBar);

  // top-left block is 0
  // top-right block (m+n x m+n) = U
  result.Ubar.block(0, bigDim, bigDim, bigDim) = U;
  // bottom-left block = U^dagger
  result.Ubar.block(bigDim, 0, bigDim, bigDim) = U.adjoint();
  // bottom-right is 0

  // PiBar: dimension 2(m+n) x (m+n)
  // blockdiag(PiL, PiR)
  // top-left: PiL
  // top-right: 0
  // bottom-left: 0
  // bottom-right: PiR
  auto const lDim = PiL.cols();  // = m
  auto const rDim = PiR.cols();  // = n
  result.PiBar = pi_bar_t::Zero(bigDimBar, lDim + rDim);

  // top-left (m+n x m) = PiL
  result.PiBar.block(0, 0, bigDim, lDim) = PiL;
  // bottom-right (m+n x n) = PiR
  result.PiBar.block(bigDim, lDim, bigDim, rDim) = PiR;

  // alpha stays the same
  result.alpha = alpha;

  return result;
}

}  // namespace qsvt_tools::hermitianise
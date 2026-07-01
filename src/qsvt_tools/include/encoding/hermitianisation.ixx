//
// Hermitianisation utilities for block-encodings used in QSVT.
//
module;
#include "config/eigen.hpp"

#include <spdlog/spdlog.h>
#include <Eigen/Eigen>

export module qsvt.tools.encoding:hermitianisation;
import :block_encoding;
import qsvt.tools.base;

/**
 * @file encoding/hermitianisation.ixx
 * @brief Transform block-encodings into Hermitian forms for QSVT pipelines.
 *
 * Many QSVT constructions assume Hermitian operators. A standard reduction for
 * a (possibly rectangular) operator A uses the Hermitian dilation
 *
 * \f[ H =	\begin{bmatrix}
 *						0 & A \\
 *					  A^{\dagger} & 0
 *					\end{bmatrix}
 * \f]
 *
 * together with corresponding projectors. This header provides a helper to
 * hermitianise an existing block-encoding (U, PiL, PiR, \f$\alpha\f$) into a
 * larger Hermitian block-encoding (Ubar, PiBar, \f$\alpah\f$) that encodes the
 * dilation. The output doubles the register size dimension (m+n → 2(m+n)) while
 * preserving the normalisation \f$\alpha\f$.
 */
export namespace qsvt_tools::hermitianise {

/**
 * @brief Hermitianised block-encoding result type.
 *
 * Contains the block unitary Ubar and projector PiBar that implement the
 * Hermitian dilation of the original encoding, and the same scaling
 * \f$\alpha\f$.
 * - Ubar: 2(M+N)×2(M+N) block unitary [ [0, U]; [U†, 0] ].
 * - PiBar: 2(M+N)×(M+N) block-diagonal projector diag(PiL, PiR).
 * - alpha: Normalisation \f$\alpha\f$ copied from the source encoding.
 *
 * @tparam Derived The matrix type parameter carried over from the source
 *                 encoding's Eigen matrix type.
 */
template <stored_matrix Derived>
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

	UBarMatrix Ubar{};    ///< Hermitianised unitary (2(M+N) × 2(M+N)).
	PiBarMatrix PiBar{};  ///< Block-diagonal projector (2(M+N) × (M+N)).
	RealScalar alpha{};   ///< Scaling factor copied from the original encoding.
};

/**
 * @brief Hermitianise a block-encoding (U, PiL, PiR, \f$\alpha\f$) into (Ubar,
 * PiBar, \f$\alpha\f$).
 *
 * Constructs
 * \f[ Ubar =	\begin{bmatrix}
 *						0 & U \\
 *					  U^{\dagger} & 0
 *					\end{bmatrix}
 * \f]
 * and PiBar = diag(PiL, PiR), doubling the system dimension from (m+n) to
 * 2(m+n) while preserving the normalisation \f$\alpha\f$. Validates dimensions
 * before constructing the result.
 *
 * @tparam Derived   Eigen matrix type associated with the original encoding.
 * @param block_enc  Source block-encoding.
 * @return Optional HermitianizedBlockEncoding; nullopt if input shapes are
 *         inconsistent (e.g., non-square U or projector row mismatches).
 */
template <typename Derived>
auto hermitianise_block_encoding(
		block_encoding::BlockEncoding<Derived> const& block_enc)
		-> std::optional<
				HermitianizedBlockEncoding<typename Derived::PlainObject>> {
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

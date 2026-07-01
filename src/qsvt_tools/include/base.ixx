//
// Created by Erich Essmann on 20/02/2025.
//
module;
#include "config/eigen.hpp"

#include <concepts>
#include <Eigen/Eigen>

export module qsvt.tools.base;

/**
 * @file base.ixx
 * @brief Core concepts and small helpers used across QSVT tools.
 *
 * Defines lightweight utilities that are shared across the QSVT codebase:
 * - `version()` reporting helper.
 * - `stored_matrix` concept to constrain APIs to concrete Eigen matrices.
 * - Compile-time dimension helpers `sum_or_dynamic` and
 * `compiletime_or_runtime`.
 */
export namespace qsvt_tools {

/**
 * @brief Print or log the QSVT tools version information.
 */
auto version() -> void;

/**
 * @brief Concept to ensure a type is a concrete Eigen matrix, not an expression
 *
 * This ensures we're working with an actual stored matrix type rather than
 * a temporary expression that would be evaluated on demand. This is important
 * for functions that need to store or modify matrix data directly.
 *
 * @tparam T The type to check
 */
template <typename T>
concept stored_matrix =
		std::derived_from<T, Eigen::MatrixBase<T>> && !std::is_reference_v<T> &&
		std::is_same_v<T, typename T::PlainObject>;

}  // namespace qsvt_tools

export namespace qsvt_tools {
/**
 * @brief Add two compile-time dimensions or yield Eigen::Dynamic.
 *
 * If both `A` and `B` are compile-time constants (not `Eigen::Dynamic`),
 * returns their sum; otherwise returns `Eigen::Dynamic` for downstream type
 * definitions.
 */
constexpr auto sum_or_dynamic(auto A, auto B) {
	return (A != Eigen::Dynamic && B != Eigen::Dynamic) ? (A + B)
	                                                    : Eigen::Dynamic;
}

/**
 * @brief Select compile-time dimension when available, else runtime value.
 *
 * Returns `ctDim` if it is not `Eigen::Dynamic`; otherwise returns `rtDim`.
 */
constexpr auto compiletime_or_runtime(auto ctDim, auto rtDim) {
	return (ctDim == Eigen::Dynamic) ? rtDim : ctDim;
}
}  // namespace qsvt_tools

//
// Created by Erich Essmann on 20/02/2025.
//
#pragma once
#include "config/eigen.hpp"

#include <concepts>
#include <Eigen/Eigen>

/**
 * @brief Namespace for Quantum Singular Value Transformation (QSVT) related tools
 * 
 * This namespace contains utilities and algorithms for implementing QSVT,
 * including various matrix handling functions, gate operations, and quantum circuit components.
 */
namespace qsvt_tools {

/**
 * @brief Prints the current version information of the QSVT tools library
 * @return void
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
concept StoredMatrix =
	std::derived_from<T, Eigen::MatrixBase<T>> && !std::is_reference_v<T> &&
	std::is_same_v<T, typename T::PlainObject>;

}  // namespace qsvt_tools

namespace qsvt_tools {
/**
 * @brief Adds two dimensions if both are compile-time constants, otherwise returns Dynamic
 * 
 * @param A First dimension
 * @param B Second dimension
 * @return Sum of A and B if both are not Dynamic, otherwise returns Dynamic
 */
inline constexpr auto sum_or_dynamic(auto A, auto B) {
  return (A != Eigen::Dynamic && B != Eigen::Dynamic) ? (A + B)
													  : Eigen::Dynamic;
}

/**
 * @brief Returns the compile-time dimension if available, otherwise the runtime dimension
 * 
 * @param ctDim Compile-time dimension value
 * @param rtDim Runtime dimension value
 * @return ctDim if it's not Dynamic, otherwise returns rtDim
 */
inline constexpr auto compiletime_or_runtime(auto ctDim, auto rtDim) {
  return (ctDim == Eigen::Dynamic) ? rtDim : ctDim;
}
}  // namespace qsvt_tools

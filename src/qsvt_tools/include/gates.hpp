#pragma once
#include "config/eigen.hpp"

#include <cstdint>
#include <Eigen/Eigen>

/**
 * @brief Namespace for quantum gate operations and related utilities
 * 
 * This namespace contains implementations of various quantum gates and
 * operators used in quantum algorithms, particularly for QSVT.
 */
namespace qsvt_tools::gates {

/**
 * @brief Enumeration for specifying the sign convention in reflection operators
 * 
 * The reflection convention determines the sign of the reflection operator:
 * - Positive: I - 2P (standard reflection)
 * - Negative: -(I - 2P) = 2P - I (negated reflection)
 */
enum class reflection_convention : std::uint8_t {
  Positive,  ///< Use the I - 2P convention
  Negative   ///< Use the 2P - I convention (negative of standard reflection)
};
}

namespace qsvt_tools::gates {

/**
 * @brief Creates the matrix representation of a GQSVT-specific R-gate
 * 
 * This is NOT a standard quantum computing R-gate. It uses a specialized
 * parameterization designed for Generalized Quantum Singular Value Transformation
 * (GQSVT) as described in Eq. C19 of the GQSVT paper.
 * 
 * Matrix form:
 * R(θ,φ,λ) = [e^{i(φ+λ)}cos(θ),    e^{iφ}sin(θ)]
 *            [e^{iλ}sin(θ),        -cos(θ)      ]
 * 
 * Key differences from standard gates:
 * - Uses θ directly (not θ/2 as in standard rotations)
 * - Includes three phase parameters for GQSVT flexibility
 * - The λ parameter is typically only non-zero for the first gate in a GQSVT sequence
 * 
 * @param theta Rotation angle θ in radians (NOT θ/2)
 * @param phi First phase angle φ in radians
 * @param lambda Second phase angle λ in radians (default 0.0)
 * @return Eigen::Matrix2cd The 2x2 complex matrix representing the GQSVT R-gate
 */
auto qubit_r_gate_matrix(double theta, double phi, double lambda = 0.0) -> Eigen::Matrix2cd;

/**
 * @brief Creates a reflection matrix from an isometry
 * 
 * Given an isometry matrix V, creates a reflection operator based on the projector VV†.
 * The reflection can use either the positive (I - 2P) or negative (2P - I) convention.
 * 
 * @tparam Derived Type of the input matrix
 * @tparam Con Reflection convention to use (default: Negative)
 * @param iso_mat The isometry matrix V
 * @return A matrix representing the reflection operator
 */
template<typename Derived, reflection_convention Con = reflection_convention::Negative>
auto reflection_matrix(Derived const& iso_mat) {
  using MatrixType = typename Derived::PlainObject;
  auto pi_reflect = iso_mat * iso_mat.adjoint();
  auto dim = pi_reflect.rows();

  if constexpr (Con == reflection_convention::Positive) {
    return (MatrixType::Identity(dim, dim) - 2 * pi_reflect).eval();
  } else {
    return (-(MatrixType::Identity(dim, dim) - 2 * pi_reflect)).eval();
  }
}

}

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
 * @brief Creates the matrix representation of a general single-qubit rotation gate R
 * 
 * The R gate performs a rotation around an axis in the XY-plane of the Bloch sphere:
 * R(θ,φ) = [cos(θ/2), -e^{-iφ}sin(θ/2); e^{iφ}sin(θ/2), cos(θ/2)]
 * 
 * @param theta Rotation angle θ in radians
 * @param phi Phase angle φ in radians
 * @param lambda
 * @return Eigen::Matrix2cd The 2x2 complex matrix representing the R gate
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

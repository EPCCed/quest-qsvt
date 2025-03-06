//
// Created by Erich Essmann on 21/02/2025.
//
module;
#include "config/eigen.hpp"

#include <Eigen/Eigen>

export module qsvt_tools:gates;

export namespace qsvt_tools::gates {
enum class reflection_convention : std::uint8_t {
  Positive,
  Negative
};
}

namespace qsvt_tools::gates {
auto qubit_r_gate_matrix(double theta, double phi) -> Eigen::Matrix2cd;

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

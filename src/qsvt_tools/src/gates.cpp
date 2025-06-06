//
// Created by Erich Essmann on 21/02/2025.
//
#include "config/eigen.hpp"
#include "gates.hpp"

#include <cmath>
#include <complex>
#include <Eigen/Eigen>

namespace qsvt_tools::gates {
auto qubit_r_gate_matrix(double theta, double phi, double lambda) -> Eigen::Matrix2cd {
  constexpr std::complex<double> im{0, 1};
  auto const c_theta = std::cos(theta);
  auto const s_theta = std::sin(theta);
  auto const ei_phi = std::exp(im * phi);
  auto const ei_lambda = std::exp(im * lambda);
  auto const ei_phi_lambda = std::exp(im * (phi + lambda));

  // GQSVT-specific R-gate matrix (NOT a standard quantum gate)
  // This parameterization is designed for GQSVT algorithms where:
  // - theta is used directly (not theta/2 as in standard rotations)
  // - lambda provides additional phase control (typically 0 except for first gate)
  // - The matrix form matches Eq. C19 requirements from GQSVT paper
  return Eigen::Matrix2cd{
        {ei_phi_lambda * c_theta, ei_phi * s_theta},
        {ei_lambda * s_theta, -c_theta}
  };
}
}
//
// Created by Erich Essmann on 21/02/2025.
//
module;
#include "config/eigen.hpp"

#include <cmath>
#include <complex>
#include <Eigen/Eigen>

module qsvt_tools;
namespace qsvt_tools::gates {
auto qubit_r_gate_matrix(double theta, double phi) -> Eigen::Matrix2cd {
  constexpr std::complex<double> im{0, 1};
  auto const c_theta = std::cos(theta);
  auto const s_theta = std::sin(theta);
  auto const ei_phi = std::exp(im * phi);

  return Eigen::Matrix2cd({{c_theta, ei_phi * s_theta},{std::conj(ei_phi) * s_theta, -c_theta}});

}
}
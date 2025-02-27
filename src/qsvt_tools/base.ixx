//
// Created by Erich Essmann on 20/02/2025.
//
module;
#include "config/eigen.hpp"
#include <Eigen/Eigen>

export module qsvt_tools:base;
export namespace qsvt_tools {
auto version() -> void;
}

namespace qsvt_tools{
/// If A != Dynamic and B != Dynamic, returns A+B; else returns Dynamic.
constexpr auto sum_or_dynamic(auto A, auto B) {
  return (A != Eigen::Dynamic && B != Eigen::Dynamic) ? (A + B)
													  : Eigen::Dynamic;
}

/// Returns `ctDim` if it's != Dynamic, otherwise returns `rtDim`.
constexpr auto compiletime_or_runtime(auto ctDim, auto rtDim) {
  return (ctDim == Eigen::Dynamic) ? rtDim : ctDim;
}
}  // namespace qsvt_tools::utils


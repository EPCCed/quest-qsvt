//
// Created by Erich Essmann on 20/02/2025.
//
module;
#include "config/config.hpp"
#include "config/eigen.hpp"

#include <fmt/format.h>
#include <concepts>
#include <Eigen/Eigen>

export module qsvt_tools:base;
export namespace qsvt_tools {
auto version() -> void {
  fmt::println("project:\t{}", rr_qsvt::cmake::project_name);
  fmt::println("version:\t{}", rr_qsvt::cmake::project_version);
  fmt::println("git hash:\t{}", rr_qsvt::cmake::git_sha);
}

// Ensures we're dealing with a concrete matrix type, not an expression
template <typename T>
concept StoredMatrix =
	std::derived_from<T, Eigen::MatrixBase<T>> && !std::is_reference_v<T> &&
	std::is_same_v<T, typename T::PlainObject>;

}  // namespace qsvt_tools

namespace qsvt_tools {
/// If A != Dynamic and B != Dynamic, returns A+B; else returns Dynamic.
constexpr auto sum_or_dynamic(auto A, auto B) {
  return (A != Eigen::Dynamic && B != Eigen::Dynamic) ? (A + B)
													  : Eigen::Dynamic;
}

/// Returns `ctDim` if it's != Dynamic, otherwise returns `rtDim`.
constexpr auto compiletime_or_runtime(auto ctDim, auto rtDim) {
  return (ctDim == Eigen::Dynamic) ? rtDim : ctDim;
}
}  // namespace qsvt_tools

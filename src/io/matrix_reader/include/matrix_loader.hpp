//
// Created by Erich Essmann on 14/10/2025.
//
#pragma once
#include "config/eigen.hpp"

#include <Eigen/Sparse>
#include <filesystem>

#include "loader_common.hpp"

namespace utils::loader {
auto read_h5_matrix(std::filesystem::path const& fpath)
		-> ReadResult<MatrixFormat>;

auto read_npz_matrix(std::filesystem::path const& fpath)
		-> ReadResult<Eigen::SparseMatrix<double>>;
}  // namespace utils::loader

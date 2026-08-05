//
// Created by Erich Essmann on 14/10/2025.
//
#pragma once
#include "config/eigen.hpp"

#include <filesystem>

#include "reader_common.hpp"

namespace utils::reader {
/**
 * Read a validated dense, CSR, or CSC HDF5 `/matrix` payload.
 *
 * The returned variant preserves scalar and sparse representation; current
 * drivers densify explicitly. This build-tree integration header is not part
 * of the installed consumer package.
 */
auto read_h5_matrix(std::filesystem::path const& fpath)
		-> ReadResult<MatrixFormat>;
}  // namespace utils::reader

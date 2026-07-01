//
// Created by Erich Essmann on 14/10/2025.
//
module;
#include <filesystem>

export module io.matrix;
export import io.matrix.core;

export namespace utils::reader {
auto read_h5_matrix(std::filesystem::path const& fpath)
		-> ReadResult<MatrixFormat>;
}  // namespace utils::loader

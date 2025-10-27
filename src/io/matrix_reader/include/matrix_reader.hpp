//
// Created by Erich Essmann on 14/10/2025.
//
module;
#include "config/eigen.hpp"

#include <filesystem>

<<<<<<<< HEAD:src/io/matrix_reader/include/matrix_reader.hpp
#include "reader_common.hpp"
========
export module io.matrix;
import io.matrix.common;
>>>>>>>> 8f8851f (WIP IO Module):src/io/matrix_reader/include/matrix_loader.ixx

export namespace utils::reader {
auto read_h5_matrix(std::filesystem::path const& fpath)
		-> ReadResult<MatrixFormat>;
}  // namespace utils::loader

//
// Created by Erich Essmann on 14/10/2025.
//
#include <filesystem>

#include <fmt/format.h>
#include <fmt/os.h>
#include <fmt/std.h>

#include "matrix_loader.hpp"

int main() {
	std::filesystem::path fpath{"../../../../test/data/test_mat.h5"};
	std::filesystem::path nupath{"../../../../test/data/test_mat.npz"};

	fmt::println("Loading file: {}", std::filesystem::canonical(fpath));
	auto mat_res = utils::loader::read_h5_matrix(fpath);
	if (mat_res) {
		std::visit(utils::loader::matrix_vistor{
									 [](Eigen::SparseMatrix<double> const& mat) {
										 fmt::println("Loading completed");
										 fmt::println("matrix: {}x{}", mat.rows(), mat.cols());
									 },
									 [](auto const& mat) {
										 fmt::println("Loading completed");
										 fmt::println("Format unsupported");
									 }},
		           *mat_res);
	}

	utils::loader::read_npz_matrix(nupath);
	return 0;
}
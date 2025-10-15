//
// Created by Erich Essmann on 14/10/2025.
//
#include <filesystem>

#include <fmt/format.h>
#include <fmt/std.h>
#include <fmt/os.h>

#include "numpy_loader.hpp"

int main() {
	std::filesystem::path fpath{"../../../../test/data/test_mat.h5"};
	std::filesystem::path nupath{"../../../../test/data/test_mat.npz"};

	fmt::println("Loading file: {}", std::filesystem::canonical(fpath));
	auto mat_res = utils::numpy::read_h5_matrix(fpath);
	if (mat_res) {
		fmt::println("Loading completed");
		fmt::println("matrix: {}x{}", mat_res->rows(), mat_res->cols());
	}

	utils::numpy::read_npz_matrix(nupath);
	return 0;
}
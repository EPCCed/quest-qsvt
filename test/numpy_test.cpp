//
// Created by Erich Essmann on 14/10/2025.
//
#include <array>
#include <cstdint>
#include <filesystem>

#include <fmt/format.h>
#include <fmt/os.h>
#include <fmt/std.h>
#include <h5pp/h5pp.h>

#include "matrix_loader.hpp"

int main() {
	/*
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
	*/

	std::filesystem::path const fpath{"../../../../test/data/cmat.h5"};
	Eigen::MatrixXcd const mat = Eigen::MatrixXcd::Random(5, 6);

	h5pp::File mfile(fpath, h5pp::FileAccess::REPLACE);
	mfile.setCompressionLevel(9);
	mfile.createGroup("/matrix");
	mfile.writeDataset(mat, "/matrix/dense");
	mfile.writeAttribute(std::array{5,6}, "/matrix", "shape");
	mfile.writeAttribute("dense", "/matrix", "format");
	mfile.writeAttribute("complex128", "/matrix", "dtype");
	mfile.writeAttribute(0, "/matrix", "index_base");

	return 0;
}
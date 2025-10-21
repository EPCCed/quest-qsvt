//
// Created by Erich Essmann on 17/10/2025.
//
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>
#include <complex>
#include <filesystem>
#include <vector>

#include "loader_common.hpp"
#include "npz_loader.hpp"

using namespace utils::loader;
using utils::loader::numpy::read_npz_matrix;

static std::filesystem::path fixtures() {
	return std::filesystem::path(NPZ_FIXTURE_DIR);
}

// --- Helpers: keep your originals but fix signed index and constrain usage ---

template <class Dense>
void expect_dense_eq(Dense const& M,
                     std::vector<typename Dense::Scalar> const& flat_rowmajor,
                     int rows,
                     int cols,
                     double tol = 1e-12) {
	REQUIRE(M.rows() == rows);
	REQUIRE(M.cols() == cols);
	for (int r = 0; r < rows; ++r) {
		for (int c = 0; c < cols; ++c) {
			auto const idx = static_cast<std::size_t>(r * cols + c);
			REQUIRE_THAT(static_cast<double>(M(r, c)),
			             Catch::Matchers::WithinAbs(
											 static_cast<double>(flat_rowmajor[idx]), tol));
		}
	}
}

template <class DenseC, class T>
void expect_dense_eq_complex(DenseC const& M,
                             std::vector<T> const& flat_rowmajor,
                             int rows,
                             int cols,
                             double tol = 1e-12) {
	REQUIRE(M.rows() == rows);
	REQUIRE(M.cols() == cols);
	for (int r = 0; r < rows; ++r) {
		for (int c = 0; c < cols; ++c) {
			auto const idx = static_cast<std::size_t>(r * cols + c);
			auto const v = flat_rowmajor[idx];
			REQUIRE_THAT(M(r, c).real(), Catch::Matchers::WithinAbs(
																			 static_cast<double>(std::real(v)), tol));
			REQUIRE_THAT(M(r, c).imag(), Catch::Matchers::WithinAbs(
																			 static_cast<double>(std::imag(v)), tol));
		}
	}
}

template <class Sparse>
void check_matrix_equality(
		Sparse const& S,
		std::vector<typename Sparse::Scalar> const& flat_rowmajor,
		int rows,
		int cols,
		double tol = 1e-12) {
	REQUIRE(S.rows() == rows);
	REQUIRE(S.cols() == cols);
	for (int r = 0; r < rows; ++r) {
		for (int c = 0; c < cols; ++c) {
			auto const idx = static_cast<std::size_t>(r * cols + c);
			REQUIRE_THAT(static_cast<double>(S.coeff(r, c)),
			             Catch::Matchers::WithinAbs(
											 static_cast<double>(flat_rowmajor[idx]), tol));
		}
	}
}

template <class SparseC, class T>
void expect_sparse_dense_eq_complex(SparseC const& S,
                                    std::vector<T> const& flat_rowmajor,
                                    int rows,
                                    int cols,
                                    double tol = 1e-6) {
	REQUIRE(S.rows() == rows);
	REQUIRE(S.cols() == cols);
	for (int r = 0; r < rows; ++r) {
		for (int c = 0; c < cols; ++c) {
			auto const idx = static_cast<std::size_t>(r * cols + c);
			auto const v = flat_rowmajor[idx];
			REQUIRE_THAT(
					S.coeff(r, c).real(),
					Catch::Matchers::WithinAbs(static_cast<double>(std::real(v)), tol));
			REQUIRE_THAT(
					S.coeff(r, c).imag(),
					Catch::Matchers::WithinAbs(static_cast<double>(std::imag(v)), tol));
		}
	}
}

TEST_CASE("NPZ loader fixtures: dense & sparse", "[unit][loader][npz]") {
	auto const dir = fixtures();

	SECTION("Dense float64") {
		auto res = read_npz_matrix(dir / "dense_f64.npz");
		REQUIRE(res);

		REQUIRE(std::holds_alternative<Eigen::MatrixXd>(*res));
		auto const& M = std::get<Eigen::MatrixXd>(*res);
		expect_dense_eq(M, std::vector<double>{1, 2, 3, 4, 5, 6}, 2, 3);
	}

	SECTION("Dense complex128") {
		auto res = read_npz_matrix(dir / "dense_c128.npz");
		REQUIRE(res);

		REQUIRE(std::holds_alternative<Eigen::MatrixXcd>(*res));
		auto const& M = std::get<Eigen::MatrixXcd>(*res);
		expect_dense_eq_complex(
				M, std::vector<std::complex<double>>{{1, 2}, {0, 0}, {3, -4}, {5, 0}},
				2, 2);
	}

	SECTION("Sparse CSR float64") {
		auto res = read_npz_matrix(dir / "sparse_csr_f64.npz");
		REQUIRE(res);

		REQUIRE(std::holds_alternative<Eigen::SparseMatrix<double>>(*res));
		auto const& S = std::get<Eigen::SparseMatrix<double>>(*res);
		check_matrix_equality(
				S, std::vector<double>{0, 10, 0, 0, 20, 0, 30, 0, 0, 0, 0, 0}, 3, 4);
		REQUIRE(S.nonZeros() == 3);
	}

	SECTION("Sparse CSC complex64") {
		auto res = read_npz_matrix(dir / "sparse_csc_c64.npz", std::nullopt,
		                           ScalarKind::complex64);
		REQUIRE(res);

		REQUIRE(
				std::holds_alternative<Eigen::SparseMatrix<std::complex<float>>>(*res));
		auto const& S = std::get<Eigen::SparseMatrix<std::complex<float>>>(*res);
		expect_sparse_dense_eq_complex(S,
		                               std::vector<std::complex<float>>{{0, 0},
		                                                                {0, 0},
		                                                                {2, -1},
		                                                                {0, 0},
		                                                                {1, 1},
		                                                                {0, 0},
		                                                                {0, 0},
		                                                                {0, 0},
		                                                                {0, 0},
		                                                                {0, 0},
		                                                                {0, -3},
		                                                                {0, 0}},
		                               3, 4);
		REQUIRE(S.nonZeros() == 3);
	}
}

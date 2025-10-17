//
// Created by Erich Essmann on 17/10/2025.
//
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>
#include <complex>
#include <Eigen/Sparse>
#include <filesystem>
#include <type_traits>
#include <vector>

#include "h5_loader.hpp"
#include "loader_common.hpp"

using namespace utils::loader;
using utils::loader::hdf5::read_h5_matrix;

static std::filesystem::path fixtures() {
	return std::filesystem::path(H5_FIXTURE_DIR);
}

// Dense, real
template <class Dense,
          std::enable_if_t<!Eigen::NumTraits<typename Dense::Scalar>::IsComplex,
                           int> = 0>
void expect_dense_eq(Dense const& M,
                     std::initializer_list<double> flat_rowmajor,
                     int rows,
                     int cols,
                     double tol = 1e-12) {
	REQUIRE(M.rows() == rows);
	REQUIRE(M.cols() == cols);

	using Scalar = typename Dense::Scalar;
	std::vector<Scalar> exp;
	exp.reserve(flat_rowmajor.size());
	for (double x : flat_rowmajor)
		exp.emplace_back(static_cast<Scalar>(x));

	for (int r = 0; r < rows; ++r) {
		for (int c = 0; c < cols; ++c) {
			std::size_t const idx = static_cast<std::size_t>(r * cols + c);
			REQUIRE_THAT(
					static_cast<double>(M(r, c)),
					Catch::Matchers::WithinAbs(static_cast<double>(exp[idx]), tol));
		}
	}
}

// Dense, complex
template <class Dense,
          std::enable_if_t<Eigen::NumTraits<typename Dense::Scalar>::IsComplex,
                           int> = 0>
void expect_dense_eq_complex(
		Dense const& M,
		std::initializer_list<std::complex<double>> flat_rowmajor,
		int rows,
		int cols,
		double tol = 1e-12) {
	REQUIRE(M.rows() == rows);
	REQUIRE(M.cols() == cols);

	using C = typename Dense::Scalar;
	using Real = typename Eigen::NumTraits<C>::Real;

	std::vector<C> exp;
	exp.reserve(flat_rowmajor.size());
	for (auto z : flat_rowmajor)
		exp.emplace_back(
				C(static_cast<Real>(z.real()), static_cast<Real>(z.imag())));

	for (int r = 0; r < rows; ++r) {
		for (int c = 0; c < cols; ++c) {
			std::size_t const idx = static_cast<std::size_t>(r * cols + c);
			C const a = M(r, c);
			C const v = exp[idx];
			REQUIRE_THAT(
					static_cast<double>(a.real()),
					Catch::Matchers::WithinAbs(static_cast<double>(v.real()), tol));
			REQUIRE_THAT(
					static_cast<double>(a.imag()),
					Catch::Matchers::WithinAbs(static_cast<double>(v.imag()), tol));
		}
	}
}

// Sparse, real
template <
		class Sparse,
		std::enable_if_t<!Eigen::NumTraits<typename Sparse::Scalar>::IsComplex,
                     int> = 0>
void expect_sparse_dense_eq(Sparse const& S,
                            std::initializer_list<double> flat_rowmajor,
                            int rows,
                            int cols,
                            double tol = 1e-12) {
	REQUIRE(S.rows() == rows);
	REQUIRE(S.cols() == cols);

	using Scalar = typename Sparse::Scalar;
	std::vector<Scalar> exp;
	exp.reserve(flat_rowmajor.size());
	for (double x : flat_rowmajor)
		exp.emplace_back(static_cast<Scalar>(x));

	for (int r = 0; r < rows; ++r) {
		for (int c = 0; c < cols; ++c) {
			std::size_t const idx = static_cast<std::size_t>(r * cols + c);
			REQUIRE_THAT(
					static_cast<double>(S.coeff(r, c)),
					Catch::Matchers::WithinAbs(static_cast<double>(exp[idx]), tol));
		}
	}
}

// Sparse, complex
template <class Sparse,
          std::enable_if_t<Eigen::NumTraits<typename Sparse::Scalar>::IsComplex,
                           int> = 0>
void expect_sparse_dense_eq_complex(
		Sparse const& S,
		std::initializer_list<std::complex<double>> flat_rowmajor,
		int rows,
		int cols,
		double tol = 1e-12) {
	REQUIRE(S.rows() == rows);
	REQUIRE(S.cols() == cols);

	using C = typename Sparse::Scalar;
	using Real = typename Eigen::NumTraits<C>::Real;
	std::vector<C> exp;
	exp.reserve(flat_rowmajor.size());
	for (auto z : flat_rowmajor)
		exp.emplace_back(
				C(static_cast<Real>(z.real()), static_cast<Real>(z.imag())));

	for (int r = 0; r < rows; ++r) {
		for (int c = 0; c < cols; ++c) {
			std::size_t const idx = static_cast<std::size_t>(r * cols + c);
			C const a = S.coeff(r, c);
			C const v = exp[idx];
			REQUIRE_THAT(
					static_cast<double>(a.real()),
					Catch::Matchers::WithinAbs(static_cast<double>(v.real()), tol));
			REQUIRE_THAT(
					static_cast<double>(a.imag()),
					Catch::Matchers::WithinAbs(static_cast<double>(v.imag()), tol));
		}
	}
}

TEST_CASE("HDF5 loader fixtures: dense & sparse", "[unit][loader][hdf5]") {
	auto const dir = fixtures();

	SECTION("Dense float64") {
		auto res = read_h5_matrix(dir / "dense_f64.h5");
		REQUIRE(res);
		std::visit(matrix_vistor{[](Eigen::MatrixXd& M) {
															 expect_dense_eq(
																	 M, {1.0, 2.0, 3.0, 4.0, 5.0, 6.0}, 2, 3);
														 },
		                         [](auto&& M) { }},
		           *res);
	}

	SECTION("Dense complex128") {
		auto res = read_h5_matrix(dir / "dense_c128.h5");
		REQUIRE(res);
		std::visit(matrix_vistor{
									 [](Eigen::MatrixXcd& M) {
										 expect_dense_eq_complex(
												 M,
												 std::initializer_list<std::complex<double>>{
														 {1.0, 2.0}, {0.0, 0.0}, {3.0, -4.0}, {5.0, 0.0}},
												 2, 2);
									 },
									 [](auto&& M) {}},
		           *res);
	}

	SECTION("Sparse CSR float64") {
		auto res = read_h5_matrix(dir / "sparse_csr_f64.h5");
		REQUIRE(res);
		std::visit(matrix_vistor{[](Eigen::SparseMatrix<double>& M) {
															 expect_sparse_dense_eq(
																	 M,
																	 std::initializer_list<double>{
																			 0, 10, 0, 0, 20, 0, 30, 0, 0, 0, 0, 0},
																	 3, 4);
															 REQUIRE(M.nonZeros() == 3);
														 },
		                         [](auto&& M) { REQUIRE(false); }},
		           *res);
	}

	SECTION("Sparse CSC complex64") {
		auto res = read_h5_matrix(dir / "sparse_csc_c64.h5");
		REQUIRE(res);
		std::visit(matrix_vistor{[](Eigen::SparseMatrix<std::complex<float>>& M) {
															 expect_sparse_dense_eq_complex(
																	 M,
																	 std::initializer_list<std::complex<double>>{
																			 {0.0, 0.0},
																			 {0.0, 0.0},
																			 {2.0, -1.0},
																			 {0.0, 0.0},
																			 {1.0, 1.0},
																			 {0.0, 0.0},
																			 {0.0, 0.0},
																			 {0.0, 0.0},
																			 {0.0, 0.0},
																			 {0.0, 0.0},
																			 {0.0, -3.0},
																			 {0.0, 0.0}},
																	 3, 4);
															 REQUIRE(M.nonZeros() == 3);
														 },
		                         [](auto&& M) { }},
		           *res);
	}
}

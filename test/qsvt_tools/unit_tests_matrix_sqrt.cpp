//
// Created by Erich Essmann on 17/02/2025.
//
#include "config/eigen.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <Eigen/Dense>
#include <format>
#include <print>
#include <random>

#include "encoding/block_encoding.hpp"

template <int N>
constexpr auto matrix_dim() -> int {
	return N;
}

static constexpr double TOL = 1e-12;
static constexpr bool VERBOSE = false;

TEMPLATE_TEST_CASE_SIG("Matrix Square Root",
                       "[unit][matrix]",
                       ((int N), N),
                       2,
                       3,
                       4,
                       5,
                       10,
                       32) {
	constexpr int dim = matrix_dim<N>();
	using matrix_t = Eigen::Matrix<double, dim, dim>;
	using cmatrix_t = Eigen::Matrix<std::complex<double>, dim, dim>;

	SECTION("Returns Idenity") {
		matrix_t mat = matrix_t::Identity();
		auto res = qsvt_tools::block_encoding::matrix_sqrt(mat, TOL);
		REQUIRE(res);
		auto mat_sqrt = *res;

		auto err = (mat - (mat_sqrt * mat_sqrt.adjoint()))
		               .template lpNorm<Eigen::Infinity>();
		REQUIRE(err == Catch::Approx(0).margin(TOL));
	}

	SECTION("Random Hermitian Matrices (Real)") {
		thread_local std::random_device rd;
		thread_local std::mt19937 gen(rd());
		std::uniform_real_distribution<double> dis(-10, 10);

		matrix_t mat_a = matrix_t::NullaryExpr([&dis]() { return dis(gen); });
		auto res_norm = qsvt_tools::block_encoding::spectral_norm(mat_a);
		REQUIRE(res_norm);

		auto alpha = res_norm.value();
		auto a_prime = mat_a / alpha;
		auto mat_h = matrix_t::Identity() - (a_prime * a_prime.adjoint());
		auto res = qsvt_tools::block_encoding::matrix_sqrt(mat_h, TOL);
		REQUIRE(res);

		auto mat_sqrt = *res;
		auto err = (mat_h - (mat_sqrt * mat_sqrt.adjoint()))
		               .template lpNorm<Eigen::Infinity>();
		REQUIRE(err == Catch::Approx(0).margin(TOL));
		if constexpr (VERBOSE) {
			std::println("matrix sqrt (double) error: {}", err);
		}
	}

	SECTION("Random Hermitian Matrices (Complex)") {
		thread_local std::random_device rd;
		thread_local std::mt19937 gen(rd());
		std::uniform_real_distribution<double> dis(-10, 10);

		cmatrix_t mat_a = cmatrix_t::NullaryExpr(
				[&dis]() -> std::complex<double> { return {dis(gen), dis(gen)}; });
		auto res_norm = qsvt_tools::block_encoding::spectral_norm(mat_a);
		REQUIRE(res_norm);

		auto alpha = res_norm.value();
		auto a_prime = mat_a / alpha;
		auto mat_h = matrix_t::Identity() - (a_prime * a_prime.adjoint());
		auto res = qsvt_tools::block_encoding::matrix_sqrt(mat_h, TOL);
		REQUIRE(res);

		auto mat_sqrt = *res;
		auto err = (mat_h - (mat_sqrt * mat_sqrt.adjoint()))
		               .template lpNorm<Eigen::Infinity>();
		REQUIRE(err == Catch::Approx(0).margin(TOL));
		if constexpr (VERBOSE) {
			std::println("matrix sqrt (complex) error: {}", err);
		}
	}
}
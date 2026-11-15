//
// Created by Erich Essmann on 17/02/2025.
//
#include "config/eigen.hpp"
#include "test_helpers.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <Eigen/Dense>
#include <limits>
#include <random>

#include "encoding/block_encoding.hpp"

template <int N>
constexpr auto matrix_dim() -> int {
	return N;
}

static constexpr double TOL = 1e-12;
static constexpr bool VERBOSE = false;

TEMPLATE_TEST_CASE("PSD square root preserves admitted eigenvalues",
                   "[unit][matrix][matrix_sqrt][psd_endpoint]",
                   double,
                   std::complex<double>) {
	using Matrix = Eigen::Matrix<TestType, 2, 2>;
	auto matrix = Matrix::Identity().eval();

	SECTION("positive eigenvalues below tolerance retain their square root") {
		matrix(0, 0) = 1e-16;
		auto const root = qsvt_tools::block_encoding::matrix_sqrt(matrix, TOL);
		REQUIRE(root.has_value());
		REQUIRE(root->allFinite());
		CHECK(std::abs((*root)(0, 0) - TestType{1e-8}) < 1e-22);
		CHECK((*root)(1, 1) == TestType{1});
	}

	SECTION("the admitted negative endpoint clips to finite zero") {
		matrix(0, 0) = -TOL;
		auto const root = qsvt_tools::block_encoding::matrix_sqrt(matrix, TOL);
		REQUIRE(root.has_value());
		REQUIRE(root->allFinite());
		CHECK((*root)(0, 0) == TestType{0});
		CHECK((*root)(1, 1) == TestType{1});
	}

	SECTION("negative roundoff inside tolerance clips to zero") {
		matrix(0, 0) = -TOL / 2.0;
		auto const root = qsvt_tools::block_encoding::matrix_sqrt(matrix, TOL);
		REQUIRE(root.has_value());
		CHECK((*root)(0, 0) == TestType{0});
		CHECK((*root)(1, 1) == TestType{1});
	}

	SECTION("the value immediately below the negative endpoint is rejected") {
		matrix(0, 0) =
				std::nextafter(-TOL, -std::numeric_limits<double>::infinity());
		CHECK_FALSE(qsvt_tools::block_encoding::matrix_sqrt(matrix, TOL));
	}

	SECTION("zero tolerance admits exact zero and positive eigenvalues") {
		matrix.setZero();
		auto const zero_root =
				qsvt_tools::block_encoding::matrix_sqrt(matrix, 0.0);
		REQUIRE(zero_root.has_value());
		CHECK(zero_root->isZero(0.0));

		matrix(1, 1) = 0.25;
		auto const root = qsvt_tools::block_encoding::matrix_sqrt(matrix, 0.0);
		REQUIRE(root.has_value());
		CHECK((*root)(0, 0) == TestType{0});
		CHECK((*root)(1, 1) == TestType{0.5});

		matrix(0, 0) = -TOL;
		CHECK_FALSE(qsvt_tools::block_encoding::matrix_sqrt(matrix, 0.0));
	}

	SECTION("tolerance must be finite and nonnegative") {
		for (auto const tolerance :
		     {-TOL, std::numeric_limits<double>::infinity(),
		      -std::numeric_limits<double>::infinity(),
		      std::numeric_limits<double>::quiet_NaN()}) {
			CAPTURE(tolerance);
			CHECK_FALSE(qsvt_tools::block_encoding::matrix_sqrt(matrix, tolerance));
		}
	}
}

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
		REQUIRE_THAT(err, Catch::Matchers::WithinAbs(0.0, TOL));
	}

	SECTION("Random Hermitian Matrices (Real)") {
		static auto gen = test::support::make_rng(1234U);
		matrix_t mat_a = matrix_t::NullaryExpr(
				[]() { return test::support::uniform_real(gen, -10.0, 10.0); });
		auto res_norm = qsvt_tools::block_encoding::spectral_norm(mat_a);
		REQUIRE(res_norm);

		auto const alpha = res_norm.value_or(0.0);
		REQUIRE(alpha > 0.0);
		auto a_prime = mat_a / alpha;
		auto mat_h = matrix_t::Identity() - (a_prime * a_prime.adjoint());
		auto res = qsvt_tools::block_encoding::matrix_sqrt(mat_h, TOL);
		REQUIRE(res);

		auto mat_sqrt = *res;
		auto err = (mat_h - (mat_sqrt * mat_sqrt.adjoint()))
		               .template lpNorm<Eigen::Infinity>();
		REQUIRE_THAT(err, Catch::Matchers::WithinAbs(0.0, TOL));
		if constexpr (VERBOSE) {
			std::println("matrix sqrt (double) error: {}", err);
		}
	}

	SECTION("Random Hermitian Matrices (Complex)") {
		static auto gen = test::support::make_rng(5678U);
		cmatrix_t mat_a = cmatrix_t::NullaryExpr([]() -> std::complex<double> {
			return test::support::random_complex(gen, -10.0, 10.0);
		});
		auto res_norm = qsvt_tools::block_encoding::spectral_norm(mat_a);
		REQUIRE(res_norm);

		auto const alpha = res_norm.value_or(0.0);
		REQUIRE(alpha > 0.0);
		auto a_prime = mat_a / alpha;
		auto mat_h = matrix_t::Identity() - (a_prime * a_prime.adjoint());
		auto res = qsvt_tools::block_encoding::matrix_sqrt(mat_h, TOL);
		REQUIRE(res);

		auto mat_sqrt = *res;
		auto err = (mat_h - (mat_sqrt * mat_sqrt.adjoint()))
		               .template lpNorm<Eigen::Infinity>();
		REQUIRE_THAT(err, Catch::Matchers::WithinAbs(0.0, TOL));
		if constexpr (VERBOSE) {
			std::println("matrix sqrt (complex) error: {}", err);
		}
	}
}

TEST_CASE("Spectral norm rejects invalid decomposition inputs",
          "[unit][matrix][spectral_norm]") {
	auto const empty = Eigen::MatrixXcd{0, 0};
	CHECK_FALSE(qsvt_tools::block_encoding::spectral_norm(empty).has_value());

	auto non_finite = Eigen::MatrixXcd::Identity(2, 2).eval();
	non_finite(0, 0) = std::numeric_limits<double>::infinity();
	CHECK_FALSE(
			qsvt_tools::block_encoding::spectral_norm(non_finite).has_value());
	CHECK_FALSE(qsvt_tools::block_encoding::spectral_norm(
									Eigen::Matrix2cd::Identity(), -1.0)
	                .has_value());
}

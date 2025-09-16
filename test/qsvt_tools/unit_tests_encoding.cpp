//
// Created by Erich Essmann on 17/02/2025.
//
#include "config/eigen.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstddef>
#include <Eigen/Eigen>
#include <format>
#include <print>
#include <random>

#include "encoding/hermitianisation.hpp"
#include "utilities.hpp"

static constexpr bool VERBOSE = false;

TEMPLATE_TEST_CASE("Block Embedding Fixed Matrix",
                   "[unit][unit][matrix]",
                   Eigen::Matrix2d,
                   Eigen::Matrix3d,
                   Eigen::Matrix4d,
                   Eigen::Matrix2cd,
                   Eigen::Matrix3cd,
                   Eigen::Matrix4cd) {
	SECTION("Constant Matrices") {
		TestType mat = TestType::Constant(1.0);
		auto const res = qsvt_tools::block_encoding::create_block_encoding(mat);
		REQUIRE(res);
		auto const& [U, PiL, PiR, alpha] = *res;
		REQUIRE(utils::matrix::is_unitary(U));
		REQUIRE(utils::matrix::is_power_of_2(U.cols()));
		REQUIRE(utils::matrix::is_power_of_2(U.rows()));

		if constexpr (VERBOSE) {
			std::println("alpha: {}", alpha);
			std::println("U:\n{}", U);
			std::println("PiL:\n{}", PiL);
			std::println("PiR:\n{}", PiR);
		}

		auto const res_hermitian =
				qsvt_tools::hermitianise::hermitianise_block_encoding(*res);
		REQUIRE(res_hermitian);
		auto const& [Ubar, Pibar, alpha_bar] = *res_hermitian;
		REQUIRE(utils::matrix::is_hermitian(Ubar));

		if constexpr (VERBOSE) {
			std::println("alpha: {}", alpha_bar);
			std::println("U_bar:\n{}", Ubar);
			std::println("Pi_bar:\n{}", Pibar);
		}
	}

	SECTION("Random Matrices") {
		using Scalar = typename TestType::Scalar;
		using RealScalar = typename TestType::RealScalar;

		thread_local std::random_device rd;
		thread_local std::mt19937 gen(rd());
		std::uniform_real_distribution<double> dis(-10, 10);

		TestType mat{};
		if constexpr (std::is_same_v<Scalar, std::complex<RealScalar>>) {
			mat = TestType::NullaryExpr([&dis]() -> std::complex<RealScalar> {
				return {dis(gen), dis(gen)};
			});
		} else {
			mat = TestType::NullaryExpr([&dis]() { return dis(gen); });
		}

		auto const res = qsvt_tools::block_encoding::create_block_encoding(mat);
		REQUIRE(res);
		auto const& [U, PiL, PiR, alpha] = *res;
		REQUIRE(utils::matrix::is_unitary(U));
		if constexpr (VERBOSE) {
			std::println("alpha: {}", alpha);
			std::println("U:\n{}", U);
			std::println("PiL:\n{}", PiL);
			std::println("PiR:\n{}", PiR);
		}

		auto const res_hermitian =
				qsvt_tools::hermitianise::hermitianise_block_encoding(*res);
		REQUIRE(res_hermitian);
		auto const& [Ubar, Pibar, alpha_bar] = *res_hermitian;
		REQUIRE(utils::matrix::is_hermitian(Ubar));
		if constexpr (VERBOSE) {
			std::println("alpha: {}", alpha_bar);
			std::println("U_bar:\n{}", Ubar);
			std::println("Pi_bar:\n{}", Pibar);
		}
	}
}

TEMPLATE_TEST_CASE("Block Embedding Dynamic Matrix",
                   "[unit][unit][matrix]",
                   double,
                   std::complex<double>) {
	using matrix_t = Eigen::Matrix<TestType, Eigen::Dynamic, Eigen::Dynamic>;
	auto dim_m = GENERATE(2, 4, 8, 16, 32);
	auto dim_n = GENERATE(2, 3, 8, 16, 32);

	SECTION("Constant Matrices") {
		matrix_t mat = matrix_t::Ones(dim_m, dim_n);
		auto const res = qsvt_tools::block_encoding::create_block_encoding(mat);
		REQUIRE(res);
		auto const& [U, PiL, PiR, alpha] = *res;
		REQUIRE(utils::matrix::is_unitary(U));

		auto const res_hermitian =
				qsvt_tools::hermitianise::hermitianise_block_encoding(*res);
		REQUIRE(res_hermitian);
		auto const& [Ubar, Pibar, alpha_bar] = *res_hermitian;
		REQUIRE(utils::matrix::is_hermitian(Ubar));
	}

	SECTION("Random Matrices") {
		using Scalar = typename matrix_t::Scalar;
		using RealScalar = typename matrix_t::RealScalar;

		thread_local std::random_device rd;
		thread_local std::mt19937 gen(rd());
		std::uniform_real_distribution<double> dis(-10, 10);

		matrix_t mat{};
		if constexpr (std::is_same_v<Scalar, std::complex<RealScalar>>) {
			mat = matrix_t::NullaryExpr(dim_m, dim_n,
			                            [&dis]() -> std::complex<RealScalar> {
																		return {dis(gen), dis(gen)};
																	});
		} else {
			mat = matrix_t::NullaryExpr(dim_m, dim_n, [&dis]() { return dis(gen); });
		}

		auto const res = qsvt_tools::block_encoding::create_block_encoding(mat);
		REQUIRE(res);
		auto const& [U, PiL, PiR, alpha] = *res;
		REQUIRE(utils::matrix::is_unitary(U));

		auto const res_hermitian =
				qsvt_tools::hermitianise::hermitianise_block_encoding(*res);
		REQUIRE(res_hermitian);
		auto const& [Ubar, Pibar, alpha_bar] = *res_hermitian;
		REQUIRE(utils::matrix::is_hermitian(Ubar));
	}
}
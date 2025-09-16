//
// Created by Erich Essmann on 17/02/2025.
//
#include "config/eigen.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <Eigen/Dense>
#include <format>
#include <print>

#include "utilities.hpp"

TEMPLATE_TEST_CASE("Cast Matrix to Complex",
                   "[unit][matrix]",
                   int,
                   double,
                   (std::complex<int>),
                   (std::complex<double>)) {
	SECTION("Identity Matrix - Fixed Size") {
		using Matrix_Type = Eigen::Matrix<TestType, 2, 2>;
		using RealScalar = typename Matrix_Type::RealScalar;
		using ComplexScalar = std::complex<RealScalar>;

		Matrix_Type mat = Matrix_Type::Identity();
		auto cmat = utils::matrix::to_complex(mat);
		REQUIRE(cmat(0, 0) == ComplexScalar(1));
		REQUIRE(cmat(0, 1) == ComplexScalar(0));
	}

	SECTION("Identity Matrix - Dynamically Sized") {
		using Matrix_Type = Eigen::Matrix<TestType, Eigen::Dynamic, Eigen::Dynamic>;
		using RealScalar = typename Matrix_Type::RealScalar;
		using ComplexScalar = std::complex<RealScalar>;

		Matrix_Type mat = Matrix_Type().setIdentity(3, 3);
		auto cmat = utils::matrix::to_complex(mat);
		REQUIRE(cmat(0, 0) == ComplexScalar(1));
		REQUIRE(cmat(0, 1) == ComplexScalar(0));
	}
}
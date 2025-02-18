//
// Created by Erich Essmann on 17/02/2025.
//
#include <fmt/format.h>
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <Eigen/Dense>
#include <random>
#include <tuple>
#include <cstddef>


import qsvt_tools;
import utils;

static constexpr bool VERBOSE = true;


TEST_CASE("Create Block Embedding", "[unit][matrix]") {
  SECTION("Dynamic Matrices") {
    using MatrixType = Eigen::MatrixXd;
    MatrixType mat;
    mat.setRandom(4, 3);

    auto const res = qsvt_tools::block_embedding::create_block_encoding(mat);
    REQUIRE(res);
    auto const& [U, PiL, PiR, alpha] = *res;
    if constexpr (VERBOSE) {
      fmt::println("alpha: {}", alpha);
      fmt::println("U and is_unitary {}:\n{}", utils::matrix::is_unitary(U), U);
      fmt::println("PiL:\n{}", PiL);
      fmt::println("PiR:\n{}", PiR);
    }
  }

  SECTION("Fixed Matrices") {
    using MatrixType = Eigen::Matrix<double, 2, 2>;
    MatrixType mat = MatrixType::Constant(1.0);

    auto const res = qsvt_tools::block_embedding::create_block_encoding(mat);
    REQUIRE(res);
    auto const& [U, PiL, PiR, alpha] = *res;
    if constexpr (VERBOSE) {
      fmt::println("alpha: {}", alpha);
      fmt::println("U and is_unitary {}:\n{}", utils::matrix::is_unitary(U), U);
      fmt::println("PiL:\n{}", PiL);
      fmt::println("PiR:\n{}", PiR);
    }
  }
}

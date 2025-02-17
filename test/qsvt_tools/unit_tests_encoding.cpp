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

// 1) Wrap each integral M in a struct
template <std::size_t M>
struct MSize {
  static constexpr std::size_t value = M;
};

// 2) Wrap each integral N in a struct
template <std::size_t N>
struct NSize {
  static constexpr std::size_t value = N;
};

// 3) A “product” template that takes two type parameters
//    and provides M/N from their `::value`.
template <typename MType, typename NType>
struct matrix_size {
  static constexpr std::size_t M = MType::value;
  static constexpr std::size_t N = NType::value;
};

// ---- Create the actual type-lists (std::tuple<...>) ----
using MList = std::tuple<
    MSize<2>,
    MSize<4>,
    MSize<8>,
    MSize<16>
    // ... etc
>;

using NList = std::tuple<
    NSize<3>,
    NSize<5>,
    NSize<7>,
    NSize<9>
    // ... etc
>;


import qsvt_tools;
import utils;

static constexpr bool VERBOSE = true;


TEST_CASE("Create Block Embedding", "[unit][matrix]") {
  using MatrixType = Eigen::MatrixXd;
  MatrixType mat;
  mat.setRandom(2, 3);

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
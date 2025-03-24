//
// Created by Erich Essmann on 20/03/2025.
//
//
// Created by Erich Essmann on 20/03/2025.
//
#include <fmt/base.h>

#include "config/eigen.hpp"
#include "dct.hpp"  // Include your DCT implementation

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <Eigen/Dense>
#include <numbers>
#include <random>
#include <vector>
#include <fmt/std.h>

#include "formatter.hpp"
#include <spdlog/spdlog.h>


TEST_CASE("DCT-II of simple inputs", "[dct][transform]") {
  SECTION("Zero vector") {
	Eigen::VectorXd const input = Eigen::VectorXd::Zero(8);
	Eigen::VectorXd const output = utils::transform::dct2(input);

	// DCT of all zeros should be all zeros
	REQUIRE(output.isZero());
  }

  SECTION("Constant vector") {
	Eigen::VectorXd input = Eigen::VectorXd::Ones(16);
	Eigen::VectorXd output = utils::transform::dct2(input);

	// DCT of a constant vector should have only the first coefficient non-zero
	REQUIRE(output(0) * std::sqrt(input.size()) == Catch::Approx(input.size()));
	for (int i = 1; i < output.size(); ++i) {
	  REQUIRE(output(i) == Catch::Approx(0.0).margin(1e-12));
	}
  }

  SECTION("Cosine input at DCT basis frequency") {
	// Create a cosine wave that matches the first DCT basis function
	Eigen::VectorXd input(8);
	for (int i = 0; i < 8; i++) {
	  input(i) = std::cos(std::numbers::pi * (2 * i + 1) * 1 / 16);
	}
	Eigen::VectorXd output = utils::transform::dct2(input);

	// Should have a single spike at position 1
	REQUIRE(output(1) == Catch::Approx(2.0));
	for (int i = 0; i < output.size(); ++i) {
	  if (i != 1) {
		REQUIRE(std::abs(output(i)) == Catch::Approx(0.0).margin(1e-12));
	  }
	}
  }

  SECTION("Known DCT values") {
	// Simple input with known DCT values
	Eigen::Vector4d input(4);
	input << 1.0, 2.0, 3.0, 4.0;

	Eigen::Vector4d output = utils::transform::dct2(input);

	// Known values computed from reference implementation
	REQUIRE(output(0) == Catch::Approx(5.0).margin(1e-6));
	REQUIRE(output(1) == Catch::Approx(-2.2304424973876635).margin(1e-6));
	REQUIRE(output(2) == Catch::Approx(0.0).margin(1e-6));
	REQUIRE(output(3) == Catch::Approx(-0.15851266778110726).margin(1e-6));
  }

  SECTION("Known DCT values - ODD") {
    // Simple input with known DCT values
    Eigen::VectorXd input(5);
    input << 1.0, 2.0, 3.0, 4.0, 5.0;

    Eigen::VectorXd output = utils::transform::dct2(input);

    // Known values computed from reference implementation
    REQUIRE(output(0) == Catch::Approx(6.708203932499369).margin(1e-6));
    REQUIRE(output(1) == Catch::Approx(-3.1494998889505514).margin(1e-6));
    REQUIRE(output(2) == Catch::Approx(0.0).margin(1e-6));
    REQUIRE(output(3) == Catch::Approx(-0.28399022782564654).margin(1e-6));
    REQUIRE(output(4) == Catch::Approx(0).margin(1e-6));

  }

  SECTION("Known DCT values - Complex Even") {
    // Simple input with known DCT values
    Eigen::Vector4cd input(1.0, 2.0, 3.0, 4.0);
    input *= {1.0, 1.0};

    Eigen::Vector4cd output = utils::transform::dct2(input);

    // Known values computed from reference implementation
    REQUIRE(output(0).real() == Catch::Approx(5.000000000000001).margin(1e-6));
    REQUIRE(output(1).real() == Catch::Approx(-2.2304424973876635).margin(1e-6));
    REQUIRE(output(2).real() == Catch::Approx(0.0).margin(1e-6));
    REQUIRE(output(3).real() == Catch::Approx(-0.15851266778110726).margin(1e-6));

    REQUIRE(output(0).imag() == Catch::Approx(5.000000000000001).margin(1e-6));
    REQUIRE(output(1).imag() == Catch::Approx(-2.2304424973876635).margin(1e-6));
    REQUIRE(output(2).imag() == Catch::Approx(0.0).margin(1e-6));
    REQUIRE(output(3).imag() == Catch::Approx(-0.15851266778110726).margin(1e-6));

  }

  SECTION("Known DCT values - Complex ODD") {
    // Simple input with known DCT values
    Eigen::VectorXcd input(5);
    input << 1.0, 2.0, 3.0, 4.0, 5.0;
    input *= {1.0, 1.0};

    Eigen::VectorXcd output = utils::transform::dct2(input);

    // Known values computed from reference implementation
    REQUIRE(output(0).real() == Catch::Approx(6.708203932499369).margin(1e-6));
    REQUIRE(output(1).real() == Catch::Approx(-3.1494998889505514).margin(1e-6));
    REQUIRE(output(2).real() == Catch::Approx(0.0).margin(1e-6));
    REQUIRE(output(3).real() == Catch::Approx(-0.28399022782564654).margin(1e-6));
    REQUIRE(output(4).real() == Catch::Approx(0).margin(1e-6));

    REQUIRE(output(0).imag() == Catch::Approx(6.708203932499369).margin(1e-6));
    REQUIRE(output(1).imag() == Catch::Approx(-3.1494998889505514).margin(1e-6));
    REQUIRE(output(2).imag() == Catch::Approx(0.0).margin(1e-6));
    REQUIRE(output(3).imag() == Catch::Approx(-0.28399022782564654).margin(1e-6));
    REQUIRE(output(4).imag() == Catch::Approx(0).margin(1e-6));

  }
}

TEST_CASE("DCT-III/IDCT identity property", "[dct][transform]") {
  SECTION("Zero vector") {
	Eigen::VectorXd const input = Eigen::VectorXd::Zero(8);
	Eigen::VectorXd const output = utils::transform::dct2(input);
	Eigen::VectorXd reconstructed = utils::transform::dct3(output);

	// DCT of all zeros should be all zeros
	std::ranges::for_each(reconstructed, [](auto elem) {
	  REQUIRE(elem == Catch::Approx(0.0).margin(1e-6));
	});
  }

  SECTION("Constant vector") {
	Eigen::VectorXd input = Eigen::VectorXd::Ones(16);
	Eigen::VectorXd output = utils::transform::dct2(input);
	Eigen::VectorXd reconstructed = utils::transform::dct3(output);

	// DCT of a constant vector should have only the first coefficient non-zero
	for (int i = 0; i < output.size(); ++i) {
	  REQUIRE(reconstructed(i) == Catch::Approx(1.0).margin(1e-6));
	}
  }

  SECTION("Known DCT values - Even") {
	// Simple input with known DCT values
	Eigen::VectorXd input(4);
	input << 1.0, 2.0, 3.0, 4.0;

	Eigen::VectorXd output = utils::transform::dct2(input);
	Eigen::VectorXd reconstructed = utils::transform::dct3(output);
	double error = (input - reconstructed).norm() / input.norm();

	REQUIRE(error == Catch::Approx(0.0).margin(1e-6));
  }

  SECTION("Known DCT values - Odd") {
    // Simple input with known DCT values
    Eigen::VectorXd input(5);
    input << 1.0, 2.0, 3.0, 4.0, 5.0;

    Eigen::VectorXd output = utils::transform::dct2(input);
    Eigen::VectorXd reconstructed = utils::transform::dct3(output);
    double error = (input - reconstructed).norm() / input.norm();

    REQUIRE(error == Catch::Approx(0.0).margin(1e-6));
  }

  SECTION("Random vector") {
	std::random_device dev;
	static std::mt19937 rng(dev());
	std::uniform_real_distribution<double> dist(-10.0, 10.0);

	std::array<size_t, 12> vec_sizes{2, 3, 4, 5, 8, 9, 16, 17, 32, 33, 64, 65};

	std::ranges::for_each(vec_sizes, [&dist](size_t vec_size) {
	  std::vector<double> input(vec_size);
	  std::ranges::generate(input, [&dist](){return dist(rng);});
	  auto input_vec = Eigen::Map<const Eigen::VectorXd>(input.data(), static_cast<Eigen::Index>(input.size()));
	  Eigen::VectorXd const dct_result = utils::transform::dct2(input_vec);
	  Eigen::VectorXd const reconstructed = utils::transform::dct3(dct_result);

	  auto const error = (reconstructed - input_vec).lpNorm<Eigen::Infinity>() / input_vec.norm();

	  REQUIRE( error == Catch::Approx(0.0).margin(1e-6));
	});
  }

  SECTION("Random vector - Complex") {
    std::random_device dev;
    static std::mt19937 rng(dev());
    std::uniform_real_distribution<double> dist(-10.0, 10.0);

    std::array<size_t, 12> vec_sizes{2, 3, 4, 5, 8, 9, 16, 17, 32, 33, 64, 65};

    std::ranges::for_each(vec_sizes, [&dist](size_t vec_size) {
      std::vector<std::complex<double>> input(vec_size);
      std::ranges::generate(input, [&dist]() -> std::complex<double> {return {dist(rng), dist(rng)};});
      auto const input_vec = Eigen::Map<const Eigen::VectorXcd>(input.data(), static_cast<Eigen::Index>(input.size()));
      Eigen::VectorXcd const dct_result = utils::transform::dct2(input_vec);
      Eigen::VectorXcd const reconstructed = utils::transform::dct3(dct_result);

      auto const error = (reconstructed - input_vec).lpNorm<Eigen::Infinity>() / input_vec.norm();

      REQUIRE( error == Catch::Approx(0.0).margin(1e-6));
    });
  }
}

TEST_CASE("DCT basis orthogonality", "[dct][transform]") {
  // Test if the DCT basis functions are orthogonal
  int N = GENERATE(31, 32);

  // Create matrix of DCT basis functions
  Eigen::MatrixXd basis(N, N);

  for (int k = 0; k < N; ++k) {
	for (int n = 0; n < N; ++n) {
	  double factor = (k == 0) ? 1.0 / std::sqrt(N) : std::sqrt(2.0 / N);
	  basis(n, k) =
		  factor * std::cos(std::numbers::pi * (2 * n + 1) * k / (2 * N));
	}
  }

  // Compute basis^T * basis, should be close to identity
  Eigen::MatrixXd gramMatrix = basis.transpose() * basis;

  // Check diagonal elements are close to 1
  for (int i = 0; i < N; ++i) {
	REQUIRE(gramMatrix(i, i) == Catch::Approx(1.0).margin(1e-12));
  }

  // Check off-diagonal elements are close to 0
  for (int i = 0; i < N; ++i) {
	for (int j = 0; j < N; ++j) {
	  if (i != j) {
		REQUIRE(std::abs(gramMatrix(i, j)) < 1e-12);
	  }
	}
  }
}

TEST_CASE("Edge cases for DCT", "[dct][transform]") {
  SECTION("Empty vector") {
	Eigen::VectorXd input(0);
	Eigen::VectorXd output = utils::transform::dct2(input);

	REQUIRE(output.size() == 0);
  }

  SECTION("Single element vector") {
	Eigen::VectorXd input(1);
	input(0) = 5.0;

	Eigen::VectorXd output = utils::transform::dct2(input);

	REQUIRE(output.size() == 1);
	REQUIRE(output(0) == Catch::Approx(5.0).margin(1e-6));
  }
}

TEST_CASE("Different scalar types for DCT", "[dct][transform]") {
  SECTION("Float type") {
	Eigen::VectorXf input(4);
	input << 1.0f, 2.0f, 3.0f, 4.0f;

	Eigen::VectorXf output = utils::transform::dct2(input);

	// Check first coefficient as a simple test
	REQUIRE(output(0) == Catch::Approx(5.0f).epsilon(0.01));
  }
}

// Optional: If using CMake CTest with labels
TEST_CASE("Very large DCT", "[dct][transform][large]") {
  // Test with a very large vector
  constexpr int size = 1 << 16;  // 65536
  Eigen::VectorXd input = Eigen::VectorXd::Random(size);

  // Apply DCT followed by IDCT
  Eigen::VectorXd dct_result = utils::transform::dct2(input);
  Eigen::VectorXd reconstructed = utils::transform::dct3(dct_result);

  // Check reconstruction error
  double error = (reconstructed - input).lpNorm<Eigen::Infinity>() / input.norm();
  REQUIRE(error == Catch::Approx(0.0).margin(1e-6));
}
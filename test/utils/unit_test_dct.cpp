//
// Created by Erich Essmann on 20/03/2025.
//
//
// Created by Erich Essmann on 20/03/2025.
//
#include "config/eigen.hpp"
#include "dct.hpp"  // Include your DCT implementation

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <numbers>
#include <Eigen/Dense>
#include <vector>
#include <random>

using Catch::Matchers::WithinRel;

TEST_CASE("DCT-II of simple inputs", "[dct][transform]") {
    SECTION("Zero vector") {
        Eigen::VectorXd input = Eigen::VectorXd::Zero(8);
        Eigen::VectorXd output = utils::transform::dct2(input);

        // DCT of all zeros should be all zeros
        REQUIRE(output.isZero());
    }

    SECTION("Constant vector") {
        Eigen::VectorXd input = Eigen::VectorXd::Ones(8);
        Eigen::VectorXd output = utils::transform::dct2(input);

        // DCT of a constant vector should have only the first coefficient non-zero
        REQUIRE(output(0) != Catch::Approx(0.0));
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
        REQUIRE(output(1) == Catch::Approx(1.0).epsilon(0.01));
        for (int i = 0; i < output.size(); ++i) {
            if (i != 1) {
                REQUIRE(std::abs(output(i)) == Catch::Approx(0.0).margin(1e-12));
            }
        }
    }

    SECTION("Known DCT values") {
        // Simple input with known DCT values
        Eigen::VectorXd input(4);
        input << 1.0, 2.0, 3.0, 4.0;

        Eigen::VectorXd output = utils::transform::dct2(input);

        // Known values computed from reference implementation
        REQUIRE(output(0) == Catch::Approx(5.0).epsilon(0.01));
        REQUIRE(output(1) == Catch::Approx(-1.366).epsilon(0.01));
        REQUIRE(output(2) == Catch::Approx(0.0).margin(1e-12));
        REQUIRE(output(3) == Catch::Approx(-0.2207).epsilon(0.01));
    }
}

TEST_CASE("DCT-III/IDCT identity property", "[dct][transform]") {
    SECTION("Random vector") {
        std::mt19937 rng(42); // Fixed seed for reproducibility
        std::uniform_real_distribution<double> dist(-10.0, 10.0);

        // Create vectors of different sizes to test
        for (int size : {1, 2, 4, 8, 16, 32, 64}) {
            Eigen::VectorXd input(size);
            for (int i = 0; i < size; ++i) {
                input(i) = dist(rng);
            }

            // Apply DCT followed by IDCT
            Eigen::VectorXd dct_result = utils::transform::dct2(input);
            Eigen::VectorXd reconstructed = utils::transform::idct2(dct_result);

            // Check that we get back the original values
            for (int i = 0; i < size; ++i) {
                REQUIRE_THAT(reconstructed(i), WithinRel(input(i), 1e-10));
            }
        }
    }
}

TEST_CASE("DCT basis orthogonality", "[dct][transform]") {
    // Test if the DCT basis functions are orthogonal
    int N = 16;

    // Create matrix of DCT basis functions
    Eigen::MatrixXd basis(N, N);

    for (int k = 0; k < N; ++k) {
        for (int n = 0; n < N; ++n) {
            double factor = (k == 0) ? 1.0 / std::sqrt(N) : std::sqrt(2.0 / N);
            basis(n, k) = factor * std::cos(std::numbers::pi * (2 * n + 1) * k / (2 * N));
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
        REQUIRE(output(0) == Catch::Approx(5.0).epsilon(0.01));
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
    constexpr int size = 1 << 16; // 65536
    Eigen::VectorXd input = Eigen::VectorXd::Random(size);

    // Apply DCT followed by IDCT
    Eigen::VectorXd dct_result = utils::transform::dct2(input);
    Eigen::VectorXd reconstructed = utils::transform::idct2(dct_result);

    // Check reconstruction error
    double error = (input - reconstructed).norm() / input.norm();
    REQUIRE(error < 1e-10);
}
//
// Created by erich on 3/7/25.
//

#include "config/eigen.hpp"
#include "qsvt.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <complex>
#include <random>
#include <Eigen/Eigen>
#include <fmt/base.h>
#include <quest.h>

#include "utilities.hpp"
#include "formatter.hpp"

namespace {
    // Helper for generating random matrices
    template <typename Scalar>
    Eigen::Matrix<Scalar, Eigen::Dynamic, Eigen::Dynamic> random_matrix(int rows, int cols) {
        static std::mt19937 gen(42); // Fixed seed for reproducibility
        std::uniform_real_distribution<double> dist(-1.0, 1.0);

        Eigen::Matrix<Scalar, Eigen::Dynamic, Eigen::Dynamic> result(rows, cols);

        if constexpr (std::is_same_v<Scalar, std::complex<double>>) {
            // Complex matrix
            for (int i = 0; i < rows; ++i) {
                for (int j = 0; j < cols; ++j) {
                    result(i, j) = std::complex<double>(dist(gen), dist(gen));
                }
            }
        } else {
            // Real matrix
            for (int i = 0; i < rows; ++i) {
                for (int j = 0; j < cols; ++j) {
                    result(i, j) = dist(gen);
                }
            }
        }

        return result;
    }

    // Helper for generating random Hermitian matrices
    Eigen::MatrixXcd random_hermitian_matrix(int size) {
        auto matrix = random_matrix<std::complex<double>>(size, size);
        return 0.5 * (matrix + matrix.adjoint());
    }

    // Generate some QSP angle pairs for testing
    std::vector<std::pair<double, double>> generate_test_angles(int num_angles) {
        static std::mt19937 gen(42); // Fixed seed for reproducibility
        std::uniform_real_distribution<double> dist(0.0, 2.0 * M_PI);

        std::vector<std::pair<double, double>> angles;
        angles.reserve(static_cast<std::size_t>(num_angles));

        for (int i = 0; i < num_angles; ++i) {
            angles.emplace_back(dist(gen), dist(gen));
        }

        return angles;
    }
}

TEST_CASE("QSVT Circuit Construction", "[qsvt][circuit]") {
    constexpr int matrix_size = 4; // 2^2
    constexpr int num_angles = 3;  // 3 angle pairs

    SECTION("Hermitian Matrix") {
        auto hermitian_matrix = random_hermitian_matrix(matrix_size);
        auto angles = generate_test_angles(num_angles);

        auto circuit_opt = qsvt_tools::create_gqsvt_circuit(hermitian_matrix, angles);
        REQUIRE(circuit_opt.has_value());
        REQUIRE(circuit_opt->size() == 7);
    }

    SECTION("Non-Hermitian Matrix") {
        auto non_hermitian_matrix = qsvt_tools::encoding::pad_matrix_to_power_of_2(random_matrix<std::complex<double>>(matrix_size, matrix_size));
        auto angles = generate_test_angles(num_angles);

        auto circuit_opt = qsvt_tools::create_gqsvt_circuit(non_hermitian_matrix, angles);
        REQUIRE(circuit_opt.has_value());

        REQUIRE(circuit_opt->size() == 15);
    }

    SECTION("Rectangular Matrix") {
        Eigen::MatrixXcd rectangular_matrix = qsvt_tools::encoding::pad_matrix_to_power_of_2(random_matrix<std::complex<double>>(matrix_size, matrix_size*2));
      fmt::println("matrix:\n{}", rectangular_matrix);
        CHECK(utils::matrix::is_power_of_2(rectangular_matrix.rows()));
      CHECK(utils::matrix::is_power_of_2(rectangular_matrix.cols()));

        auto angles = generate_test_angles(num_angles);

        auto circuit_opt = qsvt_tools::create_gqsvt_circuit(rectangular_matrix, angles);
        REQUIRE(circuit_opt.has_value());

        // Circuit size should be the same as for square matrices
        REQUIRE(circuit_opt->size() == 15);
    }
}

TEST_CASE("QSVT Circuit Application", "[qsvt][circuit][apply]") {
    constexpr int matrix_size = 4; // 2^2
    constexpr int num_angles = 2;  // 2 angle pairs
    constexpr int num_qubits = 5;  // 2 ancilla + 3 data qubits

    auto hermitian_matrix = random_hermitian_matrix(matrix_size);
    auto angles = generate_test_angles(num_angles);

    // Create a quantum register
    Qureg qureg = createQureg(num_qubits);

    // Initialize to |0...0⟩
    initZeroState(qureg);

    SECTION("Direct Circuit Application") {
        auto circuit_opt = qsvt_tools::create_gqsvt_circuit(hermitian_matrix, angles);
        REQUIRE(circuit_opt.has_value());

        // Apply the circuit
        circuit_opt->apply(qureg);

        // We cannot easily verify the exact output state, but we can check it's no longer |0...0⟩
        // by measuring some qubits
        REQUIRE(calcProbOfQubitOutcome(qureg, 0, 0) != Catch::Approx(1.0));
    }

    SECTION("Simplified API Application") {
        // Apply QSVT using simplified API
        bool success = qsvt_tools::apply_gqsvt(qureg, hermitian_matrix, angles);
        REQUIRE(success);

        // Check the state changed
        REQUIRE(calcProbOfQubitOutcome(qureg, 0, 0) != Catch::Approx(1.0));
    }

    // Clean up
    destroyQureg(qureg);
}
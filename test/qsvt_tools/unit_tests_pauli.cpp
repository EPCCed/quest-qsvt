//
// Created by Erich Essmann on 25/03/2025.
//

#include "config/eigen.hpp"
#include "pauli_decomposer.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <complex>
#include <Eigen/Dense>
#include <format>
#include <numbers>
#include <print>
#include <random>


using Eigen::MatrixXcd;
using std::complex;
using namespace qsvt_tools::pauli;
using Catch::Approx;

namespace {
// Helper for generating random matrices
MatrixXcd generateRandomMatrix(int size) {
	static std::mt19937_64 rng(42);  // Fixed seed for reproducibility
	std::uniform_real_distribution<double> dist(-1.0, 1.0);

	MatrixXcd matrix(size, size);
	for (int i = 0; i < size; ++i) {
		for (int j = 0; j < size; ++j) {
			matrix(i, j) = complex<double>(dist(rng), dist(rng));
		}
	}

	return matrix;
}

// Helper to verify decomposition is correct by reconstructing the matrix
MatrixXcd reconstructMatrix(Eigen::VectorXcd const& coeffs,
                            uint8_t num_qubits) {
	int dim = 1 << num_qubits;
	MatrixXcd result = MatrixXcd::Zero(dim, dim);

	for (Eigen::Index n = 0; n < coeffs.size(); ++n) {
		if (std::abs(coeffs(n)) < 1e-10)
			continue;

		// Construct the Pauli tensor product matrix
		MatrixXcd pauliMatrix = MatrixXcd::Identity(1, 1);

		for (uint8_t q = 0; q < num_qubits; ++q) {
			uint8_t const flag = get_pauli_flag(static_cast<uint64_t>(n), q);

			// The Pauli matrices are already in Eigen format
			MatrixXcd const& pauliOp = PAULI_MATRICES[flag];

			// Kronecker product with the accumulated tensor
			int currentSize = static_cast<int>(pauliMatrix.rows());
			MatrixXcd expanded(currentSize * 2, currentSize * 2);

			for (int i = 0; i < 2; ++i) {
				for (int j = 0; j < 2; ++j) {
					expanded.block(i * currentSize, j * currentSize, currentSize,
					               currentSize) = pauliOp(i, j) * pauliMatrix;
				}
			}

			pauliMatrix = expanded;
		}

		// Add this Pauli component to the result
		result += coeffs(n) * pauliMatrix;
	}

	return result;
}
}  // anonymous namespace

TEST_CASE("Basic Pauli decomposition functions", "[unit][pauli]") {
	SECTION("Gray code and changed bit") {
		REQUIRE(get_gray_code(0) == 0);
		REQUIRE(get_gray_code(1) == 1);
		REQUIRE(get_gray_code(2) == 3);
		REQUIRE(get_gray_code(3) == 2);
		REQUIRE(get_gray_code(4) == 6);

		REQUIRE(get_changed_bit(1, 3) == 1);  // 01 vs 11, bit 1 changed
		REQUIRE(get_changed_bit(3, 2) == 0);  // 11 vs 10, bit 0 changed
	}

	SECTION("Pauli flag and mask") {
		// pauli_index = 0b00011011 (27 decimal)
		// represents Z-Y-X-I from right to left (little-endian)
		uint64_t pauli_index = 27;

		REQUIRE(get_pauli_flag(pauli_index, 0) == 3);  // Z (11 binary)
		REQUIRE(get_pauli_flag(pauli_index, 1) == 2);  // Y (10 binary)
		REQUIRE(get_pauli_flag(pauli_index, 2) == 1);  // X (01 binary)
		REQUIRE(get_pauli_flag(pauli_index, 3) == 0);  // I (00 binary)

		// Mask should show positions of X and Y
		uint64_t mask = get_mask_of_xy(pauli_index, 4);
		REQUIRE(mask == 0b0110);  // Bits 1 and 2 are X or Y
	}
}

TEST_CASE("Pauli decomposition for simple matrices", "[unit][pauli]") {
	SECTION("Identity matrix") {
		MatrixXcd identity = MatrixXcd::Identity(2, 2);
		Eigen::VectorXcd coeffs = decompose_matrix_to_pauli(identity);

		REQUIRE(coeffs.size() == 4);
		REQUIRE(std::abs(coeffs(0)) == Approx(1.0));  // I component
		REQUIRE(std::abs(coeffs(1)) == Approx(0));    // X component
		REQUIRE(std::abs(coeffs(2)) == Approx(0));    // Y component
		REQUIRE(std::abs(coeffs(3)) == Approx(0));    // Z component
	}

	SECTION("Pauli X matrix") {
		MatrixXcd x_matrix(2, 2);
		x_matrix << 0, 1, 1, 0;

		Eigen::VectorXcd coeffs = decompose_matrix_to_pauli(x_matrix);

		REQUIRE(coeffs.size() == 4);
		REQUIRE(std::abs(coeffs(0)) == Approx(0));    // I component
		REQUIRE(std::abs(coeffs(1)) == Approx(1.0));  // X component
		REQUIRE(std::abs(coeffs(2)) == Approx(0));    // Y component
		REQUIRE(std::abs(coeffs(3)) == Approx(0));    // Z component
	}

	SECTION("Hadamard matrix") {
		MatrixXcd h_matrix(2, 2);
		constexpr double inv_sqrt2 = 1.0 / std::numbers::sqrt2;
		h_matrix << inv_sqrt2, inv_sqrt2, inv_sqrt2, -inv_sqrt2;

		Eigen::VectorXcd coeffs = decompose_matrix_to_pauli(h_matrix);

		REQUIRE(coeffs.size() == 4);
		REQUIRE(std::abs(coeffs(0)) == Approx(0));          // I component
		REQUIRE(std::abs(coeffs(1)) == Approx(inv_sqrt2));  // X component
		REQUIRE(std::abs(coeffs(2)) == Approx(0));          // Y component
		REQUIRE(std::abs(coeffs(3)) == Approx(inv_sqrt2));  // Z component
	}
}

TEST_CASE("Random matrix decomposition and reconstruction", "[unit][pauli]") {
	// Test with different numbers of qubits
	for (uint8_t num_qubits = 1; num_qubits <= 6; ++num_qubits) {
		int dim = 1 << num_qubits;

		// Generate a random matrix
		MatrixXcd matrix = generateRandomMatrix(dim);

		// Decompose matrix to Pauli coefficients
		Eigen::VectorXcd const coeffs = decompose_matrix_to_pauli(matrix);

		// Verify size of coefficient vector
		REQUIRE(coeffs.size() ==
		        static_cast<Eigen::Index>(
								1ULL << static_cast<uint64_t>(2 * num_qubits)));

		// Reconstruct the matrix from Pauli coefficients
		MatrixXcd reconstructed = reconstructMatrix(coeffs, num_qubits);

		// Verify the reconstructed matrix matches the original
		for (int i = 0; i < dim; ++i) {
			for (int j = 0; j < dim; ++j) {
				REQUIRE(reconstructed(i, j).real() == Approx(matrix(i, j).real()));
				REQUIRE(reconstructed(i, j).imag() == Approx(matrix(i, j).imag()));
			}
		}
	}
}
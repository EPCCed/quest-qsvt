//
// Created by Erich Essmann on 31/03/2025.
//
#include "compatibility.hpp"
#include "config/eigen.hpp"

#include <quest.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <complex>
#include <Eigen/Eigen>
#include <fmt/base.h>
#include <numbers>
#include <random>
#include <vector>

namespace {
// Helper for generating random matrices
Eigen::MatrixXcd random_hermitian_matrix(int size) {
  static std::mt19937 gen(42);  // Fixed seed for reproducibility
  std::uniform_real_distribution<double> dist(-1.0, 1.0);

  Eigen::MatrixXcd matrix = Eigen::MatrixXcd::Zero(size, size);
  for (int i = 0; i < size; ++i) {
	for (int j = 0; j <= i; ++j) {
	  std::complex<double> val(dist(gen), dist(gen));
	  if (i == j) {
		// Make diagonal elements real for a Hermitian matrix
		matrix(i, i) = val.real();
	  } else {
		matrix(i, j) = val;
		matrix(j, i) = std::conj(val);
	  }
	}
  }
  return matrix;
}
}  // namespace

TEST_CASE("QSVT Phase Angle Conversion", "[qsvt][compatibility]") {
  // Sample QSVT phases similar to what QSPPACK might output
  std::vector<double> qsvt_phases = {0.1, 0.2, 0.3, 0.4, 0.5};

  // Convert to GQSVT angles
  auto gqsvt_angles = qsvt_tools::convert_qsvt_to_gqsvt_angles(qsvt_phases);

  REQUIRE(gqsvt_angles.size() == qsvt_phases.size());

  // Check that each theta is π/2 and phi matches the original phase
  for (size_t i = 0; i < gqsvt_angles.size(); ++i) {
	REQUIRE(gqsvt_angles[i].first == Catch::Approx(std::numbers::pi / 2.0));
	REQUIRE(gqsvt_angles[i].second == Catch::Approx(qsvt_phases[i]));
  }
}

TEST_CASE("QSVT Circuit Creation with QSPPACK Phases",
		  "[qsvt][compatibility][circuit]") {
  using std::numbers::pi;
  constexpr int matrix_size = 4;  // 2^2
  constexpr size_t num_phases = 3;   // 3 phases

  // Create a Hermitian test matrix
  auto matrix = random_hermitian_matrix(matrix_size);

  // Sample QSVT phases similar to what QSPPACK might output
  std::vector<double> qsvt_phases(num_phases);
  for (size_t i = 0; i < num_phases; ++i) {
	qsvt_phases[i] = i * pi / num_phases;
  }

  // Create QSVT circuit from phases
  auto circuit_opt = qsvt_tools::create_qsvt_circuit(matrix, qsvt_phases);
  REQUIRE(circuit_opt.has_value());

  // The internals of this are already tested in the GQSVT tests,
  // so just check that we got a valid circuit of expected size
  auto& circuit = *circuit_opt;

  // Expected size:
  // - First R gate
  // - For each remaining phase (num_phases-1): reflection + U + reflection + U†
  // + R gate
  REQUIRE(circuit.size() == 1 + 5 * (num_phases - 1));
}

TEST_CASE("QSVT Application with QSPPACK Phases",
		  "[qsvt][compatibility][apply]") {
  using std::numbers::pi;
  constexpr int matrix_size = 2;  // 2^2
  constexpr int num_qubits = 3;   // 1 ancilla + 2 data qubits
  const std::vector qsvt_phases = {0.1, 0.2, 0.3, 0.4, 0.5};

  // Create a Hermitian test matrix
  auto matrix = random_hermitian_matrix(matrix_size);

  // Create quantum register
  Qureg qureg = createQureg(num_qubits);

  SECTION("Direct Circuit Application") {
	initZeroState(qureg);

	// Apply QSVT directly
	bool const success = qsvt_tools::apply_qsvt(qureg, matrix, qsvt_phases);
	REQUIRE(success);

	// Check that the state changed (not a rigorous check, but ensures something
	// happened)
	REQUIRE(calcProbOfQubitOutcome(qureg, 0, 0) != Catch::Approx(1.0));
  }

  // Clean up
  destroyQureg(qureg);
}
//
// Created by Erich Essmann on 31/03/2025.
//
#include "compatibility.hpp"
#include "config/eigen.hpp"
#include "qsvt.hpp"

#include <fmt/base.h>
#include <quest.h>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <complex>
#include <Eigen/Eigen>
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
  constexpr int matrix_size = 4;    // 2^2
  constexpr size_t num_phases = 3;  // 3 phases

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

  // Expected size for Hermitian matrices:
  // - First R gate
  // - For each remaining phase (num_phases-1): reflection + U + R gate
  REQUIRE(circuit.size() == 1 + 3 * (num_phases - 1));

  SECTION("Circuit Matches GQSVT") {
	auto angles = qsvt_tools::convert_qsvt_to_gqsvt_angles(qsvt_phases);
	auto gqsvt_circuit_opt = qsvt_tools::create_gqsvt_circuit(matrix, angles);
	REQUIRE(gqsvt_circuit_opt.has_value());
	REQUIRE(circuit.to_string() == gqsvt_circuit_opt->to_string());
  }

  SECTION("Lambda Shift Changes Circuit") {
	double lambda = pi / 3.0;
	auto shifted_opt =
		qsvt_tools::create_qsvt_circuit(matrix, qsvt_phases, lambda);
	REQUIRE(shifted_opt.has_value());
	REQUIRE(circuit.to_string() != shifted_opt->to_string());
  }
}

TEST_CASE("QSVT Application with QSPPACK Phases",
		  "[qsvt][compatibility][apply]") {
  using std::numbers::pi;
  constexpr int matrix_size = 2;  // 2^2
  constexpr int num_qubits = 4;   // 2 ancillas + 2 data qubits
  std::vector const qsvt_phases = {0.1, 0.2, 0.3, 0.4, 0.5};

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

  SECTION("Matches GQSVT Application") {
	initZeroState(qureg);
	Qureg ref = createQureg(num_qubits);
	initZeroState(ref);

	bool success_compat = qsvt_tools::apply_qsvt(qureg, matrix, qsvt_phases);
	auto angles = qsvt_tools::convert_qsvt_to_gqsvt_angles(qsvt_phases);
	bool success_gqsvt = qsvt_tools::apply_gqsvt(ref, matrix, angles);

	REQUIRE(success_compat);
	REQUIRE(success_gqsvt);

	auto amps = getQuregAmps(qureg, 0, qureg.numAmps);
	auto amps2 = getQuregAmps(ref, 0, ref.numAmps);
	REQUIRE(amps.size() == amps2.size());
	for (size_t i = 0; i < amps.size(); ++i) {
	  REQUIRE(std::abs(amps[i] - amps2[i]) < 1e-12);
	}

	destroyQureg(ref);
  }

  SECTION("Lambda Shift Application") {
        initZeroState(qureg);
        bool success = qsvt_tools::apply_qsvt(qureg, matrix, qsvt_phases, pi / 4.0);
        REQUIRE(success);
  }

  SECTION("Identity Matrix Transformation") {
        initZeroState(qureg);

        // Prepare the GQSP ancilla in |+⟩
        applyHadamard(qureg, 0);

        // Use an explicit identity matrix
        Eigen::MatrixXcd identity = Eigen::MatrixXcd::Identity(matrix_size, matrix_size);

        bool success = qsvt_tools::apply_qsvt(qureg, identity, qsvt_phases);
        REQUIRE(success);

        // Compute expected single-qubit transformation on the ancilla
        Eigen::Matrix2cd Z = Eigen::Matrix2cd::Identity();
        Z(0, 0) = -1.0;

        Eigen::Matrix2cd total =
                qsvt_tools::gates::qubit_r_gate_matrix(pi / 2.0, qsvt_phases[0]);
        for (size_t i = 1; i < qsvt_phases.size(); ++i) {
          total = qsvt_tools::gates::qubit_r_gate_matrix(pi / 2.0, qsvt_phases[i]) * Z * total;
        }

        Eigen::Vector2cd init_vec;
        init_vec << 1.0 / std::sqrt(2.0), 1.0 / std::sqrt(2.0);
        Eigen::Vector2cd expected = total * init_vec;

        auto amps = getQuregAmps(qureg, 0, qureg.numAmps);
        REQUIRE(std::abs(amps[0] - expected[0]) < 1e-12);
        REQUIRE(std::abs(amps[1] - expected[1]) < 1e-12);
        for (size_t i = 2; i < amps.size(); ++i) {
          REQUIRE(std::abs(amps[i]) < 1e-12);
        }
  }

  // Clean up
  destroyQureg(qureg);
}


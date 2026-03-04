//
// Created by Erich Essmann on 31/03/2025.
//
#include "compatibility.hpp"
#include "config/eigen.hpp"
#include "qsvt.hpp"
#include "test_helpers.hpp"

#include <quest.h>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>
#include <cmath>
#include <complex>
#include <Eigen/Eigen>
#include <numbers>
#include <ranges>
#include <vector>

namespace {
constexpr double kTol = 1e-12;

auto random_hermitian_matrix(int size) -> Eigen::MatrixXcd {
	static auto rng = test::support::make_rng(42U);
	return test::support::random_hermitian_matrix(size, rng);
}
}  // namespace

TEST_CASE("QSVT Phase Angle Conversion", "[unit][qsvt][compatibility]") {
	// Sample QSVT phases similar to what QSPPACK might output
	std::vector<double> qsvt_phases = {0.1, 0.2, 0.3, 0.4, 0.5};

	// Convert to GQSVT angles
	auto gqsvt_angles = qsvt_tools::qsvt_to_gqsvt_angles(qsvt_phases);

	REQUIRE(gqsvt_angles.size() == qsvt_phases.size());

	std::vector<double> theta(gqsvt_angles.size());
	std::vector<double> phi(gqsvt_angles.size());
	std::ranges::transform(gqsvt_angles,
	                       theta.begin(),
	                       [](auto const& angle) { return angle.first; });
	std::ranges::transform(gqsvt_angles,
	                       phi.begin(),
	                       [](auto const& angle) { return angle.second; });

	auto const expected_theta =
			std::vector<double>(gqsvt_angles.size(), std::numbers::pi / 2.0);
	REQUIRE_THAT(test::support::range_abs_diffs(theta, expected_theta),
	             Catch::Matchers::AllMatch(Catch::Matchers::WithinAbs(0.0, kTol)));
	REQUIRE_THAT(test::support::range_abs_diffs(phi, qsvt_phases),
	             Catch::Matchers::AllMatch(Catch::Matchers::WithinAbs(0.0, kTol)));
}

TEST_CASE("QSVT Circuit Creation with QSPPACK Phases",
          "[unit][qsvt][compatibility][circuit]") {
	using std::numbers::pi;
	constexpr int matrix_size = 4;    // 2^2
	constexpr size_t num_phases = 3;  // 3 phases

	// Create a Hermitian test matrix
	auto matrix = random_hermitian_matrix(matrix_size);

	// Sample QSVT phases similar to what QSPPACK might output
	std::vector<double> qsvt_phases(num_phases);
	for (size_t i = 0; i < num_phases; ++i) {
		qsvt_phases[i] = static_cast<double>(i) * pi / num_phases;
	}

	// Create QSVT circuit from phases
	auto circuit_opt = qsvt_tools::create_qsvt_circuit(matrix, qsvt_phases);
	REQUIRE(circuit_opt.has_value());

	// The internals of this are already tested in the GQSVT tests,
	// so just check that we got a valid circuit of expected size
	auto& circuit = *circuit_opt;

	// Current GQSVT builder emits:
	// - First R gate
	// - For each remaining phase: controlled (R_{\bar{Pi}} \bar{U}) + R gate
	REQUIRE(circuit.size() == 1 + 2 * (num_phases - 1));

	SECTION("Circuit Matches GQSVT") {
		auto angles = qsvt_tools::qsvt_to_gqsvt_angles(qsvt_phases);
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
          "[unit][qsvt][compatibility][apply]") {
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
		auto const zero_prob = calcProbOfQubitOutcome(qureg, 0, 0);
		REQUIRE_FALSE(Catch::Matchers::WithinAbs(1.0, kTol).match(zero_prob));
	}

	SECTION("Matches GQSVT Application") {
		initZeroState(qureg);
		Qureg ref = createQureg(num_qubits);
		initZeroState(ref);

		bool success_compat = qsvt_tools::apply_qsvt(qureg, matrix, qsvt_phases);
		auto angles = qsvt_tools::qsvt_to_gqsvt_angles(qsvt_phases);
		bool success_gqsvt =
				qsvt_tools::apply_gqsvt(ref, matrix, angles, 0.0,
				                        qsvt_tools::GQSVTPostselection::None);

		REQUIRE(success_compat);
		REQUIRE(success_gqsvt);

		auto amps = getQuregAmps(qureg, 0, qureg.numAmps);
		auto amps2 = getQuregAmps(ref, 0, ref.numAmps);
		REQUIRE(amps.size() == amps2.size());
		REQUIRE_THAT(test::support::range_abs_diffs(amps, amps2),
		             Catch::Matchers::AllMatch(Catch::Matchers::WithinAbs(0.0, kTol)));

		destroyQureg(ref);
	}

	SECTION("Lambda Shift Application") {
		initZeroState(qureg);
		bool success = qsvt_tools::apply_qsvt(qureg, matrix, qsvt_phases, pi / 4.0);
		REQUIRE(success);
	}

	SECTION("Postselection argument is forwarded") {
		initZeroState(qureg);
		bool success_none =
				qsvt_tools::apply_qsvt(qureg, matrix, qsvt_phases, 0.0,
				                       qsvt_tools::GQSVTPostselection::None);
		REQUIRE(success_none);

		initZeroState(qureg);
		bool success_odd =
				qsvt_tools::apply_qsvt(qureg, matrix, qsvt_phases, 0.0,
				                       qsvt_tools::GQSVTPostselection::Odd);
		REQUIRE_FALSE(success_odd);
	}

	SECTION("Identity Matrix Transformation") {
		initZeroState(qureg);

		// Prepare the GQSP ancilla in |+⟩
		applyHadamard(qureg, 0);

		// Use an explicit identity matrix
		Eigen::MatrixXcd identity =
				Eigen::MatrixXcd::Identity(matrix_size, matrix_size);

		bool success = qsvt_tools::apply_qsvt(qureg, identity, qsvt_phases);
		REQUIRE(success);

		// Compute expected single-qubit transformation on the ancilla
		Eigen::Matrix2cd Z = Eigen::Matrix2cd::Identity();
		Z(0, 0) = -1.0;

		Eigen::Matrix2cd total =
				qsvt_tools::gates::qubit_r_gate_matrix(pi / 2.0, qsvt_phases[0]);
		for (size_t i = 1; i < qsvt_phases.size(); ++i) {
			total = qsvt_tools::gates::qubit_r_gate_matrix(pi / 2.0, qsvt_phases[i]) *
			        Z * total;
		}

		Eigen::Vector2cd init_vec;
		init_vec << 1.0 / std::sqrt(2.0), 1.0 / std::sqrt(2.0);
		Eigen::Vector2cd expected = total * init_vec;

		auto amps = getQuregAmps(qureg, 0, qureg.numAmps);
		std::vector<std::complex<double>> const expected_ancilla{
				expected(0), expected(1)};
		std::vector<std::complex<double>> const actual_ancilla{amps[0], amps[1]};
		REQUIRE_THAT(
				test::support::range_abs_diffs(actual_ancilla, expected_ancilla),
				Catch::Matchers::AllMatch(Catch::Matchers::WithinAbs(0.0, kTol)));

		auto const tail = amps | std::views::drop(2);
		REQUIRE_THAT(test::support::range_abs_values(tail),
		             Catch::Matchers::AllMatch(Catch::Matchers::WithinAbs(0.0, kTol)));
	}

	// Clean up
	destroyQureg(qureg);
}

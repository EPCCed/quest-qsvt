//
// Created by Erich Essmann on 31/03/2025.
//
#include "config/eigen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>
#include <Eigen/Eigen>

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>
#include <numeric>
#include <optional>
#include <ranges>
#include <vector>

import quest;
import quest.test.support;
import qsvt.tools;

using namespace quest;

namespace {
auto random_hermitian_matrix(int size) -> Eigen::MatrixXcd {
	static auto rng = test::support::make_rng(42U);
	return test::support::random_hermitian_matrix(size, rng);
}

auto wx_to_runtime_phases(std::vector<double> const& phases) -> std::vector<double> {
	std::vector<double> shifted = phases;
	if (shifted.empty()) {
		return shifted;
	}
	shifted.front() -= std::numbers::pi / 4.0;
	if (shifted.size() == 1U) {
		shifted.front() -= std::numbers::pi / 4.0;
		return shifted;
	}
	for (std::size_t idx = 1; idx + 1 < shifted.size(); ++idx) {
		shifted[idx] -= std::numbers::pi / 2.0;
	}
	shifted.back() -= std::numbers::pi / 4.0;
	return shifted;
}

auto wx_runtime_controls(std::vector<double> const& phases)
		-> std::vector<Eigen::Matrix2cd> {
	auto const shifted = wx_to_runtime_phases(phases);
	std::vector<Eigen::Matrix2cd> controls;
	controls.reserve(shifted.size());
	for (double const phase : shifted) {
		controls.push_back(
				qsvt_tools::gates::qubit_r_gate_matrix(std::numbers::pi / 2.0, phase));
	}
	return controls;
}
}  // namespace

TEST_CASE("QSVT Circuit Creation with QSPPACK Phases",
          "[unit][qsvt][standard-qsvt][circuit]") {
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
	REQUIRE(circuit_opt);

	// The internals of this are already tested in the GQSVT tests,
	// so just check that we got a valid classic circuit of expected size.
	auto& circuit = *circuit_opt;

	// The public standard-QSVT wrapper builds the real-part standard-QSVT
	// block-encoding, so it contains the native phased alternating sequence plus
	// the control/readout scaffold.
	REQUIRE(circuit.size() > 2 * num_phases - 1);

	SECTION("Circuit Differs From GQSVT Construction") {
		auto const controls = wx_runtime_controls(qsvt_phases);
		auto gqsvt_circuit_opt = qsvt_tools::create_gqsvt_circuit(matrix, controls);
		REQUIRE(gqsvt_circuit_opt);
		REQUIRE(circuit.to_string() != gqsvt_circuit_opt->to_string());
	}

	SECTION("Lambda Shift Changes Action") {
		double lambda = pi / 3.0;
		auto shifted_opt =
				qsvt_tools::create_qsvt_circuit(matrix, qsvt_phases, lambda);
		REQUIRE(shifted_opt);

		Qureg ref = createQureg(4);
		Qureg shifted = createQureg(4);
		initZeroState(ref);
		initZeroState(shifted);
		circuit.apply(ref);
		shifted_opt->apply(shifted);
		auto const ref_amps = getQuregAmps(ref, 0, ref.numAmps);
		auto const shifted_amps = getQuregAmps(shifted, 0, shifted.numAmps);
		auto const diffs = test::support::range_abs_diffs(ref_amps, shifted_amps);
		REQUIRE(std::ranges::any_of(diffs, [](double diff) { return diff > 1e-6; }));
		destroyQureg(ref);
		destroyQureg(shifted);
	}
}

TEST_CASE("QSVT Application with QSPPACK Phases",
          "[unit][qsvt][standard-qsvt][apply]") {
	constexpr int matrix_size = 2;
	constexpr int num_qubits = 3;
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

		auto const amps = getQuregAmps(qureg, 0, qureg.numAmps);
		REQUIRE(std::ranges::any_of(
				amps | std::views::drop(1),
				[](std::complex<double> amp) { return std::abs(amp) > 1e-10; }));
	}

	SECTION("Lambda Shift Application") {
		initZeroState(qureg);
		bool success = qsvt_tools::apply_qsvt(qureg, matrix, qsvt_phases, 0.25);
		REQUIRE(success);
	}

	SECTION("Postselection other than none is rejected") {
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

		Eigen::MatrixXcd identity =
				Eigen::MatrixXcd::Identity(matrix_size, matrix_size);

		bool success = qsvt_tools::apply_qsvt(qureg, identity, qsvt_phases);
		REQUIRE(success);

		auto amps = getQuregAmps(qureg, 0, qureg.numAmps);
		double const total_prob = std::transform_reduce(
				amps.begin(), amps.end(), 0.0, std::plus<>{},
				[](std::complex<double> amp) { return std::norm(amp); });
		REQUIRE_THAT(total_prob, Catch::Matchers::WithinAbs(1.0, 1e-10));
	}

	// Clean up
	destroyQureg(qureg);
}

TEST_CASE("Pair-angle checked standard QSVT rejects postselection before building",
          "[unit][qsvt][standard-qsvt][apply][status]") {
	using encoding_t =
			qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>;
	Eigen::MatrixXcd matrix = Eigen::MatrixXcd::Identity(1, 1);
	std::vector<std::pair<double, double>> const angles{{0.1, 0.2}};

	Qureg qureg = createQureg(1);
	initZeroState(qureg);
	auto const status = qsvt_tools::apply_qsvt_checked(
			qureg, matrix, angles, 0.0, qsvt_tools::GQSVTPostselection::Odd,
			[](Eigen::MatrixXcd const&) -> std::optional<encoding_t> {
				return std::nullopt;
			});
	CHECK(status == qsvt_tools::QSVTApplyStatus::UnsupportedPostselection);
	destroyQureg(qureg);
}

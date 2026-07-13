//
// Created by Erich Essmann on 31/03/2025.
//
#include "config/eigen.hpp"
#include "qsvt.hpp"
#include "standard_qsvt.hpp"
#include "test_helpers.hpp"

#include <quest.h>
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>
#include <cmath>
#include <complex>
#include <Eigen/Eigen>
#include <numbers>
#include <numeric>
#include <ranges>
#include <span>
#include <vector>

namespace {
auto random_hermitian_matrix(int size) -> Eigen::MatrixXcd {
	static auto rng = test::support::make_rng(42U);
	return test::support::random_hermitian_matrix(size, rng);
}

auto wx_to_runtime_phases(std::span<double const> phases)
		-> std::vector<double> {
	std::vector<double> shifted{phases.begin(), phases.end()};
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

auto wx_runtime_controls(std::span<double const> phases)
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

TEST_CASE("QSVT circuit creation with tagged py-qsp Wx phases",
          "[unit][qsvt][standard-qsvt][circuit]") {
	constexpr int matrix_size = 4;    // 2^2
	constexpr size_t num_phases = 3;  // 3 phases

	// Create a Hermitian test matrix
	auto matrix = random_hermitian_matrix(matrix_size);

	auto qsvt_phases = qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(
			std::array{0.1, 0.2, 0.1});
	REQUIRE(qsvt_phases);

	// Create QSVT circuit from phases
	auto circuit_opt = qsvt_tools::create_qsvt_circuit(matrix, *qsvt_phases);
	REQUIRE(circuit_opt);

	// The internals of this are already tested in the GQSVT tests,
	// so just check that we got a valid classic circuit of expected size.
	auto& circuit = *circuit_opt;

	// The public standard-QSVT wrapper builds the real-part standard-QSVT
	// block-encoding, so it contains the native phased alternating sequence plus
	// the control/readout scaffold.
	REQUIRE(circuit.size() > 2 * num_phases - 1);

	SECTION("Circuit Differs From GQSVT Construction") {
		auto const controls = wx_runtime_controls(qsvt_phases->values());
		auto gqsvt_circuit_opt = qsvt_tools::create_gqsvt_circuit(
				matrix, qsvt_tools::GQSVTControls::direct(controls));
		REQUIRE(gqsvt_circuit_opt);
		REQUIRE(circuit.to_string() != gqsvt_circuit_opt->to_string());
	}
}

TEST_CASE("QSVT application with tagged py-qsp Wx phases",
          "[unit][qsvt][standard-qsvt][apply]") {
	constexpr int matrix_size = 2;
	constexpr int num_qubits = 3;
	auto qsvt_phases = qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(
			std::array{0.1, 0.2, 0.3, 0.2, 0.1});
	REQUIRE(qsvt_phases);

	// Create a Hermitian test matrix
	auto matrix = random_hermitian_matrix(matrix_size);

	// Create quantum register
	Qureg qureg = createQureg(num_qubits);

	SECTION("Direct Circuit Application") {
		initZeroState(qureg);

		// Apply QSVT directly
		bool const success = qsvt_tools::apply_qsvt(qureg, matrix, *qsvt_phases);
		REQUIRE(success);

		auto const amps = getQuregAmps(qureg, 0, qureg.numAmps);
		REQUIRE(std::ranges::any_of(
				amps | std::views::drop(1),
				[](std::complex<double> amp) { return std::abs(amp) > 1e-10; }));
	}

	SECTION("Postselection other than none is rejected") {
		initZeroState(qureg);
		bool success_none = qsvt_tools::apply_qsvt(
				qureg, matrix, *qsvt_phases, qsvt_tools::GQSVTPostselection::None);
		REQUIRE(success_none);

		initZeroState(qureg);
		bool success_odd = qsvt_tools::apply_qsvt(
				qureg, matrix, *qsvt_phases, qsvt_tools::GQSVTPostselection::Odd);
		REQUIRE_FALSE(success_odd);
	}

	SECTION("Identity Matrix Transformation") {
		initZeroState(qureg);

		Eigen::MatrixXcd identity =
				Eigen::MatrixXcd::Identity(matrix_size, matrix_size);

		bool success = qsvt_tools::apply_qsvt(qureg, identity, *qsvt_phases);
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

TEST_CASE(
		"Pair-angle checked standard QSVT rejects postselection before building",
		"[unit][qsvt][standard-qsvt][apply][status]") {
	using encoding_t =
			qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>;
	Eigen::MatrixXcd matrix = Eigen::MatrixXcd::Identity(1, 1);
	auto phases = qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(
			std::array{0.1});
	REQUIRE(phases);

	Qureg qureg = createQureg(1);
	initZeroState(qureg);
	auto const status = qsvt_tools::apply_qsvt_checked(
			qureg, matrix, *phases, qsvt_tools::GQSVTPostselection::Odd,
			[](Eigen::MatrixXcd const&) -> std::optional<encoding_t> {
				return std::nullopt;
			});
	CHECK(status == qsvt_tools::QSVTApplyStatus::UnsupportedPostselection);
	destroyQureg(qureg);
}

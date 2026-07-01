#include "config/eigen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <Eigen/Dense>

#include <cmath>
#include <complex>
#include <vector>

import quest.test.support;
import qsvt.tools;

namespace {

auto inverse_test_controls() -> std::vector<Eigen::Matrix2cd> {
	return {
			qsvt_tools::gates::qubit_r_gate_matrix(4.442390455611707,
			                                       1.231958350719552),
			qsvt_tools::gates::qubit_r_gate_matrix(0.417173705629521,
			                                       4.955999489946786),
			qsvt_tools::gates::qubit_r_gate_matrix(3.816870969844594,
			                                       0.548008281191282),
			qsvt_tools::gates::qubit_r_gate_matrix(2.967466739212089,
			                                       5.83058152134815),
	};
}

auto make_inputs(qsvt_tools::hadamard::HadamardMode mode,
                 Eigen::VectorXcd psi,
                 Eigen::VectorXcd phi)
		-> qsvt_tools::hadamard::OverlapInputs {
	qsvt_tools::hadamard::OverlapInputs inputs{};
	inputs.mode = mode;
	inputs.psi = std::move(psi);
	inputs.phi = std::move(phi);
	return inputs;
}

}  // namespace

TEST_CASE("Hadamard standard mode matches overlap identity",
          "[unit][hadamard][standard]") {
	using qsvt_tools::hadamard::HadamardError;
	using qsvt_tools::hadamard::HadamardMode;
	using qsvt_tools::hadamard::run_overlap_test;

	SECTION("identical states give P(0)=1 and overlap=1") {
		auto const psi = test::support::normalize(
				Eigen::VectorXcd::Constant(4, std::complex<double>{1.0, 0.0}));
		auto result = run_overlap_test(
				make_inputs(HadamardMode::Standard, psi, psi));
		REQUIRE(result);
		CHECK_THAT(result->p_zero, Catch::Matchers::WithinAbs(1.0, 1e-10));
		CHECK_THAT(result->overlap_estimate,
		           Catch::Matchers::WithinAbs(1.0, 1e-10));
	}

	SECTION("orthogonal states give P(0)=1/2 and overlap=0") {
		auto result = run_overlap_test(make_inputs(
				HadamardMode::Standard, test::support::basis_state(4, 0),
				test::support::basis_state(4, 1)));
		REQUIRE(result);
		CHECK_THAT(result->p_zero, Catch::Matchers::WithinAbs(0.5, 1e-10));
		CHECK_THAT(result->overlap_estimate,
		           Catch::Matchers::WithinAbs(0.0, 1e-10));
	}

	SECTION("known real overlap maps to P(0)=1/2*(1+Re<phi|psi>)") {
		auto const psi = test::support::basis_state(4, 0);
		Eigen::VectorXcd phi = Eigen::VectorXcd::Zero(4);
		phi(0) = 0.6;
		phi(1) = 0.8;
		auto result = run_overlap_test(
				make_inputs(HadamardMode::Standard, psi, phi));
		REQUIRE(result);
		CHECK_THAT(result->p_zero, Catch::Matchers::WithinAbs(0.8, 1e-10));
		CHECK_THAT(result->signal_2p_minus_1,
		           Catch::Matchers::WithinAbs(0.6, 1e-10));
		CHECK_THAT(result->overlap_estimate,
		           Catch::Matchers::WithinAbs(0.6, 1e-10));
	}

	SECTION("non-normalized state is rejected") {
		Eigen::VectorXcd psi = Eigen::VectorXcd::Zero(4);
		psi(0) = 2.0;
		auto result = run_overlap_test(
				make_inputs(HadamardMode::Standard, psi,
				            test::support::basis_state(4, 0)));
		REQUIRE_FALSE(result);
		CHECK(result.error() == HadamardError::StateNotNormalized);
	}
}

TEST_CASE("Hadamard matvec mode matches Eq. (6),(9),(10)",
          "[unit][hadamard][matvec]") {
	using qsvt_tools::hadamard::HadamardError;
	using qsvt_tools::hadamard::HadamardMode;
	using qsvt_tools::hadamard::run_overlap_test;

	Eigen::Matrix2cd matrix = Eigen::Matrix2cd::Zero();
	matrix(0, 0) = 2.0;
	matrix(1, 1) = 3.0;
	auto const psi = test::support::basis_state(2, 0);
	auto const phi = test::support::basis_state(2, 0);

	auto inputs = make_inputs(HadamardMode::MatVec, psi, phi);
	inputs.matrix = matrix;

	auto result = run_overlap_test(inputs);
	REQUIRE(result);

	auto block_encoding = qsvt_tools::block_encoding::create_block_encoding(matrix);
	REQUIRE(block_encoding);
	double const s = static_cast<double>(block_encoding->alpha);
	Eigen::VectorXcd const w = matrix * psi;
	double const overlap = test::support::real_overlap(phi, w);
	double const expected_e =
			0.5 * (1.0 + w.squaredNorm() / (s * s));
	double const expected_p = 0.5 + overlap / (2.0 * s * expected_e);

	CHECK_THAT(result->e_success,
	           Catch::Matchers::WithinAbs(expected_e, 1e-10));
	CHECK_THAT(result->p_zero,
	           Catch::Matchers::WithinAbs(expected_p, 1e-10));
	CHECK_THAT(result->overlap_estimate,
	           Catch::Matchers::WithinAbs(overlap, 1e-10));

	SECTION("missing matrix is rejected") {
		auto bad = make_inputs(HadamardMode::MatVec, psi, phi);
		auto bad_result = run_overlap_test(bad);
		REQUIRE_FALSE(bad_result);
		CHECK(bad_result.error() == HadamardError::MatrixRequired);
	}
}

TEST_CASE("Hadamard qsvt-inverse mode enforces scaling relations",
          "[unit][hadamard][qsvt]") {
	using qsvt_tools::hadamard::HadamardError;
	using qsvt_tools::hadamard::HadamardMode;
	using qsvt_tools::hadamard::OverlapOptions;
	using qsvt_tools::hadamard::run_overlap_test;

	Eigen::Matrix2cd matrix = Eigen::Matrix2cd::Zero();
	matrix(0, 0) = 2.0;
	matrix(1, 1) = 3.0;

	auto inputs = make_inputs(HadamardMode::QsvtInverse,
	                          test::support::basis_state(2, 0),
	                          test::support::basis_state(2, 0));
	inputs.matrix = matrix;
	inputs.gqsvt_controls = inverse_test_controls();
	inputs.postselection = qsvt_tools::GQSVTPostselection::Odd;

	OverlapOptions opts_c1{};
	opts_c1.explicit_scale_c = 1.0;
	opts_c1.compute_modulus_pass = true;
	auto result_c1 = run_overlap_test(inputs, opts_c1);
	REQUIRE(result_c1);
	CHECK(result_c1->w_norm);
	CHECK(result_c1->p_zero >= 0.0);
	CHECK(result_c1->p_zero <= 1.0);
	CHECK(result_c1->e_success >= 0.0);
	CHECK(result_c1->e_success <= 1.0);
	CHECK_THAT(result_c1->overlap_estimate,
	           Catch::Matchers::WithinAbs(result_c1->signal_2p_minus_1 *
	                                              opts_c1.explicit_scale_c *
	                                              result_c1->e_success,
	                                      1e-10));

	OverlapOptions opts_c2{};
	opts_c2.explicit_scale_c = 2.0;
	opts_c2.compute_modulus_pass = false;
	opts_c2.solution_norm = 2.0;
	auto result_c2 = run_overlap_test(inputs, opts_c2);
	REQUIRE(result_c2);
	CHECK_FALSE(result_c2->w_norm);
	CHECK_THAT(result_c2->p_zero,
	           Catch::Matchers::WithinAbs(result_c1->p_zero, 1e-10));
	CHECK_THAT(result_c2->e_success,
	           Catch::Matchers::WithinAbs(result_c1->e_success, 1e-10));
	CHECK_THAT(result_c2->overlap_estimate,
	           Catch::Matchers::WithinAbs(2.0 * result_c1->overlap_estimate,
	                                      1e-10));
	REQUIRE(result_c2->normalized_overlap);
	CHECK_THAT(result_c2->normalized_overlap.value_or(0.0),
	           Catch::Matchers::WithinAbs(result_c2->overlap_estimate / 2.0,
	                                      1e-12));

	SECTION("missing controls are rejected") {
		auto bad = inputs;
		bad.gqsvt_controls = std::nullopt;
		auto bad_result = run_overlap_test(bad, opts_c1);
		REQUIRE_FALSE(bad_result);
		CHECK(bad_result.error() == HadamardError::ControlsRequired);
	}

	SECTION("zero C is rejected") {
		OverlapOptions bad_opts = opts_c1;
		bad_opts.explicit_scale_c = 0.0;
		auto bad_result = run_overlap_test(inputs, bad_opts);
		REQUIRE_FALSE(bad_result);
		CHECK(bad_result.error() == HadamardError::ScaleFactorRequired);
	}
}

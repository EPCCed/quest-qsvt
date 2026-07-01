#include "config/eigen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <Eigen/Dense>

#include <array>
#include <complex>
#include <cstdint>
#include <optional>

import quest;
import quest.test.qsvt.helpers;

using namespace quest;
using namespace test::qsvt;

TEST_CASE("Classic and generalized solve-layout QSVT reproduce 0.5x on full-rank square matrices",
          "[integration][qsvt][square][linear][solve]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	qsp_tools::polynomial::Monomial<Scalar> poly(
			Eigen::VectorX<Scalar>::Zero(2));
	poly.coeffs_dense()(1) = Scalar{0.5, 0.0};

	auto const angles_res = solver.find_qsp_angles(poly);
	auto const controls_res = solver.find_gqsp_control_gates(poly);
	REQUIRE(angles_res.has_value());
	REQUIRE(controls_res.has_value());

	auto rng = test::support::make_rng(20260410U);
	std::array<Eigen::MatrixXcd, 2> const matrices{
			random_bounded_matrix(3, 3, rng, 2.0),
			random_bounded_matrix(4, 4, rng, 2.0),
	};

	for (auto const& matrix : matrices) {
		auto input_rng = test::support::make_rng(static_cast<std::uint32_t>(
				matrix.rows() * 113 + matrix.cols() * 181));
		Eigen::VectorXcd const rhs = test::support::normalize(
				test::support::random_complex_vector(matrix.rows(), input_rng));
		Eigen::MatrixXcd const solve_matrix = matrix.adjoint();
		Eigen::VectorXcd const expected = 0.5 * solve_matrix * rhs;
		Eigen::Index const rhs_dim = padded_dim(matrix.rows());
		Eigen::Index const solution_dim = padded_dim(matrix.cols());

		SECTION("generalized") {
			Eigen::VectorXcd padded = Eigen::VectorXcd::Zero(rhs_dim);
			padded.head(rhs.size()) = rhs;
			auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
					solve_matrix, controls_res->gates,
					qsvt_tools::GQSVTPostselection::Odd,
					qsvt_tools::GQSVTStrategy::Auto);
			REQUIRE(circuit_opt.has_value());
			auto const& layout = require_gqsvt_layout(*circuit_opt);
			Qureg qureg = createQureg(layout.total_qubits());
			set_qureg_state(qureg, embed_generalized_input(*circuit_opt, padded));

			REQUIRE(qsvt_tools::apply_gqsvt(
					qureg, *circuit_opt, qsvt_tools::GQSVTPostselection::Odd, false));

			Eigen::VectorXcd actual = extract_generalized_output(
					*circuit_opt, qureg, qsvt_tools::GQSVTPostselection::Odd)
					                        .head(solution_dim)
					                        .head(matrix.cols());
			actual = align_global_phase(actual, expected);

			INFO("shape=" << matrix.rows() << "x" << matrix.cols());
			INFO("method=generalized");
			INFO("relative_error=" << (actual - expected).norm() / expected.norm());
			CHECK((actual - expected).norm() / expected.norm() < 5e-5);

			destroyQureg(qureg);
		}

		SECTION("classic") {
			int const total_qubits = query_qubits(solve_matrix) + 1;
			Qureg qureg = createQureg(total_qubits);

			Eigen::VectorXcd padded = Eigen::VectorXcd::Zero(rhs_dim);
			padded.head(rhs.size()) = rhs;
			set_classic_top_block_input(qureg, padded);

			REQUIRE(qsvt_tools::apply_qsvt(
					qureg, solve_matrix, angles_res->angles, 0.0,
					qsvt_tools::GQSVTPostselection::None));

			Eigen::VectorXcd actual =
					extract_classic_output_block(
							qureg, static_cast<int>(solution_dim),
							angles_res->angles.size())
							.head(matrix.cols());
			actual = align_global_phase(actual, expected);

			INFO("shape=" << matrix.rows() << "x" << matrix.cols());
			INFO("method=classic");
			INFO("relative_error=" << (actual - expected).norm() / expected.norm());
			CHECK((actual - expected).norm() / expected.norm() < 5e-5);

			destroyQureg(qureg);
		}
	}
}

TEST_CASE("Default inverse matches scaled inverse action on reported diagonal matrices",
          "[integration][qsvt][inverse][default][regression]") {
	std::array<Eigen::Vector4d, 2> const spectra{
			Eigen::Vector4d{-1.0, -0.7, 0.5, 0.9},
			Eigen::Vector4d{2.0, 2.5, 2.8, 3.0},
	};
	Eigen::Vector4cd input;
	input << complex_t{0.61, -0.12}, complex_t{-0.22, 0.49},
	        complex_t{0.18, 0.31}, complex_t{-0.41, 0.14};
	input.normalize();

	for (auto const& spectrum : spectra) {
		Eigen::Matrix4cd const matrix = spectrum.asDiagonal();
		Eigen::Matrix4cd const expected_operator =
				default_inverse_direct_operator(matrix);
		Eigen::Vector4cd const expected_state = expected_operator * input;

		for (auto method : {InverseMethod::Generalized, InverseMethod::Classic}) {
			Eigen::MatrixXcd actual_operator =
					reconstruct_inverse_op(matrix, method);
			actual_operator = align_global_phase(actual_operator, expected_operator);
			double const relative_operator_error =
					(actual_operator - expected_operator).norm() /
					expected_operator.norm();

			Eigen::VectorXcd actual_state = apply_default_inverse(matrix, input, method);
			actual_state = align_global_phase(actual_state, expected_state);
			double const relative_state_error =
					(actual_state - expected_state).norm() / expected_state.norm();

			Eigen::VectorXcd const normalized_expected = expected_state.normalized();
			Eigen::VectorXcd normalized_actual =
					align_global_phase(actual_state.normalized(), normalized_expected);

			INFO("spectrum=" << spectrum.transpose());
			INFO("method=" << (method == InverseMethod::Generalized ? "generalized"
			                                                          : "classic"));
			INFO("relative_operator_error=" << relative_operator_error);
			INFO("relative_state_error=" << relative_state_error);

			REQUIRE(relative_operator_error < kDefaultInverseActionTol);
			REQUIRE(relative_state_error < kDefaultInverseActionTol);
			REQUIRE((normalized_actual - normalized_expected).norm() <
			        kDefaultInverseActionTol);
		}
	}
}

TEST_CASE("Default inverse tracks scaled inverse action on seeded Hermitian systems",
          "[integration][qsvt][inverse][default][property]") {
	auto rng = test::support::make_rng(20260409U);

	for (int trial = 0; trial < 3; ++trial) {
		Eigen::MatrixXcd const matrix = random_bounded_hermitian(4, rng, 2.0);
		Eigen::VectorXcd const input =
				test::support::normalize(test::support::random_complex_vector(4, rng));
		Eigen::MatrixXcd const expected_operator =
				default_inverse_direct_operator(matrix);
		Eigen::VectorXcd const expected_state = expected_operator * input;

		for (auto method : {InverseMethod::Generalized, InverseMethod::Classic}) {
			Eigen::VectorXcd actual_state = apply_default_inverse(matrix, input, method);
			actual_state = align_global_phase(actual_state, expected_state);
			double const relative_state_error =
					(actual_state - expected_state).norm() / expected_state.norm();

			Eigen::VectorXcd const normalized_expected = expected_state.normalized();
			Eigen::VectorXcd normalized_actual =
					align_global_phase(actual_state.normalized(), normalized_expected);

			INFO("trial=" << trial);
			INFO("method=" << (method == InverseMethod::Generalized ? "generalized"
			                                                          : "classic"));
			INFO("relative_state_error=" << relative_state_error);

			REQUIRE(relative_state_error < 5e-2);
			REQUIRE((normalized_actual - normalized_expected).norm() < 5e-2);
		}
	}
}

TEST_CASE("Default inverse matches scaled inverse action on full-rank general square matrices",
          "[integration][qsvt][inverse][default][general-square]") {
	std::array<Eigen::MatrixXcd, 3> const matrices{
			(Eigen::Matrix2cd{} << complex_t{0.82, 0.11}, complex_t{0.18, -0.07},
			 complex_t{-0.14, 0.05}, complex_t{0.63, 0.09})
					.finished(),
			(Eigen::Matrix<complex_t, 3, 3>{}
					 << complex_t{0.80, 0.02}, complex_t{0.10, -0.03},
					    complex_t{-0.18, 0.06}, complex_t{0.12, -0.04},
					    complex_t{0.67, 0.01}, complex_t{0.36, -0.02},
					    complex_t{0.44, -0.01}, complex_t{-0.15, 0.05},
					    complex_t{0.72, 0.04})
					.finished(),
			(Eigen::Matrix<complex_t, 4, 4>{}
					 << complex_t{0.85, 0.04}, complex_t{-0.25, 0.03},
					    complex_t{0.10, -0.02}, complex_t{0.00, 0.05},
					    complex_t{0.05, -0.01}, complex_t{0.62, 0.02},
					    complex_t{-0.18, 0.07}, complex_t{0.35, -0.04},
					    complex_t{-0.11, 0.03}, complex_t{0.09, -0.06},
					    complex_t{0.74, 0.02}, complex_t{0.21, 0.01},
					    complex_t{0.08, 0.02}, complex_t{-0.17, 0.03},
					    complex_t{0.12, -0.04}, complex_t{0.68, -0.01})
					.finished(),
	};

	for (auto const& matrix : matrices) {
		Eigen::MatrixXcd const expected_operator =
				expected_default_solve(matrix);
		auto input_rng = test::support::make_rng(static_cast<std::uint32_t>(
				matrix.rows() * 97 + matrix.cols() * 131));
		Eigen::VectorXcd const input = test::support::normalize(
				test::support::random_complex_vector(matrix.rows(), input_rng));
		Eigen::VectorXcd const expected_state = expected_operator * input;

		for (auto method : {InverseMethod::Generalized, InverseMethod::Classic}) {
			Eigen::MatrixXcd actual_operator =
					reconstruct_solve_op(matrix, method);
			actual_operator = align_global_phase(actual_operator, expected_operator);
			double const relative_operator_error =
					(actual_operator - expected_operator).norm() /
					expected_operator.norm();

			Eigen::VectorXcd actual_state =
					apply_default_inverse_solve_style(matrix, input, method);
			actual_state = align_global_phase(actual_state, expected_state);
			double const relative_state_error =
					(actual_state - expected_state).norm() / expected_state.norm();

			Eigen::VectorXcd const normalized_expected = expected_state.normalized();
			Eigen::VectorXcd normalized_actual =
					align_global_phase(actual_state.normalized(), normalized_expected);

			INFO("shape=" << matrix.rows() << "x" << matrix.cols());
			INFO("method=" << (method == InverseMethod::Generalized ? "generalized"
			                                                          : "classic"));
			INFO("relative_operator_error=" << relative_operator_error);
			INFO("relative_state_error=" << relative_state_error);

			REQUIRE(relative_operator_error < 5e-2);
			REQUIRE(relative_state_error < 5e-2);
			REQUIRE((normalized_actual - normalized_expected).norm() < 5e-2);
		}
	}
}

TEST_CASE("Default inverse tracks scaled inverse action on seeded general square systems",
          "[integration][qsvt][inverse][default][property][general-square]") {
	auto rng = test::support::make_rng(20260410U);
	std::array<Eigen::Index, 3> const sizes{3, 4, 5};

	for (int trial = 0; trial < 2; ++trial) {
		for (auto const size : sizes) {
			Eigen::MatrixXcd const matrix = random_bounded_matrix(size, size, rng, 2.0);
			Eigen::VectorXcd const input =
					test::support::normalize(
							test::support::random_complex_vector(size, rng));
			Eigen::MatrixXcd const expected_operator =
					expected_default_solve(matrix);
			Eigen::VectorXcd const expected_state = expected_operator * input;

			for (auto method : {InverseMethod::Generalized, InverseMethod::Classic}) {
				Eigen::VectorXcd actual_state =
						apply_default_inverse_solve_style(matrix, input, method);
				actual_state = align_global_phase(actual_state, expected_state);
				double const relative_state_error =
						(actual_state - expected_state).norm() / expected_state.norm();

				Eigen::VectorXcd const normalized_expected =
						expected_state.normalized();
				Eigen::VectorXcd normalized_actual = align_global_phase(
						actual_state.normalized(), normalized_expected);

				INFO("trial=" << trial);
				INFO("shape=" << size << "x" << size);
				INFO("method=" << (method == InverseMethod::Generalized
					                          ? "generalized"
					                          : "classic"));
				INFO("relative_state_error=" << relative_state_error);

				REQUIRE(relative_state_error < 7e-2);
				REQUIRE((normalized_actual - normalized_expected).norm() < 7e-2);
			}
		}
	}
}

TEST_CASE("GQSVT block-encoding factory override",
          "[unit][qsvt][circuit][factory]") {
	constexpr int matrix_size = 4;
	constexpr int num_angles = 3;

	auto matrix = random_hermitian_matrix(matrix_size);
	auto controls = generate_test_controls(num_angles);

	SECTION("Custom factory is invoked for circuit creation") {
		bool factory_called = false;
		auto mock_factory =
				[&factory_called](Eigen::MatrixXcd const& input)
						-> std::optional<
								qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>> {
			factory_called = true;
			return qsvt_tools::block_encoding::create_block_encoding(input);
		};

		auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
				matrix, controls, 1e-12, mock_factory);
		REQUIRE(factory_called);
		REQUIRE(circuit_opt);
	}

	SECTION("apply_gqsvt forwards custom factory") {
		bool factory_called = false;
		auto mock_factory =
				[&factory_called](Eigen::MatrixXcd const& input)
						-> std::optional<
								qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>> {
			factory_called = true;
			return qsvt_tools::block_encoding::create_block_encoding(input);
		};

		int const total_qubits = query_qubits(matrix) + 2;
		Qureg qureg = createQureg(total_qubits);
		initZeroState(qureg);

		bool const success = qsvt_tools::apply_gqsvt(
				qureg, matrix, controls, qsvt_tools::GQSVTPostselection::None, true,
				1e-12, mock_factory);

		REQUIRE(success);
		REQUIRE(factory_called);
		destroyQureg(qureg);
	}
}

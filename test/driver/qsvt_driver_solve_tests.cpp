#include "config/eigen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <Eigen/Dense>

#include <array>
#include <complex>
#include <cstdlib>
#include <optional>
#include <string>

import quest;
import quest.test.driver.qsvt;

using namespace quest;
using namespace test::driver::qsvt;

TEST_CASE("solve workflow applies inverse polynomial end-to-end for both methods",
          "[qsvt-driver][integration][solve][inverse]") {
	// Nontrivial conditioned case: kappa = 2.
	Eigen::Matrix2cd matrix = Eigen::Matrix2cd::Zero();
	matrix(0, 0) = 1.0;
	matrix(1, 1) = 0.5;

	TempPath matrix_file{"matrix", ".h5"};
	TempPath qsp_file{"gqsp", ".json"};
	write_dense_matrix_h5(matrix_file.path, matrix.real());
	write_inverse_poly_json(qsp_file.path);
	auto const& family = explicit_inverse_family();

	TempPath input_state_file{"state-in", ".h5"};

	Eigen::Vector2cd input;
	input << std::complex<double>{0.63, 0.12}, std::complex<double>{-0.21, 0.74};
	input.normalize();
	REQUIRE(
			utils::io::state_vector::write_state_vector(input_state_file.path, input));
	Eigen::Vector2cd expected =
			(expected_inverse_operator(matrix, family) * input).normalized();

	for (auto method : {QSVTMethod::Generalized, QSVTMethod::Classic}) {
		TempPath output_state_file{
				method == QSVTMethod::Generalized ? "state-out-gqsvt"
				                                  : "state-out-qsvt",
				".h5"};
		int const rc = run_driver_solve_with_rhs(matrix_file.path, qsp_file.path,
		                                         input_state_file.path,
		                                         output_state_file.path, std::nullopt,
		                                         method,
		                                         family.reciprocal_scale, true);
		REQUIRE(rc == EXIT_SUCCESS);

		auto output_state =
				utils::io::state_vector::read_state_vector(output_state_file.path);
		REQUIRE(output_state);
		REQUIRE(output_state->size() == 2);
		Eigen::Vector2cd actual = *output_state;
		actual = align_global_phase(actual, expected);
		REQUIRE((actual - expected).norm() < 1e-3);
	}
}

TEST_CASE("solve workflow default inverse uses the shared reflection solve in generalized mode",
          "[qsvt-driver][integration][solve][reflection]") {
	Eigen::Matrix2cd matrix = Eigen::Matrix2cd::Zero();
	matrix(0, 0) = 1.0;
	matrix(1, 1) = 0.5;

	TempPath matrix_file{"matrix", ".h5"};
	TempPath input_state_file{"rhs", ".h5"};
	TempPath output_state_file{"state-out", ".h5"};

	write_dense_matrix_h5(matrix_file.path, matrix.real());

	Eigen::Vector2cd rhs;
	rhs << std::complex<double>{1.0, 0.0}, std::complex<double>{0.0, 0.0};
	REQUIRE(utils::io::state_vector::write_state_vector(input_state_file.path, rhs));

	int const rc_without_fallback = run_driver_solve_with_rhs(
			matrix_file.path, std::nullopt, input_state_file.path,
			output_state_file.path, std::nullopt, QSVTMethod::Generalized);
	REQUIRE(rc_without_fallback == EXIT_SUCCESS);
}

TEST_CASE("Pennylane inverse catalog selection uses ceiling kappa buckets and ordered relaxation",
          "[qsvt-driver][inverse-catalog][selection]") {
	auto plan = utils::reader::inverse::PennylaneInverseCatalog::
			select_for_condition_number(37.0, 0.001);
	REQUIRE(plan);
	CHECK(plan->kappa_bucket == 50);
	CHECK_THAT(plan->requested_max_error,
	           Catch::Matchers::WithinAbs(0.001, 1e-12));
	REQUIRE(plan->families.size() == 3);
	CHECK(plan->families[0].get().kappa == 50);
	CHECK_THAT(plan->families[0].get().epsilon,
	           Catch::Matchers::WithinAbs(0.001, 1e-12));
	CHECK_THAT(plan->families[1].get().epsilon,
	           Catch::Matchers::WithinAbs(0.01, 1e-12));
	CHECK_THAT(plan->families[2].get().epsilon,
	           Catch::Matchers::WithinAbs(0.1, 1e-12));
}

TEST_CASE("Pennylane inverse catalog selection preserves exact buckets and floors to kappa five",
          "[qsvt-driver][inverse-catalog][selection]") {
	auto exact = utils::reader::inverse::PennylaneInverseCatalog::
			select_for_condition_number(50.0, 0.01);
	REQUIRE(exact);
	CHECK(exact->kappa_bucket == 50);
	REQUIRE(exact->families.size() == 2);
	CHECK_THAT(exact->families.front().get().epsilon,
	           Catch::Matchers::WithinAbs(0.01, 1e-12));

	auto floored = utils::reader::inverse::PennylaneInverseCatalog::
			select_for_condition_number(1.5, 0.01);
	REQUIRE(floored);
	CHECK(floored->kappa_bucket == 5);
	CHECK(floored->families.front().get().kappa == 5);
}

TEST_CASE("Pennylane inverse catalog rejects condition numbers above the supported range",
          "[qsvt-driver][inverse-catalog][selection]") {
	auto plan = utils::reader::inverse::PennylaneInverseCatalog::
			select_for_condition_number(2000.0, 0.01);
	REQUIRE_FALSE(plan);
	CHECK(plan.error().find("1500") != std::string::npos);
}

TEST_CASE("solve workflow default inverse uses the selected family reciprocal scale when qsp is omitted",
          "[qsvt-driver][integration][solve][inverse-catalog]") {
	Eigen::Matrix2d matrix = Eigen::Matrix2d::Zero();
	matrix(0, 0) = 1.0;
	matrix(1, 1) = 0.2;

	TempPath matrix_file{"matrix", ".h5"};
	TempPath rhs_file{"rhs", ".h5"};
	TempPath solution_output{"solve-solution", ".h5"};
	write_dense_matrix_h5(matrix_file.path, matrix);

	Eigen::Vector2cd rhs = Eigen::Vector2cd::Zero();
	rhs(1) = std::complex<double>{1.0, 0.0};
	REQUIRE(utils::io::state_vector::write_state_vector(rhs_file.path, rhs));

	REQUIRE(run_driver_solve_with_rhs(matrix_file.path, std::nullopt, rhs_file.path,
	                                  std::nullopt, solution_output.path,
	                                  QSVTMethod::Generalized, 0.73, true,
	                                  0.01, false) == EXIT_SUCCESS);

	auto solution =
			utils::io::state_vector::read_state_vector(solution_output.path);
	REQUIRE(solution);
	REQUIRE(solution->size() == 2);

	Eigen::VectorXcd const expected =
			expected_default_inverse_operator(matrix.cast<std::complex<double>>()) * rhs;
	auto aligned = align_global_phase(*solution, expected);
	CHECK((aligned - expected).norm() < 1e-3);
}

TEST_CASE("solve workflow matches between generalized and classic methods on contractive polynomial",
          "[qsvt-driver][integration][solve][agreement]") {
	Eigen::Matrix2cd matrix = Eigen::Matrix2cd::Zero();
	matrix(0, 0) = 0.9;
	matrix(1, 1) = -0.4;

	TempPath matrix_file{"matrix", ".h5"};
	TempPath qsp_file{"poly", ".json"};
	TempPath input_state_file{"rhs", ".h5"};
	TempPath generalized_output{"solve-gqsvt", ".h5"};
	TempPath classic_output{"solve-qsvt", ".h5"};

	write_dense_matrix_h5(matrix_file.path, matrix.real());
	write_polynomial_json(qsp_file.path, {0.0, 0.0, 0.0, 0.5},
	                      utils::reader::json::Basis::Monomial);

	Eigen::Vector2cd rhs;
	rhs << std::complex<double>{0.54, -0.11}, std::complex<double>{-0.28, 0.79};
	rhs.normalize();
	REQUIRE(utils::io::state_vector::write_state_vector(input_state_file.path, rhs));

	double const alpha = matrix.jacobiSvd().singularValues()(0);
	Eigen::Vector2cd const expected =
			(0.5 * (matrix / alpha) * (matrix / alpha) * (matrix / alpha) * rhs)
					.normalized();

	REQUIRE(run_driver_solve_with_rhs(matrix_file.path, qsp_file.path,
	                                  input_state_file.path,
	                                  generalized_output.path, std::nullopt,
	                                  QSVTMethod::Generalized) == EXIT_SUCCESS);
	REQUIRE(run_driver_solve_with_rhs(matrix_file.path, qsp_file.path,
	                                  input_state_file.path, classic_output.path,
	                                  std::nullopt,
	                                  QSVTMethod::Classic) == EXIT_SUCCESS);

	auto generalized_state =
			utils::io::state_vector::read_state_vector(generalized_output.path);
	auto classic_state =
			utils::io::state_vector::read_state_vector(classic_output.path);
	REQUIRE(generalized_state);
	REQUIRE(classic_state);

	Eigen::Vector2cd generalized = *generalized_state;
	Eigen::Vector2cd classic = *classic_state;
	generalized = align_global_phase(generalized, expected);
	classic = align_global_phase(classic, expected);
	INFO("expected=" << expected.transpose());
	INFO("generalized=" << generalized.transpose());
	INFO("classic=" << classic.transpose());

	CHECK((generalized - expected).norm() < 1e-3);
	CHECK((classic - expected).norm() < 1e-3);

	classic = align_global_phase(classic, generalized);
	CHECK((classic - generalized).norm() < 1e-3);
}

TEST_CASE("solve workflow reconstructs inverse solutions for full-rank general square matrices",
          "[qsvt-driver][integration][solve][general-square]") {
	std::array<Eigen::MatrixXd, 3> const matrices{
			(Eigen::Matrix2d{} << 0.82, 0.18, -0.14, 0.63).finished(),
			(Eigen::Matrix3d{}
					 << 0.80, 0.10, -0.18, 0.12, 0.67, 0.36, 0.44, -0.15, 0.72)
					.finished(),
			(Eigen::Matrix4d{}
					 << 0.85, -0.25, 0.10, 0.00, 0.05, 0.62, -0.18, 0.35, -0.11,
					    0.09, 0.74, 0.21, 0.08, -0.17, 0.12, 0.68)
					.finished(),
	};

	for (auto const& matrix_real : matrices) {
		Eigen::MatrixXcd const matrix = matrix_real.cast<std::complex<double>>();
		Eigen::VectorXcd rhs(matrix.rows());
		for (Eigen::Index idx = 0; idx < rhs.size(); ++idx) {
			rhs(idx) = std::complex<double>{
					0.23 * static_cast<double>(idx + 1),
					(idx & 1) == 0 ? -0.11 : 0.07};
		}

		Eigen::VectorXcd const expected_solution =
				expected_default_inverse_operator(matrix) * rhs;
		Eigen::VectorXcd const expected_state = expected_solution.normalized();

		TempPath matrix_file{"matrix", ".h5"};
		TempPath rhs_file{"rhs", ".h5"};
		write_dense_matrix_h5(matrix_file.path, matrix_real);
		REQUIRE(utils::io::state_vector::write_state_vector(rhs_file.path, rhs));

		for (auto method : {QSVTMethod::Generalized, QSVTMethod::Classic}) {
			TempPath state_output{
					method == QSVTMethod::Generalized ? "solve-state-gqsvt"
					                                  : "solve-state-qsvt",
					".h5"};
			TempPath solution_output{
					method == QSVTMethod::Generalized ? "solve-vector-gqsvt"
					                                  : "solve-vector-qsvt",
					".h5"};

			REQUIRE(run_driver_solve_with_rhs(matrix_file.path, std::nullopt,
			                                  rhs_file.path, state_output.path,
			                                  solution_output.path, method) ==
			        EXIT_SUCCESS);

			auto actual_state =
					utils::io::state_vector::read_state_vector(state_output.path);
			auto actual_solution =
					utils::io::state_vector::read_state_vector(solution_output.path);
			REQUIRE(actual_state);
			REQUIRE(actual_solution);
			REQUIRE(actual_state->size() == matrix.cols());
			REQUIRE(actual_solution->size() == matrix.cols());

			Eigen::VectorXcd aligned_solution =
					align_global_phase(*actual_solution, expected_solution);
			Eigen::VectorXcd aligned_state =
					align_global_phase(*actual_state, expected_state);

			double const solution_rel_error =
					(aligned_solution - expected_solution).norm() /
					expected_solution.norm();

			INFO("shape=" << matrix.rows() << "x" << matrix.cols());
			INFO("method="
			     << (method == QSVTMethod::Generalized ? "generalized"
			                                           : "classic"));
			INFO("solution_rel_error=" << solution_rel_error);

			REQUIRE(solution_rel_error < 5e-2);
			REQUIRE((aligned_state - expected_state).norm() < 5e-2);
		}
	}
}

TEST_CASE("solve workflow reconstructs inverse operators on seeded general square matrices",
          "[qsvt-driver][integration][solve][seeded][general-square]") {
	std::array<Eigen::Index, 3> const sizes{2, 3, 4};
	std::array<std::uint32_t, 3> const seeds{20260411U, 20260412U, 20260413U};
	constexpr double kOperatorTol = 1e-3;
	constexpr double kSolutionTol = 1e-3;
	constexpr double kStateTol = 1e-3;

	for (auto const seed : seeds) {
		auto rng = test::support::make_rng(seed);
		for (auto const size : sizes) {
			Eigen::MatrixXd const matrix_real = random_square_matrix(size, rng);
			Eigen::MatrixXcd const matrix = matrix_real.cast<std::complex<double>>();
			Eigen::MatrixXcd const expected_inverse =
					expected_default_inverse_operator(matrix);
			Eigen::VectorXcd const rhs =
					test::support::random_complex_vector(size, rng);
			Eigen::VectorXcd const expected_solution = expected_inverse * rhs;
			Eigen::VectorXcd const expected_state = expected_solution.normalized();

			TempPath matrix_file{"matrix", ".h5"};
			write_dense_matrix_h5(matrix_file.path, matrix_real);

			for (auto const method : {QSVTMethod::Generalized, QSVTMethod::Classic}) {
				Eigen::MatrixXcd actual_inverse = reconstruct_solve_operator(
						matrix_file.path, std::nullopt, size, method);
				actual_inverse = align_global_phase(actual_inverse, expected_inverse);
				double const operator_rel_error =
						(actual_inverse - expected_inverse).norm() /
						expected_inverse.norm();

				auto const outputs =
						solve_from_rhs(matrix_file.path, std::nullopt, rhs, method);
				Eigen::VectorXcd actual_solution =
						align_global_phase(outputs.solution, expected_solution);
				Eigen::VectorXcd actual_state =
						align_global_phase(outputs.state, expected_state);

				double const solution_rel_error =
						(actual_solution - expected_solution).norm() /
						expected_solution.norm();

				INFO("seed=" << seed);
				INFO("shape=" << size << "x" << size);
				INFO("method="
				     << (method == QSVTMethod::Generalized ? "generalized"
				                                           : "classic"));
				INFO("operator_rel_error=" << operator_rel_error);
				INFO("solution_rel_error=" << solution_rel_error);

				REQUIRE(operator_rel_error < kOperatorTol);
				REQUIRE(solution_rel_error < kSolutionTol);
				REQUIRE((actual_state - expected_state).norm() < kStateTol);
			}
		}
	}
}

TEST_CASE("solve workflow rejects rank-deficient matrices",
          "[qsvt-driver][integration][solve][rank]") {
	Eigen::Matrix3d const matrix =
			(Eigen::Matrix3d{} << 1.0, 2.0, -1.0, 2.0, 4.0, -2.0, -1.0, -2.0, 1.0)
					.finished();
	Eigen::Vector3cd rhs;
	rhs << std::complex<double>{1.0, 0.0}, std::complex<double>{0.0, 1.0},
	        std::complex<double>{0.5, -0.25};

	TempPath matrix_file{"rank-deficient", ".h5"};
	TempPath rhs_file{"rhs", ".h5"};
	write_dense_matrix_h5(matrix_file.path, matrix);
	REQUIRE(utils::io::state_vector::write_state_vector(rhs_file.path, rhs));

	REQUIRE(run_driver_solve_with_rhs(matrix_file.path, std::nullopt, rhs_file.path,
	                                  std::nullopt, std::nullopt,
	                                  QSVTMethod::Generalized) == EXIT_FAILURE);
	REQUIRE(run_driver_solve_with_rhs(matrix_file.path, std::nullopt, rhs_file.path,
	                                  std::nullopt, std::nullopt,
	                                  QSVTMethod::Classic) == EXIT_FAILURE);
}

TEST_CASE("solve workflow rejects non-square matrices",
          "[qsvt-driver][integration][solve][square-only]") {
	Eigen::Matrix<double, 3, 2> const matrix =
			(Eigen::Matrix<double, 3, 2>{} << 1.0, 2.0, 2.0, 4.0, -1.0, -2.0)
					.finished();
	Eigen::Vector3cd rhs;
	rhs << std::complex<double>{1.0, 0.0}, std::complex<double>{0.0, 1.0},
	        std::complex<double>{0.5, -0.25};

	TempPath matrix_file{"non-square", ".h5"};
	TempPath rhs_file{"rhs", ".h5"};
	write_dense_matrix_h5(matrix_file.path, matrix);
	REQUIRE(utils::io::state_vector::write_state_vector(rhs_file.path, rhs));

	REQUIRE(run_driver_solve_with_rhs(matrix_file.path, std::nullopt, rhs_file.path,
	                                  std::nullopt, std::nullopt,
	                                  QSVTMethod::Generalized) == EXIT_FAILURE);
	REQUIRE(run_driver_solve_with_rhs(matrix_file.path, std::nullopt, rhs_file.path,
	                                  std::nullopt, std::nullopt,
	                                  QSVTMethod::Classic) == EXIT_FAILURE);
}

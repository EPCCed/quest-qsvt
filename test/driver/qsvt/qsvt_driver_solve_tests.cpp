#include "qsvt_driver_test_helpers.hpp"

#include <iomanip>
#include <limits>
#include <sstream>
#include <utility>

namespace {

auto shell_argument(std::string_view argument) -> std::string {
#if defined(_WIN32)
	auto quoted = std::ostringstream{};
	quoted << std::quoted(std::string{argument});
	return quoted.str();
#else
	auto quoted = std::string{"'"};
	for (auto character : argument) {
		quoted += character == '\'' ? "'\\''" : std::string{character};
	}
	return quoted + "'";
#endif
}

}  // namespace

TEST_CASE("classic solve rejects explicit even-degree Wx phases before output",
          "[qsvt-driver][integration][solve][explicit-phase-parity]") {
	for (auto const convention : {"pyqsp-wx-symmetric", "pyqsp-wx-laurent"}) {
		for (auto const& angles : {std::vector<double>{0.25},
		                           std::vector<double>{0.25, -0.1, 0.25}}) {
			DYNAMIC_SECTION(convention << ": degree " << angles.size() - 1) {
				auto sandbox = TestSandbox{"solve-phase-parity"};
				auto const matrix_file = sandbox.file("matrix", ".h5");
				auto const rhs_file = sandbox.file("rhs", ".h5");
				auto const qsp_file = sandbox.file("phases", ".json");
				auto const state_output = sandbox.file("state", ".h5");
				auto const solution_output = sandbox.file("solution", ".h5");
				Eigen::Matrix2d const matrix =
						(Eigen::Matrix2d{} << 0.82, 0.18, -0.14, 0.63).finished();
				Eigen::Vector2cd const rhs{
						std::complex<double>{0.63, 0.12},
						std::complex<double>{-0.21, 0.74}};
				write_dense_matrix_h5(matrix_file, matrix);
				REQUIRE(utils::io::state_vector::write_state_vector(rhs_file, rhs));
				test::support::ClassicPhaseJson const payload{
						.convention = convention,
						.angles = angles,
				};
				REQUIRE_FALSE(
						glz::write_file_json(payload, qsp_file.string(), std::string{}));

				CHECK(run_driver_solve_with_rhs(
								matrix_file, qsp_file, rhs_file, state_output, solution_output,
								QSVTMethod::Classic, 0.5, true) == EXIT_FAILURE);
				CHECK_FALSE(std::filesystem::exists(state_output));
				CHECK_FALSE(std::filesystem::exists(solution_output));
			}
		}
	}
}

TEST_CASE("classic explicit phases retain odd solve and even embedded routes",
          "[qsvt-driver][integration][solve][explicit-phase-parity]") {
	for (auto const convention : {"pyqsp-wx-symmetric", "pyqsp-wx-laurent"}) {
		DYNAMIC_SECTION(convention) {
			auto sandbox = TestSandbox{"solve-phase-controls"};
			auto const matrix_file = sandbox.file("matrix", ".h5");
			auto const rhs_file = sandbox.file("rhs", ".h5");
			auto const qsp_file = sandbox.file("phases", ".json");
			auto const state_output = sandbox.file("state", ".h5");
			auto const solution_output = sandbox.file("solution", ".h5");
			auto const embedded_output = sandbox.file("embedded", ".h5");
			Eigen::Matrix2d const matrix =
					(Eigen::Matrix2d{} << 0.82, 0.18, -0.14, 0.63).finished();
			Eigen::Vector2cd const rhs =
					Eigen::Vector2cd{std::complex<double>{0.63, 0.12},
					                std::complex<double>{-0.21, 0.74}}
							.normalized();
			write_dense_matrix_h5(matrix_file, matrix);
			REQUIRE(utils::io::state_vector::write_state_vector(rhs_file, rhs));
			test::support::ClassicPhaseJson payload{
					.convention = convention,
					.angles = {0.25, 0.25},
			};
			REQUIRE_FALSE(
					glz::write_file_json(payload, qsp_file.string(), std::string{}));
			REQUIRE(run_driver_solve_with_rhs(
							matrix_file, qsp_file, rhs_file, state_output, solution_output,
							QSVTMethod::Classic, 0.5, true) == EXIT_SUCCESS);
			CHECK(utils::io::state_vector::read_state_vector(state_output));
			CHECK(utils::io::state_vector::read_state_vector(solution_output));

			payload.angles = {0.25, -0.1, 0.25};
			REQUIRE_FALSE(
					glz::write_file_json(payload, qsp_file.string(), std::string{}));
			REQUIRE(run_driver_with_data_state(
							matrix_file, qsp_file, rhs_file, embedded_output,
							PostselectionMode::None, false, QSVTMethod::Classic) ==
			        EXIT_SUCCESS);
			CHECK(utils::io::state_vector::read_state_vector(embedded_output));
		}
	}
}

TEST_CASE("classic CLI enforces explicit solve phase parity before output",
          "[qsvt-driver][integration][solve][.cli-parity]") {
	for (auto const convention : {"pyqsp-wx-symmetric", "pyqsp-wx-laurent"}) {
		for (auto const& angles : {std::vector<double>{0.25},
		                           std::vector<double>{0.25, 0.25},
		                           std::vector<double>{0.25, -0.1, 0.25}}) {
			DYNAMIC_SECTION(convention << ": degree " << angles.size() - 1) {
				auto sandbox = TestSandbox{"cli-solve-phase-parity"};
				auto const matrix_file = sandbox.file("matrix", ".h5");
				auto const rhs_file = sandbox.file("rhs", ".h5");
				auto const qsp_file = sandbox.file("phases", ".json");
				auto const state_output = sandbox.file("state", ".h5");
				auto const solution_output = sandbox.file("solution", ".h5");
				Eigen::Matrix2d const matrix =
						(Eigen::Matrix2d{} << 0.82, 0.18, -0.14, 0.63).finished();
				Eigen::Vector2cd const rhs =
						Eigen::Vector2cd{std::complex<double>{0.63, 0.12},
						                std::complex<double>{-0.21, 0.74}}
								.normalized();
				write_dense_matrix_h5(matrix_file, matrix);
				REQUIRE(utils::io::state_vector::write_state_vector(rhs_file, rhs));
				test::support::ClassicPhaseJson const payload{
						.convention = convention,
						.angles = angles,
				};
				REQUIRE_FALSE(
						glz::write_file_json(payload, qsp_file.string(), std::string{}));

				auto command = shell_argument(QSVT_PARITY_CMAKE_COMMAND);
				for (auto const& argument : std::array{
				             std::string{"-DQSVT_BIN="} + QSVT_PARITY_CLI_EXECUTABLE,
				             "-DMATRIX=" + matrix_file.generic_string(),
				             "-DRHS=" + rhs_file.generic_string(),
				             "-DQSP=" + qsp_file.generic_string(),
				             "-DSTATE_OUTPUT=" + state_output.generic_string(),
				             "-DSOLUTION_OUTPUT=" + solution_output.generic_string(),
				             "-DDEGREE=" + std::to_string(angles.size() - 1)}) {
					command += " " + shell_argument(argument);
				}
				command += " -P " + shell_argument(QSVT_PARITY_CLI_SCRIPT);
#if defined(_WIN32)
				command = '"' + command + '"';
#endif
				REQUIRE(std::system(command.c_str()) == EXIT_SUCCESS);
			}
		}
	}
}

TEST_CASE(
		"solve workflow applies inverse polynomial end-to-end for both methods",
		"[qsvt-driver][integration][solve][inverse]") {
	auto sandbox = TestSandbox{"driver-test"};
	// Nontrivial conditioned case: kappa = 2.
	Eigen::Matrix2cd matrix = Eigen::Matrix2cd::Zero();
	matrix(0, 0) = 1.0;
	matrix(1, 1) = 0.5;

	auto matrix_file = sandbox.file("matrix", ".h5");
	auto qsp_file = sandbox.file("gqsp", ".json");
	write_dense_matrix_h5(matrix_file, matrix.real());
	write_inverse_poly_json(qsp_file);
	auto const& family = explicit_inverse_family();

	auto input_state_file = sandbox.file("state-in", ".h5");

	Eigen::Vector2cd input;
	input << std::complex<double>{0.63, 0.12}, std::complex<double>{-0.21, 0.74};
	input.normalize();
	REQUIRE(utils::io::state_vector::write_state_vector(input_state_file,
	                                                    input));
	Eigen::Vector2cd expected =
			(expected_inverse_operator(matrix, family) * input).normalized();

	for (auto method : {QSVTMethod::Generalized, QSVTMethod::Classic}) {
		auto output_state_file = sandbox.file(method == QSVTMethod::Generalized
		                               ? "state-out-gqsvt"
		                               : "state-out-qsvt",
		                           ".h5");
		int const rc = run_driver_solve_with_rhs(
				matrix_file, qsp_file, input_state_file,
				output_state_file, std::nullopt, method, family.reciprocal_scale,
				true);
		REQUIRE(rc == EXIT_SUCCESS);

		auto output_state =
				utils::io::state_vector::read_state_vector(output_state_file);
		REQUIRE(output_state);
		REQUIRE(output_state->size() == 2);
		Eigen::Vector2cd actual = *output_state;
		actual = align_global_phase(actual, expected);
		REQUIRE((actual - expected).norm() < 1e-3);
	}
}

TEST_CASE("Generalized default inverse uses reflection solving",
          "[qsvt-driver][integration][solve][reflection]") {
	auto sandbox = TestSandbox{"driver-test"};
	Eigen::Matrix2cd matrix = Eigen::Matrix2cd::Zero();
	matrix(0, 0) = 1.0;
	matrix(1, 1) = 0.5;

	auto matrix_file = sandbox.file("matrix", ".h5");
	auto input_state_file = sandbox.file("rhs", ".h5");
	auto output_state_file = sandbox.file("state-out", ".h5");

	write_dense_matrix_h5(matrix_file, matrix.real());

	Eigen::Vector2cd rhs;
	rhs << std::complex<double>{1.0, 0.0}, std::complex<double>{0.0, 0.0};
	REQUIRE(
			utils::io::state_vector::write_state_vector(input_state_file, rhs));

	int const rc_without_fallback = run_driver_solve_with_rhs(
			matrix_file, std::nullopt, input_state_file,
			output_state_file, std::nullopt, QSVTMethod::Generalized);
	REQUIRE(rc_without_fallback == EXIT_SUCCESS);
}

TEST_CASE("Inverse catalog selection rounds condition numbers upward",
          "[qsvt-driver][inverse-catalog][selection]") {
	auto sandbox = TestSandbox{"driver-test"};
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

TEST_CASE("Inverse catalog selection honors exact and minimum buckets",
          "[qsvt-driver][inverse-catalog][selection]") {
	auto sandbox = TestSandbox{"driver-test"};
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

TEST_CASE(
		"Pennylane inverse catalog rejects condition numbers above the supported "
		"range",
		"[qsvt-driver][inverse-catalog][selection]") {
	auto sandbox = TestSandbox{"driver-test"};
	auto plan = utils::reader::inverse::PennylaneInverseCatalog::
			select_for_condition_number(2000.0, 0.01);
	REQUIRE_FALSE(plan);
	CHECK(plan.error().find("1500") != std::string::npos);
}

TEST_CASE("Default inverse uses the selected catalog scale",
          "[qsvt-driver][integration][solve][inverse-catalog]") {
	auto sandbox = TestSandbox{"driver-test"};
	Eigen::Matrix2d matrix = Eigen::Matrix2d::Zero();
	matrix(0, 0) = 1.0;
	matrix(1, 1) = 0.2;

	auto matrix_file = sandbox.file("matrix", ".h5");
	auto rhs_file = sandbox.file("rhs", ".h5");
	auto solution_output = sandbox.file("solve-solution", ".h5");
	write_dense_matrix_h5(matrix_file, matrix);

	Eigen::Vector2cd rhs = Eigen::Vector2cd::Zero();
	rhs(1) = std::complex<double>{1.0, 0.0};
	REQUIRE(utils::io::state_vector::write_state_vector(rhs_file, rhs));

	REQUIRE(run_driver_solve_with_rhs(
							matrix_file, std::nullopt, rhs_file, std::nullopt,
							solution_output, QSVTMethod::Generalized, 0.73, true, 0.01,
							false) == EXIT_SUCCESS);

	auto solution =
			utils::io::state_vector::read_state_vector(solution_output);
	REQUIRE(solution);
	REQUIRE(solution->size() == 2);

	Eigen::VectorXcd const expected =
			expected_default_inverse_operator(matrix.cast<std::complex<double>>()) *
			rhs;
	auto aligned = align_global_phase(*solution, expected);
	CHECK((aligned - expected).norm() < 1e-3);
}

TEST_CASE("Classic and generalized solves agree on a contractive polynomial",
          "[qsvt-driver][integration][solve][agreement]") {
	auto sandbox = TestSandbox{"driver-test"};
	Eigen::Matrix2cd matrix = Eigen::Matrix2cd::Zero();
	matrix(0, 0) = 0.9;
	matrix(1, 1) = -0.4;

	auto matrix_file = sandbox.file("matrix", ".h5");
	auto qsp_file = sandbox.file("poly", ".json");
	auto input_state_file = sandbox.file("rhs", ".h5");
	auto generalized_output = sandbox.file("solve-gqsvt", ".h5");
	auto classic_output = sandbox.file("solve-qsvt", ".h5");

	write_dense_matrix_h5(matrix_file, matrix.real());
	write_polynomial_json(qsp_file, {0.0, 0.0, 0.0, 0.5},
	                      utils::reader::json::Basis::Monomial);

	Eigen::Vector2cd rhs;
	rhs << std::complex<double>{0.54, -0.11}, std::complex<double>{-0.28, 0.79};
	rhs.normalize();
	REQUIRE(
			utils::io::state_vector::write_state_vector(input_state_file, rhs));

	double const alpha = matrix.jacobiSvd().singularValues()(0);
	Eigen::Vector2cd const expected =
			(0.5 * (matrix / alpha) * (matrix / alpha) * (matrix / alpha) * rhs)
					.normalized();

	REQUIRE(run_driver_solve_with_rhs(matrix_file, qsp_file,
	                                  input_state_file,
	                                  generalized_output, std::nullopt,
	                                  QSVTMethod::Generalized) == EXIT_SUCCESS);
	REQUIRE(run_driver_solve_with_rhs(matrix_file, qsp_file,
	                                  input_state_file, classic_output,
	                                  std::nullopt,
	                                  QSVTMethod::Classic) == EXIT_SUCCESS);

	auto generalized_state =
			utils::io::state_vector::read_state_vector(generalized_output);
	auto classic_state =
			utils::io::state_vector::read_state_vector(classic_output);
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

TEST_CASE("Default inverse reconstructs full-rank square systems",
          "[qsvt-driver][integration][solve][general-square]") {
	auto sandbox = TestSandbox{"driver-test"};
	std::array<Eigen::MatrixXd, 3> const matrices{
			(Eigen::Matrix2d{} << 0.82, 0.18, -0.14, 0.63).finished(),
			(Eigen::Matrix3d{} << 0.80, 0.10, -0.18, 0.12, 0.67, 0.36, 0.44, -0.15,
	     0.72)
					.finished(),
			(Eigen::Matrix4d{} << 0.85, -0.25, 0.10, 0.00, 0.05, 0.62, -0.18, 0.35,
	     -0.11, 0.09, 0.74, 0.21, 0.08, -0.17, 0.12, 0.68)
					.finished(),
	};

	for (auto const& matrix_real : matrices) {
		Eigen::MatrixXcd const matrix = matrix_real.cast<std::complex<double>>();
		Eigen::VectorXcd rhs(matrix.rows());
		for (Eigen::Index idx = 0; idx < rhs.size(); ++idx) {
			rhs(idx) = std::complex<double>{0.23 * static_cast<double>(idx + 1),
			                                (idx & 1) == 0 ? -0.11 : 0.07};
		}

		Eigen::VectorXcd const expected_solution =
				expected_default_inverse_operator(matrix) * rhs;
		Eigen::VectorXcd const expected_state = expected_solution.normalized();

		auto matrix_file = sandbox.file("matrix", ".h5");
		auto rhs_file = sandbox.file("rhs", ".h5");
		write_dense_matrix_h5(matrix_file, matrix_real);
		REQUIRE(utils::io::state_vector::write_state_vector(rhs_file, rhs));

		for (auto method : {QSVTMethod::Generalized, QSVTMethod::Classic}) {
			auto state_output = sandbox.file(method == QSVTMethod::Generalized
			                          ? "solve-state-gqsvt"
			                          : "solve-state-qsvt",
			                      ".h5");
			auto solution_output = sandbox.file(method == QSVTMethod::Generalized
			                             ? "solve-vector-gqsvt"
			                             : "solve-vector-qsvt",
			                         ".h5");

			REQUIRE(run_driver_solve_with_rhs(matrix_file, std::nullopt,
			                                  rhs_file, state_output,
			                                  solution_output,
			                                  method) == EXIT_SUCCESS);

			auto actual_state =
					utils::io::state_vector::read_state_vector(state_output);
			auto actual_solution =
					utils::io::state_vector::read_state_vector(solution_output);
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
			INFO("method=" << (method == QSVTMethod::Generalized ? "generalized"
			                                                     : "classic"));
			INFO("solution_rel_error=" << solution_rel_error);

			REQUIRE(solution_rel_error < 5e-2);
			REQUIRE((aligned_state - expected_state).norm() < 5e-2);
		}
	}
}

TEST_CASE(
		"solve workflow reconstructs inverse operators on seeded general square "
		"matrices",
		"[qsvt-driver][integration][solve][seeded][general-square]") {
	auto sandbox = TestSandbox{"driver-test"};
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

			auto matrix_file = sandbox.file("matrix", ".h5");
			write_dense_matrix_h5(matrix_file, matrix_real);

			for (auto const method : {QSVTMethod::Generalized, QSVTMethod::Classic}) {
				Eigen::MatrixXcd actual_inverse = reconstruct_solve_operator(
						sandbox, matrix_file, std::nullopt, size, method);
				actual_inverse = align_global_phase(actual_inverse, expected_inverse);
				double const operator_rel_error =
						(actual_inverse - expected_inverse).norm() /
						expected_inverse.norm();

				auto const outputs =
						solve_from_rhs(sandbox, matrix_file, std::nullopt, rhs, method);
				Eigen::VectorXcd actual_solution =
						align_global_phase(outputs.solution, expected_solution);
				Eigen::VectorXcd actual_state =
						align_global_phase(outputs.state, expected_state);

				double const solution_rel_error =
						(actual_solution - expected_solution).norm() /
						expected_solution.norm();

				INFO("seed=" << seed);
				INFO("shape=" << size << "x" << size);
				INFO("method=" << (method == QSVTMethod::Generalized ? "generalized"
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
	auto sandbox = TestSandbox{"driver-test"};
	Eigen::Matrix3d const matrix =
			(Eigen::Matrix3d{} << 1.0, 2.0, -1.0, 2.0, 4.0, -2.0, -1.0, -2.0, 1.0)
					.finished();
	Eigen::Vector3cd rhs;
	rhs << std::complex<double>{1.0, 0.0}, std::complex<double>{0.0, 1.0},
			std::complex<double>{0.5, -0.25};

	auto matrix_file = sandbox.file("rank-deficient", ".h5");
	auto rhs_file = sandbox.file("rhs", ".h5");
	write_dense_matrix_h5(matrix_file, matrix);
	REQUIRE(utils::io::state_vector::write_state_vector(rhs_file, rhs));

	REQUIRE(run_driver_solve_with_rhs(matrix_file, std::nullopt,
	                                  rhs_file, std::nullopt, std::nullopt,
	                                  QSVTMethod::Generalized) == EXIT_FAILURE);
	REQUIRE(run_driver_solve_with_rhs(matrix_file, std::nullopt,
	                                  rhs_file, std::nullopt, std::nullopt,
	                                  QSVTMethod::Classic) == EXIT_FAILURE);
}

TEST_CASE("solve workflow rejects non-square matrices",
          "[qsvt-driver][integration][solve][square-only]") {
	auto sandbox = TestSandbox{"driver-test"};
	Eigen::Matrix<double, 3, 2> const matrix =
			(Eigen::Matrix<double, 3, 2>{} << 1.0, 2.0, 2.0, 4.0, -1.0, -2.0)
					.finished();
	Eigen::Vector3cd rhs;
	rhs << std::complex<double>{1.0, 0.0}, std::complex<double>{0.0, 1.0},
			std::complex<double>{0.5, -0.25};

	auto matrix_file = sandbox.file("non-square", ".h5");
	auto rhs_file = sandbox.file("rhs", ".h5");
	write_dense_matrix_h5(matrix_file, matrix);
	REQUIRE(utils::io::state_vector::write_state_vector(rhs_file, rhs));

	REQUIRE(run_driver_solve_with_rhs(matrix_file, std::nullopt,
	                                  rhs_file, std::nullopt, std::nullopt,
	                                  QSVTMethod::Generalized) == EXIT_FAILURE);
	REQUIRE(run_driver_solve_with_rhs(matrix_file, std::nullopt,
	                                  rhs_file, std::nullopt, std::nullopt,
	                                  QSVTMethod::Classic) == EXIT_FAILURE);
}

TEST_CASE("solve preserves physical amplitudes when the scale product overflows",
          "[qsvt-driver][integration][solve][physical-range]") {
	for (int const rhs_exponent : {100, 0}) {
		DYNAMIC_SECTION("RHS exponent " << rhs_exponent) {
			auto sandbox = TestSandbox{"solve-physical-range"};
			auto const matrix_file = sandbox.file("matrix", ".h5");
			auto const rhs_file = sandbox.file("rhs", ".h5");
			auto const qsp_file = sandbox.file("linear-phases", ".json");
			auto const solution_output = sandbox.file("solution", ".h5");
			write_dense_matrix_h5(matrix_file, 4.0 * Eigen::Matrix2d::Identity());
			// Im(U_00) = x for these degree-one symmetric Wx phases.
			write_qsp_angles_json(qsp_file, {std::numbers::pi / 4.0,
			                                 std::numbers::pi / 4.0});
			Eigen::Vector2cd const reference{
					std::complex<double>{3.0, 4.0},
					std::complex<double>{-4.0, 3.0}};
			Eigen::Vector2cd const rhs = reference * std::scalbn(1.0, rhs_exponent);
			REQUIRE(utils::io::state_vector::write_state_vector(rhs_file, rhs));

			REQUIRE(run_driver_solve_with_rhs(
							matrix_file, qsp_file, rhs_file, std::nullopt, solution_output,
							QSVTMethod::Classic, std::scalbn(1.0, 1023), true) ==
			        EXIT_SUCCESS);
			auto solution =
					utils::io::state_vector::read_state_vector(solution_output);
			REQUIRE(solution);
			REQUIRE(solution->size() == reference.size());
			REQUIRE(solution->allFinite());
			for (auto const value : *solution) {
				CHECK(value.real() != 0.0);
				CHECK(value.imag() != 0.0);
				if (rhs_exponent == 0) {
					CHECK(std::fpclassify(value.real()) == FP_SUBNORMAL);
					CHECK(std::fpclassify(value.imag()) == FP_SUBNORMAL);
				}
			}
			// The exact physical vector is reference * 2^(rhs_exponent - 1025).
			// Scale components independently so even the subnormal case is compared
			// at unit magnitude without squared-norm underflow or a huge multiplier.
			Eigen::Vector2cd const rescaled = solution->unaryExpr([&](auto value) {
				return std::complex<double>{
						std::scalbn(value.real(), 1025 - rhs_exponent),
						std::scalbn(value.imag(), 1025 - rhs_exponent)};
			});
			CHECK((align_global_phase(rescaled, reference) - reference).norm() <
			      1e-12);
		}
	}
}

TEST_CASE("solve state output preserves direction independently of physical range",
          "[qsvt-driver][integration][solve][state-range]") {
	struct ScaleCase {
		char const* name;
		int sigma_exponent;
		int reciprocal_exponent;
		int rhs_exponent;
	};
	for (auto const& scale : {
			 ScaleCase{"ordinary", 2, 1, 0},
			 ScaleCase{"large reciprocal", 2, 1023, 100},
			 ScaleCase{"subnormal physical vector", 2, 1023, 0},
			 ScaleCase{"unrepresentable physical vector", 100, 1023, 0},
			 ScaleCase{"small reciprocal and large RHS", 2, -49, 500}}) {
		DYNAMIC_SECTION(scale.name) {
			auto sandbox = TestSandbox{"solve-state-range"};
			auto const matrix_file = sandbox.file("matrix", ".h5");
			auto const rhs_file = sandbox.file("rhs", ".h5");
			auto const qsp_file = sandbox.file("linear-phases", ".json");
			auto const state_output = sandbox.file("state", ".h5");
			write_dense_matrix_h5(
					matrix_file,
					std::scalbn(1.0, scale.sigma_exponent) * Eigen::Matrix2d::Identity());
			write_qsp_angles_json(qsp_file, {std::numbers::pi / 4.0,
			                                 std::numbers::pi / 4.0});
			Eigen::Vector2cd const reference{
					std::complex<double>{3.0, 4.0},
					std::complex<double>{-4.0, 3.0}};
			Eigen::Vector2cd const rhs =
					reference * std::scalbn(1.0, scale.rhs_exponent);
			REQUIRE(utils::io::state_vector::write_state_vector(rhs_file, rhs));

			REQUIRE(run_driver_solve_with_rhs(
							matrix_file, qsp_file, rhs_file, state_output, std::nullopt,
							QSVTMethod::Classic,
							std::scalbn(1.0, scale.reciprocal_exponent), true) ==
			        EXIT_SUCCESS);
			auto state = utils::io::state_vector::read_state_vector(state_output);
			REQUIRE(state);
			REQUIRE(state->size() == reference.size());
			REQUIRE(state->allFinite());
			Eigen::Vector2cd const expected = reference / std::sqrt(50.0);
			CHECK((align_global_phase(Eigen::Vector2cd{*state}, expected) - expected)
			              .norm() < 1e-12);
		}
	}
}

TEST_CASE("solve normalizes a tiny nonzero extracted response",
          "[qsvt-driver][integration][solve][state-tiny-response]") {
	for (bool const request_physical : {false, true}) {
		DYNAMIC_SECTION("physical solution requested: " << request_physical) {
			auto sandbox = TestSandbox{"solve-state-tiny-response"};
			auto const matrix_file = sandbox.file("matrix", ".h5");
			auto const rhs_file = sandbox.file("rhs", ".h5");
			auto const qsp_file = sandbox.file("tiny-phases", ".json");
			auto const state_output = sandbox.file("state", ".h5");
			auto const solution_output = sandbox.file("solution", ".h5");
			write_dense_matrix_h5(matrix_file, 4.0 * Eigen::Matrix2d::Identity());
			// The degree-one response at x = 1 is sin(2^-51), below the
			// former absolute normalization cutoff but finite and nonzero.
			write_qsp_angles_json(qsp_file,
			                      {std::scalbn(1.0, -52), std::scalbn(1.0, -52)});
			Eigen::Vector2cd const rhs{std::complex<double>{3.0, 4.0},
			                           std::complex<double>{-4.0, 3.0}};
			REQUIRE(utils::io::state_vector::write_state_vector(rhs_file, rhs));
			REQUIRE(run_driver_solve_with_rhs(
						matrix_file, qsp_file, rhs_file, state_output,
						request_physical ? std::optional{solution_output} : std::nullopt,
						QSVTMethod::Classic, std::scalbn(1.0, -49), true) ==
			        EXIT_SUCCESS);

			auto state = utils::io::state_vector::read_state_vector(state_output);
			REQUIRE(state);
			REQUIRE(state->size() == rhs.size());
			REQUIRE(state->allFinite());
			Eigen::Vector2cd const expected = rhs / std::sqrt(50.0);
			CHECK((align_global_phase(Eigen::Vector2cd{*state}, expected) - expected)
			              .norm() < 1e-12);
			if (request_physical) {
				auto solution =
						utils::io::state_vector::read_state_vector(solution_output);
				REQUIRE(solution);
				REQUIRE(solution->size() == rhs.size());
				REQUIRE(solution->allFinite());
				CHECK(solution->norm() > 0.0);
			} else {
				CHECK_FALSE(std::filesystem::exists(solution_output));
			}
		}
	}
}

TEST_CASE("solve rejects unrepresentable physical output before writing files",
          "[qsvt-driver][integration][solve][physical-unrepresentable]") {
	for (bool const request_state : {false, true}) {
		DYNAMIC_SECTION("normalized state requested: " << request_state) {
			auto sandbox = TestSandbox{"solve-physical-unrepresentable"};
			auto const matrix_file = sandbox.file("matrix", ".h5");
			auto const rhs_file = sandbox.file("rhs", ".h5");
			auto const qsp_file = sandbox.file("linear-phases", ".json");
			auto const state_output = sandbox.file("state", ".h5");
			auto const solution_output = sandbox.file("solution", ".h5");
			write_dense_matrix_h5(
					matrix_file, std::scalbn(1.0, 100) * Eigen::Matrix2d::Identity());
			write_qsp_angles_json(qsp_file, {std::numbers::pi / 4.0,
			                                 std::numbers::pi / 4.0});
			Eigen::Vector2cd const rhs{
					std::complex<double>{3.0, 4.0},
					std::complex<double>{-4.0, 3.0}};
			REQUIRE(utils::io::state_vector::write_state_vector(rhs_file, rhs));

			// Each nonzero physical component is 3 or 4 times 2^-1123,
			// below the smallest binary64 subnormal. The state-only counterpart
			// above remains a valid direction, but a physical request must fail.
			CHECK(run_driver_solve_with_rhs(
							matrix_file, qsp_file, rhs_file,
							request_state ? std::optional{state_output} : std::nullopt,
							solution_output, QSVTMethod::Classic,
							std::scalbn(1.0, 1023), true) == EXIT_FAILURE);
			CHECK_FALSE(std::filesystem::exists(solution_output));
			CHECK_FALSE(std::filesystem::exists(state_output));
		}
	}
}

TEST_CASE("solve preserves ordinary and small signed physical scales",
          "[qsvt-driver][integration][solve][physical-scale-controls]") {
	for (auto const& [reciprocal_exponent, rhs_exponent] :
	     {std::pair{1, 0}, std::pair{-49, 500}}) {
		DYNAMIC_SECTION("reciprocal exponent " << reciprocal_exponent) {
			auto sandbox = TestSandbox{"solve-physical-scale-controls"};
			auto const matrix_file = sandbox.file("matrix", ".h5");
			auto const rhs_file = sandbox.file("rhs", ".h5");
			auto const qsp_file = sandbox.file("linear-phases", ".json");
			write_dense_matrix_h5(matrix_file, 4.0 * Eigen::Matrix2d::Identity());
			write_qsp_angles_json(qsp_file,
			                      {std::numbers::pi / 4.0, std::numbers::pi / 4.0});
			Eigen::Vector2cd const reference{std::complex<double>{3.0, 4.0},
			                                 std::complex<double>{-4.0, 3.0}};
			REQUIRE(utils::io::state_vector::write_state_vector(
					rhs_file, reference * std::scalbn(1.0, rhs_exponent)));
			Eigen::Vector2cd positive_solution;
			Eigen::Vector2cd positive_state;
			for (double const sign : {1.0, -1.0}) {
				auto const solution_output = sandbox.file(
						sign > 0 ? "positive-solution" : "negative-solution", ".h5");
				auto const state_output =
						sandbox.file(sign > 0 ? "positive-state" : "negative-state", ".h5");
				REQUIRE(run_driver_solve_with_rhs(
										matrix_file, qsp_file, rhs_file, state_output,
										solution_output, QSVTMethod::Classic,
										sign * std::scalbn(1.0, reciprocal_exponent),
										true) == EXIT_SUCCESS);
				auto solution =
						utils::io::state_vector::read_state_vector(solution_output);
				auto state = utils::io::state_vector::read_state_vector(state_output);
				REQUIRE(solution);
				REQUIRE(state);
				REQUIRE(solution->size() == 2);
				REQUIRE(state->size() == 2);
				REQUIRE(solution->allFinite());
				REQUIRE(state->allFinite());
				// Physical amplitudes equal sign * reference * 2^(rhs - 2 -
				// reciprocal).
				Eigen::Vector2cd const rescaled = solution->unaryExpr([&](auto value) {
					int const exponent = 2 + reciprocal_exponent - rhs_exponent;
					return std::complex<double>{std::scalbn(value.real(), exponent),
					                            std::scalbn(value.imag(), exponent)};
				});
				CHECK((align_global_phase(rescaled, reference) - reference).norm() <
				      1e-12);
				Eigen::Vector2cd const expected_state = reference / std::sqrt(50.0);
				CHECK((align_global_phase(Eigen::Vector2cd{*state}, expected_state) -
				       expected_state)
				          .norm() < 1e-12);
				if (sign > 0) {
					positive_solution = rescaled;
					positive_state = *state;
				} else {
					CHECK((rescaled + positive_solution).norm() < 1e-12);
					CHECK((*state + positive_state).norm() < 1e-12);
				}
			}
		}
	}
}

TEST_CASE("solve allows individual physical components to round to zero",
          "[qsvt-driver][integration][solve][physical-component-rounding]") {
	auto sandbox = TestSandbox{"solve-physical-component-rounding"};
	auto const matrix_file = sandbox.file("matrix", ".h5");
	auto const rhs_file = sandbox.file("rhs", ".h5");
	auto const qsp_file = sandbox.file("linear-phases", ".json");
	auto const solution_output = sandbox.file("solution", ".h5");
	write_dense_matrix_h5(matrix_file, 4.0 * Eigen::Matrix2d::Identity());
	write_qsp_angles_json(qsp_file,
	                      {std::numbers::pi / 4.0, std::numbers::pi / 4.0});
	Eigen::Vector2cd const rhs{
			std::complex<double>{3.0, 4.0},
			std::complex<double>{std::scalbn(1.0, -100), std::scalbn(1.0, -100)}};
	REQUIRE(utils::io::state_vector::write_state_vector(rhs_file, rhs));
	REQUIRE(run_driver_solve_with_rhs(matrix_file, qsp_file, rhs_file,
	                                  std::nullopt, solution_output,
	                                  QSVTMethod::Classic, std::scalbn(1.0, 1023),
	                                  true) == EXIT_SUCCESS);
	auto solution = utils::io::state_vector::read_state_vector(solution_output);
	REQUIRE(solution);
	REQUIRE(solution->size() == 2);
	REQUIRE(solution->allFinite());
	CHECK(std::fpclassify((*solution)(0).real()) == FP_SUBNORMAL);
	CHECK(std::fpclassify((*solution)(0).imag()) == FP_SUBNORMAL);
	CHECK((*solution)(1) == std::complex<double>{});
	Eigen::Vector2cd const rescaled = solution->unaryExpr([](auto value) {
		return std::complex<double>{std::scalbn(value.real(), 1025),
		                            std::scalbn(value.imag(), 1025)};
	});
	Eigen::Vector2cd const expected{std::complex<double>{3.0, 4.0},
	                                std::complex<double>{}};
	CHECK((align_global_phase(rescaled, expected) - expected).norm() < 1e-12);
}

TEST_CASE("classic CLI separates physical range from normalized state output",
          "[qsvt-driver][integration][solve][.cli-range]") {
	struct OutputCase {
		char const* name;
		int sigma_exponent;
		int reciprocal_exponent;
		bool physical;
		bool state;
		bool success;
	};
	for (auto const& request :
	     {OutputCase{"ordinary outputs", 2, 1, true, true, true},
	      OutputCase{"subnormal physical output", 2, 1023, true, true, true},
	      OutputCase{"state-only below physical range", 100, 1023, false, true,
	                 true},
	      OutputCase{"physical below range", 100, 1023, true, false, false},
	      OutputCase{"both outputs below range", 100, 1023, true, true, false}}) {
		DYNAMIC_SECTION(request.name) {
			auto sandbox = TestSandbox{"cli-solve-output-range"};
			auto const matrix_file = sandbox.file("matrix", ".h5");
			auto const rhs_file = sandbox.file("rhs", ".h5");
			auto const qsp_file = sandbox.file("linear-phases", ".json");
			auto const state_output = sandbox.file("state", ".h5");
			auto const solution_output = sandbox.file("solution", ".h5");
			write_dense_matrix_h5(matrix_file,
			                      std::scalbn(1.0, request.sigma_exponent) *
			                          Eigen::Matrix2d::Identity());
			write_qsp_angles_json(qsp_file,
			                      {std::numbers::pi / 4.0, std::numbers::pi / 4.0});
			Eigen::Vector2cd const reference{std::complex<double>{3.0, 4.0},
			                                 std::complex<double>{-4.0, 3.0}};
			REQUIRE(utils::io::state_vector::write_state_vector(rhs_file, reference));
			auto scale = std::ostringstream{};
			scale << std::setprecision(std::numeric_limits<double>::max_digits10)
			      << std::scalbn(1.0, request.reciprocal_exponent);
			auto command = shell_argument(QSVT_RANGE_CMAKE_COMMAND);
			for (auto const& argument :
			     std::array{std::string{"-DQSVT_BIN="} + QSVT_RANGE_CLI_EXECUTABLE,
			                "-DMATRIX=" + matrix_file.generic_string(),
			                "-DRHS=" + rhs_file.generic_string(),
			                "-DQSP=" + qsp_file.generic_string(),
			                "-DSTATE_OUTPUT=" + state_output.generic_string(),
			                "-DSOLUTION_OUTPUT=" + solution_output.generic_string(),
			                "-DTRANSFORM_SCALE=" + scale.str(),
			                "-DPHYSICAL=" + std::to_string(request.physical),
			                "-DSTATE=" + std::to_string(request.state),
			                "-DEXPECT_SUCCESS=" + std::to_string(request.success)}) {
				command += " " + shell_argument(argument);
			}
			command += " -P " + shell_argument(QSVT_RANGE_CLI_SCRIPT);
#if defined(_WIN32)
			command = '"' + command + '"';
#endif
			REQUIRE(std::system(command.c_str()) == EXIT_SUCCESS);
			if (request.success && request.physical) {
				auto solution =
						utils::io::state_vector::read_state_vector(solution_output);
				REQUIRE(solution);
				REQUIRE(solution->size() == 2);
				REQUIRE(solution->allFinite());
				Eigen::Vector2cd const rescaled = solution->unaryExpr([&](auto value) {
					int const exponent =
							request.sigma_exponent + request.reciprocal_exponent;
					return std::complex<double>{std::scalbn(value.real(), exponent),
					                            std::scalbn(value.imag(), exponent)};
				});
				CHECK((align_global_phase(rescaled, reference) - reference).norm() <
				      1e-12);
			}
			if (request.success && request.state) {
				auto state = utils::io::state_vector::read_state_vector(state_output);
				REQUIRE(state);
				REQUIRE(state->size() == 2);
				REQUIRE(state->allFinite());
				Eigen::Vector2cd const expected = reference / std::sqrt(50.0);
				CHECK(
						(align_global_phase(Eigen::Vector2cd{*state}, expected) - expected)
								.norm() < 1e-12);
			}
		}
	}
}

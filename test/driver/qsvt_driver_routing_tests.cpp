#include "config/eigen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <Eigen/Dense>

#include <cstdlib>

import quest;
import quest.test.driver.qsvt;

using namespace quest;
using namespace test::driver::qsvt;

TEST_CASE("run_simulation generalized auto routes Hermitian polynomial inputs through the direct path",
          "[qsvt-driver][integration][poly][route][direct]") {
	Eigen::Matrix2d const matrix = (Eigen::Vector2d(-0.5, 1.0)).asDiagonal();
	TempPath matrix_file{"matrix", ".h5"};
	TempPath poly_file{"poly-odd", ".json"};
	TempPath data_file{"data", ".h5"};
	TempPath auto_output{"state-auto", ".h5"};
	TempPath direct_output{"state-direct", ".h5"};
	TempPath hermitianized_output{"state-hermitianized", ".h5"};
	write_dense_matrix_h5(matrix_file.path, matrix);
	write_polynomial_json(poly_file.path, {0.0, 0.5},
	                      utils::reader::json::Basis::Monomial);
	REQUIRE(utils::io::state_vector::write_state_vector(
			data_file.path, test::support::basis_state(2, 0)));

	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, poly_file.path, data_file.path, auto_output.path,
			        PostselectionMode::Auto, false, QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::Auto) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, poly_file.path, data_file.path, direct_output.path,
			        PostselectionMode::Auto, false, QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::DirectHermitian) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, poly_file.path, data_file.path,
			        hermitianized_output.path, PostselectionMode::Auto, false,
			        QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::Hermitianized) == EXIT_SUCCESS);

	auto auto_state = utils::io::state_vector::read_state_vector(auto_output.path);
	auto direct_state =
			utils::io::state_vector::read_state_vector(direct_output.path);
	auto hermitianized_state =
			utils::io::state_vector::read_state_vector(
					hermitianized_output.path);
	REQUIRE(auto_state.has_value());
	REQUIRE(direct_state.has_value());
	REQUIRE(hermitianized_state.has_value());
	REQUIRE(auto_state->size() == 8);
	REQUIRE(direct_state->size() == 8);
	REQUIRE(hermitianized_state->size() == 16);
	auto aligned_direct = align_global_phase(*direct_state, *auto_state);
	REQUIRE((aligned_direct - *auto_state).norm() < 1e-10);
}

TEST_CASE("run_simulation generalized auto routes non-Hermitian odd polynomials through multiplication",
          "[qsvt-driver][integration][poly][route][multiplication]") {
	Eigen::Matrix2d matrix = Eigen::Matrix2d::Zero();
	matrix(0, 1) = 1.0;
	TempPath matrix_file{"matrix", ".h5"};
	TempPath poly_file{"poly-odd", ".json"};
	TempPath data_file{"data", ".h5"};
	TempPath auto_output{"state-auto", ".h5"};
	TempPath multiplication_output{"state-multiplication", ".h5"};
	TempPath hermitianized_output{"state-hermitianized", ".h5"};
	write_dense_matrix_h5(matrix_file.path, matrix);
	write_polynomial_json(poly_file.path, {0.0, 0.5},
	                      utils::reader::json::Basis::Monomial);
	REQUIRE(utils::io::state_vector::write_state_vector(
			data_file.path, test::support::basis_state(2, 1)));

	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, poly_file.path, data_file.path, auto_output.path,
			        PostselectionMode::Auto, false, QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::Auto) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, poly_file.path, data_file.path,
			        multiplication_output.path, PostselectionMode::Auto, false,
			        QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::Multiplication) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, poly_file.path, data_file.path,
			        hermitianized_output.path, PostselectionMode::Auto, false,
			        QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::Hermitianized) == EXIT_SUCCESS);

	auto auto_state = utils::io::state_vector::read_state_vector(auto_output.path);
	auto multiplication_state =
			utils::io::state_vector::read_state_vector(
					multiplication_output.path);
	auto hermitianized_state =
			utils::io::state_vector::read_state_vector(
					hermitianized_output.path);
	REQUIRE(auto_state.has_value());
	REQUIRE(multiplication_state.has_value());
	REQUIRE(hermitianized_state.has_value());
	REQUIRE(auto_state->size() == multiplication_state->size());
	REQUIRE(auto_state->size() == hermitianized_state->size());
	auto aligned_multiplication =
			align_global_phase(*multiplication_state, *auto_state);
	REQUIRE((aligned_multiplication - *auto_state).norm() < 1e-10);
}

TEST_CASE("run_simulation keeps nonnegative Laurent payloads eligible for multiplication routing",
          "[qsvt-driver][integration][poly][laurent][route][multiplication]") {
	Eigen::Matrix2d matrix = Eigen::Matrix2d::Zero();
	matrix(0, 1) = 1.0;
	TempPath matrix_file{"matrix", ".h5"};
	TempPath poly_file{"poly-laurent-odd", ".json"};
	TempPath data_file{"data", ".h5"};
	TempPath auto_output{"state-auto", ".h5"};
	TempPath multiplication_output{"state-multiplication", ".h5"};
	TempPath monomial_output{"state-monomial", ".h5"};
	write_dense_matrix_h5(matrix_file.path, matrix);
	write_polynomial_json(poly_file.path, {0.5},
	                      utils::reader::json::Basis::Laurent, 1);
	REQUIRE(utils::io::state_vector::write_state_vector(
			data_file.path, test::support::basis_state(2, 1)));

	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, poly_file.path, data_file.path, auto_output.path,
			        PostselectionMode::Auto, false, QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::Auto) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, poly_file.path, data_file.path,
			        multiplication_output.path, PostselectionMode::Auto, false,
			        QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::Multiplication) == EXIT_SUCCESS);

	write_polynomial_json(poly_file.path, {0.0, 0.5},
	                      utils::reader::json::Basis::Monomial);
	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, poly_file.path, data_file.path,
			        monomial_output.path, PostselectionMode::Auto, false,
			        QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::Multiplication) == EXIT_SUCCESS);

	auto auto_state = utils::io::state_vector::read_state_vector(auto_output.path);
	auto multiplication_state =
			utils::io::state_vector::read_state_vector(
					multiplication_output.path);
	auto monomial_state =
			utils::io::state_vector::read_state_vector(monomial_output.path);
	REQUIRE(auto_state.has_value());
	REQUIRE(multiplication_state.has_value());
	REQUIRE(monomial_state.has_value());
	REQUIRE(auto_state->size() == multiplication_state->size());
	REQUIRE(auto_state->size() == monomial_state->size());
	auto aligned_multiplication =
			align_global_phase(*multiplication_state, *auto_state);
	REQUIRE((aligned_multiplication - *auto_state).norm() < 1e-10);
	auto aligned_monomial = align_global_phase(*monomial_state, *auto_state);
	REQUIRE((aligned_monomial - *auto_state).norm() < 1e-10);
}

TEST_CASE("run_simulation generalized auto routes non-Hermitian even polynomials through multiplication",
          "[qsvt-driver][integration][poly][route][even]") {
	Eigen::Matrix2d matrix = Eigen::Matrix2d::Zero();
	matrix(0, 1) = 1.0;
	TempPath matrix_file{"matrix", ".h5"};
	TempPath poly_file{"poly-even", ".json"};
	TempPath data_file{"data", ".h5"};
	TempPath auto_output{"state-auto", ".h5"};
	TempPath multiplication_output{"state-multiplication", ".h5"};
	write_dense_matrix_h5(matrix_file.path, matrix);
	write_polynomial_json(poly_file.path, {0.0, 0.0, 0.5},
	                      utils::reader::json::Basis::Monomial);
	REQUIRE(utils::io::state_vector::write_state_vector(
			data_file.path, test::support::basis_state(2, 1)));

	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, poly_file.path, data_file.path, auto_output.path,
			        PostselectionMode::Auto, false, QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::Auto) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, poly_file.path, data_file.path,
			        multiplication_output.path, PostselectionMode::Auto, false,
			        QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::Multiplication) == EXIT_SUCCESS);

	auto auto_state = utils::io::state_vector::read_state_vector(auto_output.path);
	auto multiplication_state =
			utils::io::state_vector::read_state_vector(
					multiplication_output.path);
	REQUIRE(auto_state.has_value());
	REQUIRE(multiplication_state.has_value());
	REQUIRE(auto_state->size() == multiplication_state->size());
	auto aligned_multiplication =
			align_global_phase(*multiplication_state, *auto_state);
	REQUIRE((aligned_multiplication - *auto_state).norm() < 1e-10);
}

TEST_CASE("run_simulation generalized auto keeps explicit GQSP inputs on the hermitianized non-Hermitian path",
          "[qsvt-driver][integration][gqsp][route][fallback]") {
	Eigen::Matrix2d matrix = Eigen::Matrix2d::Zero();
	matrix(0, 1) = 1.0;
	TempPath matrix_file{"matrix", ".h5"};
	TempPath gqsp_file{"gqsp", ".json"};
	TempPath data_file{"data", ".h5"};
	TempPath auto_output{"state-auto", ".h5"};
	TempPath hermitianized_output{"state-hermitianized", ".h5"};
	write_dense_matrix_h5(matrix_file.path, matrix);
	write_gqsp_angles_json(gqsp_file.path, {0.2, -0.1, 0.3}, {0.0, 0.1, -0.2});
	REQUIRE(utils::io::state_vector::write_state_vector(
			data_file.path, test::support::basis_state(2, 1)));

	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, gqsp_file.path, data_file.path, auto_output.path,
			        PostselectionMode::Auto, false, QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::Auto) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, gqsp_file.path, data_file.path,
			        hermitianized_output.path, PostselectionMode::Auto, false,
			        QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::Hermitianized) == EXIT_SUCCESS);

	auto auto_state = utils::io::state_vector::read_state_vector(auto_output.path);
	auto hermitianized_state =
			utils::io::state_vector::read_state_vector(
					hermitianized_output.path);
	REQUIRE(auto_state.has_value());
	REQUIRE(hermitianized_state.has_value());
	REQUIRE(auto_state->size() == 16);
	REQUIRE(hermitianized_state->size() == 16);
	auto aligned_hermitianized =
			align_global_phase(*hermitianized_state, *auto_state);
	REQUIRE((aligned_hermitianized - *auto_state).norm() < 1e-10);
}

TEST_CASE("run_simulation polynomial auto path is stable for simple 0.5x^n monomials",
          "[qsvt-driver][integration][poly][monomial]") {
	Eigen::Matrix4d const matrix = (Eigen::Vector4d(-1.0, -0.5, 0.5, 1.0)).asDiagonal();
	TempPath matrix_file{"matrix", ".h5"};
	write_dense_matrix_h5(matrix_file.path, matrix);

	for (int degree = 1; degree <= 5; ++degree) {
		std::vector<double> coeffs(static_cast<std::size_t>(degree + 1), 0.0);
		coeffs[static_cast<std::size_t>(degree)] = 0.5;
		TempPath poly_file{"poly-monomial", ".json"};
		write_polynomial_json(poly_file.path, coeffs,
		                      utils::reader::json::Basis::Monomial);

		qsvt::driver::CliConfig const cfg{
				.matrix_path = matrix_file.path,
				.qsp_input_path = poly_file.path,
				.verbose = false,
				.quiet = true,
				.workflow = WorkflowMode::Embedded,
				.state_file = std::nullopt,
				.data_state_file = std::nullopt,
				.preset_state = InitialStatePreset::Plus,
				.state_output = std::nullopt,
				.postselection = PostselectionMode::Auto,
		};
		REQUIRE(qsvt::driver::run_simulation(cfg) == EXIT_SUCCESS);
	}
}

TEST_CASE("run_simulation rejects non-contractive polynomial payload",
          "[qsvt-driver][integration][poly][invalid]") {
	Eigen::Matrix2d const identity = Eigen::Matrix2d::Identity();
	Eigen::MatrixXcd matrix_dynamic = identity.cast<std::complex<double>>();
	auto qubits_expected = qsvt::driver::detail::compute_required_qubits(matrix_dynamic);
	REQUIRE(qubits_expected);
	int const total_qubits = qubits_expected.value_or(0);
	REQUIRE(total_qubits > 0);

	TempPath matrix_file{"matrix", ".h5"};
	TempPath poly_file{"poly-invalid", ".json"};
	TempPath input_state_file{"state-in", ".h5"};
	TempPath output_state_file{"state-out", ".h5"};

	write_dense_matrix_h5(matrix_file.path, identity);
	write_polynomial_json(poly_file.path, {1.1},
	                      utils::reader::json::Basis::Monomial, 0);

	Eigen::Vector2cd input;
	input << std::complex<double>{1.0, 0.0}, std::complex<double>{0.0, 0.0};
	auto full_input = embed_right_isometry_input(input, total_qubits);
	REQUIRE(utils::io::state_vector::write_state_vector(input_state_file.path,
	                                                    full_input));

	int const rc = run_driver_with_state(matrix_file.path, poly_file.path,
	                                     input_state_file.path,
	                                     output_state_file.path,
	                                     PostselectionMode::None);
	REQUIRE(rc == EXIT_FAILURE);
}

TEST_CASE("run_simulation accepts Laurent payload with negative minimum order",
          "[qsvt-driver][integration][poly][laurent]") {
	Eigen::Matrix2d const identity = Eigen::Matrix2d::Identity();
	TempPath matrix_file{"matrix", ".h5"};
	TempPath laurent_poly_file{"poly-laurent", ".json"};
	TempPath data_file{"data-in", ".h5"};
	TempPath laurent_auto_output{"state-out-laurent-auto", ".h5"};
	TempPath laurent_direct_output{"state-out-laurent-direct", ".h5"};

	write_dense_matrix_h5(matrix_file.path, identity);
	write_polynomial_json(laurent_poly_file.path, {0.3, 0.4},
	                      utils::reader::json::Basis::Laurent, -1);

	Eigen::Vector2cd input;
	input << std::complex<double>{0.31, -0.21}, std::complex<double>{0.49, 0.77};
	input.normalize();
	REQUIRE(
			utils::io::state_vector::write_state_vector(data_file.path, input));

	int const rc_laurent_auto =
			run_driver_with_data_state(matrix_file.path, laurent_poly_file.path,
			                           data_file.path, laurent_auto_output.path,
			                           PostselectionMode::None);
	REQUIRE(rc_laurent_auto == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, laurent_poly_file.path, data_file.path,
			        laurent_direct_output.path, PostselectionMode::None, false,
			        QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::DirectHermitian) == EXIT_SUCCESS);

	auto laurent_auto_state =
			utils::io::state_vector::read_state_vector(laurent_auto_output.path);
	auto laurent_direct_state =
			utils::io::state_vector::read_state_vector(laurent_direct_output.path);
	REQUIRE(laurent_auto_state);
	REQUIRE(laurent_direct_state);
	REQUIRE(laurent_auto_state->size() == laurent_direct_state->size());
	auto aligned_direct =
			align_global_phase(*laurent_direct_state, *laurent_auto_state);
	REQUIRE((aligned_direct - *laurent_auto_state).norm() < 1e-10);
}

TEST_CASE("run_simulation preserves positive-offset Laurent payloads",
          "[qsvt-driver][integration][poly][laurent]") {
	Eigen::Matrix2d const matrix = (Eigen::Vector2d(0.25, -0.75)).asDiagonal();
	TempPath matrix_file{"matrix", ".h5"};
	TempPath positive_laurent_file{"poly-laurent-positive", ".json"};
	TempPath constant_laurent_file{"poly-laurent-constant", ".json"};
	TempPath data_file{"data-in", ".h5"};
	TempPath positive_output{"state-out-positive-laurent", ".h5"};
	TempPath constant_output{"state-out-constant-laurent", ".h5"};

	write_dense_matrix_h5(matrix_file.path, matrix);
	write_polynomial_json(positive_laurent_file.path, {0.5},
	                      utils::reader::json::Basis::Laurent, 2);
	write_polynomial_json(constant_laurent_file.path, {0.5},
	                      utils::reader::json::Basis::Laurent, 0);

	Eigen::Vector2cd input;
	input << std::complex<double>{0.38, -0.17},
			std::complex<double>{0.44, 0.79};
	input.normalize();
	REQUIRE(utils::io::state_vector::write_state_vector(data_file.path, input));

	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, positive_laurent_file.path, data_file.path,
			        positive_output.path, PostselectionMode::None, false,
			        QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::DirectHermitian) == EXIT_SUCCESS);
	REQUIRE(run_driver_with_data_state(
			        matrix_file.path, constant_laurent_file.path, data_file.path,
			        constant_output.path, PostselectionMode::None, false,
			        QSVTMethod::Generalized,
			        qsvt_tools::GQSVTStrategy::DirectHermitian) == EXIT_SUCCESS);

	auto positive_state =
			utils::io::state_vector::read_state_vector(positive_output.path);
	auto constant_state =
			utils::io::state_vector::read_state_vector(constant_output.path);
	REQUIRE(positive_state);
	REQUIRE(constant_state);
	REQUIRE(positive_state->size() == constant_state->size());

	auto aligned_constant =
			align_global_phase(*constant_state, *positive_state);
	REQUIRE((aligned_constant - *positive_state).norm() > 1e-3);
}

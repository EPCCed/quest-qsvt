#include "config/eigen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <Eigen/Dense>

#include <complex>
#include <cstdlib>
#include <vector>

import quest;
import quest.test.driver.qsvt;

using namespace quest;
using namespace test::driver::qsvt;

TEST_CASE("embedded workflow accepts serialized block encodings",
          "[qsvt-driver][integration][embedded][block-encoding]") {
	Eigen::Matrix<double, 3, 2> const matrix =
			(Eigen::Matrix<double, 3, 2>{} << 0.75, -0.10, 0.20, 0.61, -0.42, 0.08)
					.finished();

	TempPath matrix_file{"matrix", ".h5"};
	TempPath operator_file{"embedded-op", ".h5"};
	TempPath qsp_file{"poly", ".json"};
	TempPath data_file{"data", ".h5"};

	write_dense_matrix_h5(matrix_file.path, matrix);
	write_block_encoding_h5(operator_file.path,
	                        matrix.cast<std::complex<double>>());
	write_polynomial_json(qsp_file.path, {0.0, 0.5},
	                      utils::reader::json::Basis::Monomial);

	Eigen::Vector2cd data_state;
	data_state << std::complex<double>{0.81, -0.12}, std::complex<double>{0.41, 0.39};
	data_state.normalize();
	REQUIRE(utils::io::state_vector::write_state_vector(data_file.path, data_state));

	for (auto method : {QSVTMethod::Generalized, QSVTMethod::Classic}) {
		TempPath matrix_output{
				method == QSVTMethod::Generalized ? "embedded-matrix-gqsvt"
				                                  : "embedded-matrix-qsvt",
				".h5"};
		TempPath operator_output{
				method == QSVTMethod::Generalized ? "embedded-operator-gqsvt"
				                                  : "embedded-operator-qsvt",
				".h5"};

		REQUIRE(run_driver_with_data_state(matrix_file.path, qsp_file.path,
		                                   data_file.path, matrix_output.path,
		                                   PostselectionMode::None, false, method) ==
			        EXIT_SUCCESS);
		REQUIRE(run_driver_with_embedded_operator(operator_file.path, qsp_file.path,
		                                          data_file.path,
		                                          operator_output.path,
		                                          PostselectionMode::None, false,
		                                          method) == EXIT_SUCCESS);

		auto matrix_state =
				utils::io::state_vector::read_state_vector(matrix_output.path);
		auto operator_state =
				utils::io::state_vector::read_state_vector(operator_output.path);
		REQUIRE(matrix_state);
		REQUIRE(operator_state);

		Eigen::VectorXcd aligned_operator =
				align_global_phase(*operator_state, *matrix_state);
		REQUIRE((aligned_operator - *matrix_state).norm() < 1e-10);
	}
}

TEST_CASE("embedded classic QSP angle JSON applies the native QSVT convention",
          "[qsvt-driver][integration][qsp]") {
	Eigen::Matrix2d const identity = Eigen::Matrix2d::Identity();
	Eigen::MatrixXcd matrix_dynamic = identity.cast<std::complex<double>>();
	auto qubits_expected =
			qsvt::driver::detail::compute_required_qubits(matrix_dynamic,
			                                              QSVTMethod::Classic);
	REQUIRE(qubits_expected);
	int const total_qubits = qubits_expected.value_or(0);
	REQUIRE(total_qubits > 0);
	int const total_dim = 1 << total_qubits;

	std::vector<double> const qsp_angles{
			0.23, -0.41, 0.17, 0.29, -0.11,
	};

	TempPath matrix_file{"matrix", ".h5"};
	TempPath qsp_file{"qsp", ".json"};
	TempPath input_state_file{"state-in", ".h5"};
	TempPath output_state_file{"state-out", ".h5"};

	write_dense_matrix_h5(matrix_file.path, identity);
	write_qsp_angles_json(qsp_file.path, qsp_angles);

	Eigen::VectorXcd full_input = Eigen::VectorXcd::Zero(total_dim);
	full_input(0) = 1.0;
	REQUIRE(utils::io::state_vector::write_state_vector(input_state_file.path,
	                                                    full_input));

	int const rc = run_driver_with_state(matrix_file.path, qsp_file.path,
	                                     input_state_file.path,
	                                     output_state_file.path,
	                                     PostselectionMode::None,
	                                     false,
	                                     QSVTMethod::Classic);
	REQUIRE(rc == EXIT_SUCCESS);

	auto output_state =
			utils::io::state_vector::read_state_vector(output_state_file.path);
	REQUIRE(output_state);

	auto circuit =
			qsvt_tools::create_qsvt_circuit(matrix_dynamic, qsp_angles, 0.0);
	REQUIRE(circuit);
	Qureg qureg = createQureg(total_qubits);
	initZeroState(qureg);
	circuit->apply(qureg);
	Eigen::VectorXcd expected = qureg_amps_to_eigen(qureg);
	destroyQureg(qureg);

	auto aligned_output = align_global_phase(*output_state, expected);
	REQUIRE((aligned_output - expected).norm() < 1e-10);
}

TEST_CASE("run_simulation data-state-file embedding matches full state-file embedding",
          "[qsvt-driver][integration][state][data-state-file]") {
	Eigen::Matrix4d const identity = Eigen::Matrix4d::Identity();
	Eigen::MatrixXcd matrix_dynamic = identity.cast<std::complex<double>>();
	auto qubits_expected = qsvt::driver::detail::compute_required_qubits(
			matrix_dynamic, QSVTMethod::Classic);
	REQUIRE(qubits_expected);
	int const total_qubits = qubits_expected.value_or(0);
	REQUIRE(total_qubits > 0);

	std::vector<double> const qsp_angles{
			0.23, -0.41, 0.17, 0.29, -0.11,
	};

	TempPath matrix_file{"matrix", ".h5"};
	TempPath qsp_file{"qsp", ".json"};
	TempPath full_input_state_file{"state-in-full", ".h5"};
	TempPath data_input_state_file{"state-in-data", ".h5"};
	TempPath output_from_full_state{"state-out-full", ".h5"};
	TempPath output_from_data_state{"state-out-data", ".h5"};

	write_dense_matrix_h5(matrix_file.path, identity);
	write_qsp_angles_json(qsp_file.path, qsp_angles);

	Eigen::VectorXcd data_state(4);
	data_state << std::complex<double>{0.18257419, 0.0},
	        std::complex<double>{0.36514837, 0.0},
	        std::complex<double>{0.54772256, 0.0},
	        std::complex<double>{0.73029674, 0.0};
	data_state.normalize();
	REQUIRE(utils::io::state_vector::write_state_vector(data_input_state_file.path,
	                                                    data_state));

	auto full_input = embed_classic_input(data_state, total_qubits);
	REQUIRE(utils::io::state_vector::write_state_vector(full_input_state_file.path,
	                                                    full_input));

	int const rc_full = run_driver_with_state(matrix_file.path, qsp_file.path,
	                                          full_input_state_file.path,
	                                          output_from_full_state.path,
	                                          PostselectionMode::None, false,
	                                          QSVTMethod::Classic);
	REQUIRE(rc_full == EXIT_SUCCESS);

	int const rc_data = run_driver_with_data_state(matrix_file.path, qsp_file.path,
	                                               data_input_state_file.path,
	                                               output_from_data_state.path,
	                                               PostselectionMode::None, false,
	                                               QSVTMethod::Classic);
	REQUIRE(rc_data == EXIT_SUCCESS);

	auto out_full =
			utils::io::state_vector::read_state_vector(output_from_full_state.path);
	auto out_data =
			utils::io::state_vector::read_state_vector(output_from_data_state.path);
	REQUIRE(out_full);
	REQUIRE(out_data);
	auto aligned_data = align_global_phase(*out_data, *out_full);
	REQUIRE((aligned_data - *out_full).norm() < 1e-10);
}

TEST_CASE("run_simulation honors explicit postselection rejection for classic QSP angle input",
          "[qsvt-driver][integration][qsp][postselection]") {
	Eigen::Matrix2d const identity = Eigen::Matrix2d::Identity();
	Eigen::MatrixXcd matrix_dynamic = identity.cast<std::complex<double>>();
	auto qubits_expected = qsvt::driver::detail::compute_required_qubits(
			matrix_dynamic, QSVTMethod::Classic);
	REQUIRE(qubits_expected);
	int const total_qubits = qubits_expected.value_or(0);
	REQUIRE(total_qubits > 0);

	TempPath matrix_file{"matrix", ".h5"};
	TempPath qsp_file{"qsp", ".json"};
	TempPath input_state_file{"state-in", ".h5"};
	TempPath output_none{"state-out-none", ".h5"};
	TempPath output_odd{"state-out-odd", ".h5"};
	write_dense_matrix_h5(matrix_file.path, identity);
	write_qsp_angles_json(qsp_file.path, {0.3, -0.2, 0.1});
	Eigen::VectorXcd input_state = Eigen::VectorXcd::Zero(1 << total_qubits);
	input_state(0) = std::complex<double>{1.0, 0.0};
	REQUIRE(
			utils::io::state_vector::write_state_vector(input_state_file.path, input_state));

	int const rc_none = run_driver_with_state(matrix_file.path, qsp_file.path,
	                                          input_state_file.path,
	                                          output_none.path,
	                                          PostselectionMode::None, false,
	                                          QSVTMethod::Classic);
	REQUIRE(rc_none == EXIT_SUCCESS);

	int const rc_odd = run_driver_with_state(matrix_file.path, qsp_file.path,
	                                         input_state_file.path,
	                                         output_odd.path,
	                                         PostselectionMode::Odd, false,
	                                         QSVTMethod::Classic);
	REQUIRE(rc_odd == EXIT_FAILURE);
}

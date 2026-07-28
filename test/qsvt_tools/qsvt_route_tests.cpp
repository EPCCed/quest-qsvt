#include "qsvt_test_helpers.hpp"

TEST_CASE("GQSVT circuit construction validates dimensions",
          "[unit][qsvt][circuit]") {
	constexpr int matrix_size = 4;
	constexpr int num_angles = 4;
	auto controls = generate_test_controls(num_angles);

	SECTION("Hermitian matrix") {
		auto matrix = random_hermitian_matrix(matrix_size);
		auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
				matrix, admit_direct_controls(controls));
		REQUIRE(circuit_opt);
		CHECK(circuit_opt->size() >= static_cast<std::size_t>(num_angles));
		auto const& layout = require_gqsvt_layout(*circuit_opt);
		CHECK(layout.strategy == qsvt_tools::GQSVTStrategy::DirectHermitian);
		CHECK(layout.total_qubits() == query_qubits(matrix) + 1);
	}

	SECTION("Non-Hermitian matrix") {
		auto matrix = qsvt_tools::block_encoding::pad_matrix_to_power_of_2(
				random_matrix<std::complex<double>>(matrix_size, matrix_size));
		auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
				matrix, admit_direct_controls(controls));
		REQUIRE(circuit_opt);
		CHECK(circuit_opt->size() >= static_cast<std::size_t>(num_angles));
		auto const& layout = require_gqsvt_layout(*circuit_opt);
		CHECK(layout.strategy == qsvt_tools::GQSVTStrategy::Hermitianized);
		CHECK(layout.total_qubits() == query_qubits(matrix) + 2);
	}

	SECTION(
			"Rectangular matrix is lifted into a power-of-two ambient block "
			"encoding") {
		Eigen::MatrixXcd const matrix =
				random_matrix<std::complex<double>>(matrix_size + 2, matrix_size * 4);
		auto const encoding =
				qsvt_tools::block_encoding::create_block_encoding(matrix);
		REQUIRE(encoding);
		REQUIRE(utils::matrix::is_power_of_2(encoding->U.rows()));

		auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
				matrix, admit_direct_controls(controls));
		REQUIRE(circuit_opt);
		CHECK(circuit_opt->size() >= static_cast<std::size_t>(num_angles));
		auto const& layout = require_gqsvt_layout(*circuit_opt);
		CHECK(layout.strategy == qsvt_tools::GQSVTStrategy::Hermitianized);
		CHECK(layout.total_qubits() == query_qubits(matrix) + 2);
	}
}

TEST_CASE("Generalized routing records layout metadata",
          "[unit][qsvt][routing][layout]") {
	auto const controls = generate_test_controls(4);

	SECTION("Hermitian square inputs use the explicit direct Hermitian route") {
		auto const matrix = random_hermitian_matrix(4);
		auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
				matrix, admit_direct_controls(controls),
				qsvt_tools::GQSVTPostselection::None,
				qsvt_tools::GQSVTStrategy::DirectHermitian);
		REQUIRE(circuit_opt.has_value());
		REQUIRE(circuit_opt->gqsvt_layout().has_value());
		auto const& layout = circuit_opt->gqsvt_layout().value();
		CHECK(layout.strategy == qsvt_tools::GQSVTStrategy::DirectHermitian);
		CHECK(layout.total_qubits() == query_qubits(matrix) + 1);
		CHECK(layout.input.ancilla_state == std::vector<int>{0});
		CHECK(layout.input.query_qubits == std::vector<int>{1, 2, 3});
	}

	SECTION("Non-Hermitian explicit controls remain on the Hermitianized route") {
		Eigen::MatrixXcd const matrix = random_matrix<std::complex<double>>(4, 4);
		auto control_gates = generate_test_controls(3);

		auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
				matrix, admit_direct_controls(control_gates),
				qsvt_tools::GQSVTPostselection::Odd, qsvt_tools::GQSVTStrategy::Auto);
		REQUIRE(circuit_opt.has_value());
		REQUIRE(circuit_opt->gqsvt_layout().has_value());
		auto const& layout = circuit_opt->gqsvt_layout().value();
		CHECK(layout.strategy == qsvt_tools::GQSVTStrategy::Hermitianized);
		CHECK(layout.parity == qsvt_tools::GQSVTParity::Odd);
		REQUIRE(layout.output.has_value());
		CHECK(layout.output->ancilla_state == std::vector<int>{0, 0});
	}

	SECTION("Direct Hermitian rejects odd/even postselection") {
		auto const matrix = random_hermitian_matrix(4);
		for (auto const postselection : {qsvt_tools::GQSVTPostselection::Odd,
		                                 qsvt_tools::GQSVTPostselection::Even}) {
			auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
					matrix, admit_direct_controls(controls), postselection,
					qsvt_tools::GQSVTStrategy::DirectHermitian);
			CHECK_FALSE(circuit_opt.has_value());
		}
	}

	SECTION("Controlled generalized circuits shift layout metadata") {
		auto const matrix = random_hermitian_matrix(4);
		auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
				matrix, admit_direct_controls(controls),
				qsvt_tools::GQSVTPostselection::Even,
				qsvt_tools::GQSVTStrategy::Hermitianized);
		REQUIRE(circuit_opt.has_value());
		REQUIRE(circuit_opt->gqsvt_layout().has_value());

		auto controlled_result = circuit_opt->shifted(1).controlled({0}, {1});
		REQUIRE(controlled_result.has_value());
		auto const& controlled = controlled_result.value();
		REQUIRE(controlled.gqsvt_layout().has_value());

		auto const& original_layout = circuit_opt->gqsvt_layout().value();
		auto const& controlled_layout = controlled.gqsvt_layout().value();
		REQUIRE(original_layout.output.has_value());
		REQUIRE(controlled_layout.output.has_value());
		CHECK(controlled_layout.input.ancilla_qubits ==
		      std::vector<int>{original_layout.input.ancilla_qubits[0] + 1,
		                       original_layout.input.ancilla_qubits[1] + 1});
		CHECK(controlled_layout.query_qubits.front() ==
		      original_layout.query_qubits.front() + 1);
		CHECK(controlled_layout.output->query_qubits.front() ==
		      original_layout.output->query_qubits.front() + 1);
	}
}

TEST_CASE("GQSVT postselection fails on empty support",
          "[unit][qsvt][postselection]") {
	Eigen::MatrixXcd matrix = Eigen::MatrixXcd::Identity(2, 2);
	auto controls = generate_test_controls(3);

	auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
			matrix, admit_direct_controls(controls),
			qsvt_tools::GQSVTPostselection::Odd,
			qsvt_tools::GQSVTStrategy::Hermitianized);
	REQUIRE(circuit_opt.has_value());
	Qureg qureg = createQureg(require_gqsvt_layout(*circuit_opt).total_qubits());
	initZeroState(qureg);  // no support on |0,1> ancilla-preparation branch

	bool const success = qsvt_tools::apply_gqsvt(
			qureg, *circuit_opt, qsvt_tools::GQSVTPostselection::Odd, true);
	REQUIRE_FALSE(success);

	destroyQureg(qureg);
}

TEST_CASE("GQSVT inverse polynomial matches expected odd SVT on basis states",
          "[integration][qsvt][inverse][basis]") {
	auto [matrix, controls, expected_inverse] = inverse_poly_test_inputs();
	auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
			matrix, admit_direct_controls(controls),
			qsvt_tools::GQSVTPostselection::Odd, qsvt_tools::GQSVTStrategy::Auto);
	REQUIRE(circuit_opt.has_value());
	auto const& layout = require_gqsvt_layout(*circuit_opt);

	for (int basis_col = 0; basis_col < 2; ++basis_col) {
		Qureg qureg = createQureg(layout.total_qubits());
		Eigen::VectorXcd input =
				Eigen::VectorXcd::Zero(layout.input.isometry.cols());
		input(basis_col) = 1.0;
		set_qureg_state(qureg, embed_generalized_input(*circuit_opt, input));

		bool const success = qsvt_tools::apply_gqsvt(
				qureg, *circuit_opt, qsvt_tools::GQSVTPostselection::Odd, false);
		REQUIRE(success);

		Eigen::VectorXcd const output = extract_generalized_output(
				*circuit_opt, qureg, qsvt_tools::GQSVTPostselection::Odd);
		Eigen::Vector2cd const expected =
				expected_inverse * Eigen::Vector2cd::Unit(basis_col);
		INFO("basis_col=" << basis_col);
		INFO("output=" << output.transpose());
		INFO("expected=" << expected.transpose());

		REQUIRE_THAT(
				test::support::range_abs_diffs(
						std::vector<std::complex<double>>{output(0), output(1)},
						std::vector<std::complex<double>>{expected(0), expected(1)}),
				Catch::Matchers::AllMatch(
						Catch::Matchers::WithinAbs(0.0, kInverseTol)));

		destroyQureg(qureg);
	}
}

TEST_CASE("GQSVT inverse polynomial maps arbitrary state vector correctly",
          "[integration][qsvt][inverse][state]") {
	auto [matrix, controls, expected_inverse] = inverse_poly_test_inputs();
	auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
			matrix, admit_direct_controls(controls),
			qsvt_tools::GQSVTPostselection::Odd, qsvt_tools::GQSVTStrategy::Auto);
	REQUIRE(circuit_opt.has_value());
	auto const& layout = require_gqsvt_layout(*circuit_opt);

	Eigen::Vector2cd const input_small{complex_t{0.6, 0.2}, complex_t{-0.3, 0.7}};
	Eigen::Vector2cd const normalised_input = input_small / input_small.norm();

	Eigen::VectorXcd input = Eigen::VectorXcd::Zero(layout.input.isometry.cols());
	input(0) = normalised_input(0);
	input(1) = normalised_input(1);

	SECTION("Unnormalised postselected output equals A^{-1}|psi>") {
		Qureg qureg = createQureg(layout.total_qubits());
		set_qureg_state(qureg, embed_generalized_input(*circuit_opt, input));

		bool const success = qsvt_tools::apply_gqsvt(
				qureg, *circuit_opt, qsvt_tools::GQSVTPostselection::Odd, false);
		REQUIRE(success);

		Eigen::VectorXcd const output = extract_generalized_output(
				*circuit_opt, qureg, qsvt_tools::GQSVTPostselection::Odd);
		Eigen::Vector2cd const expected = expected_inverse * normalised_input;

		REQUIRE_THAT(
				test::support::range_abs_diffs(
						std::vector<std::complex<double>>{output(0), output(1)},
						std::vector<std::complex<double>>{expected(0), expected(1)}),
				Catch::Matchers::AllMatch(
						Catch::Matchers::WithinAbs(0.0, kInverseTol)));
		REQUIRE_THAT(std::abs(calcTotalProb(qureg) - expected.squaredNorm()),
		             Catch::Matchers::WithinAbs(0.0, kInverseTol));

		destroyQureg(qureg);
	}

	SECTION(
			"Renormalised postselected output matches normalised inverse action") {
		Qureg qureg = createQureg(layout.total_qubits());
		set_qureg_state(qureg, embed_generalized_input(*circuit_opt, input));

		bool const success = qsvt_tools::apply_gqsvt(
				qureg, *circuit_opt, qsvt_tools::GQSVTPostselection::Odd, true);
		REQUIRE(success);

		Eigen::VectorXcd const output = extract_generalized_output(
				*circuit_opt, qureg, qsvt_tools::GQSVTPostselection::Odd);
		Eigen::Vector2cd const expected =
				(expected_inverse * normalised_input).normalized();

		REQUIRE_THAT(
				test::support::range_abs_diffs(
						std::vector<std::complex<double>>{output(0), output(1)},
						std::vector<std::complex<double>>{expected(0), expected(1)}),
				Catch::Matchers::AllMatch(
						Catch::Matchers::WithinAbs(0.0, kInverseTol)));
		REQUIRE_THAT(std::abs(calcTotalProb(qureg) - 1.0),
		             Catch::Matchers::WithinAbs(0.0, 1e-10));

		destroyQureg(qureg);
	}
}

TEST_CASE(
		"Catalog inverse controls remain portable across matrices that share a "
		"family",
		"[integration][qsvt][inverse][portability]") {
	auto [fit_matrix_dynamic, controls, _] = inverse_poly_test_inputs();
	Eigen::Matrix2cd const fit_matrix = fit_matrix_dynamic;
	Eigen::Matrix2cd shifted_matrix = Eigen::Matrix2cd::Zero();
	shifted_matrix(0, 0) = 2.0;
	shifted_matrix(1, 1) = 2.7;

	Eigen::Vector2cd const input_small{complex_t{0.6, 0.2}, complex_t{-0.3, 0.7}};
	Eigen::Vector2cd const input_state = input_small / input_small.norm();

	double const fit_error =
			inverse_action_error(fit_matrix, controls, input_state);
	double const shifted_error =
			inverse_action_error(shifted_matrix, controls, input_state);

	REQUIRE(std::isfinite(fit_error));
	REQUIRE(std::isfinite(shifted_error));
	REQUIRE(fit_error < 1e-3);
	REQUIRE(shifted_error < 1e-3);
}

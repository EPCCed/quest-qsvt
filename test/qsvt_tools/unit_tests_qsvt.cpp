//
// Created by erich on 3/7/25.
//

#include "config/eigen.hpp"
#include "qsvt.hpp"
#include "test_helpers.hpp"

#include <quest.h>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>
#include <bit>
#include <cmath>
#include <complex>
#include <cstdint>
#include <limits>
#include <numbers>
#include <random>
#include <stdexcept>
#include <vector>
#include "utilities.hpp"

namespace {
using complex_t = std::complex<double>;
constexpr double kInverseTol = 2e-4;

template <typename Scalar>
auto random_matrix(int rows, int cols)
		-> Eigen::Matrix<Scalar, Eigen::Dynamic, Eigen::Dynamic> {
	static auto gen = test::support::make_rng(42U);

	Eigen::Matrix<Scalar, Eigen::Dynamic, Eigen::Dynamic> result(rows, cols);
	if constexpr (std::is_same_v<Scalar, std::complex<double>>) {
		for (int i = 0; i < rows; ++i) {
			for (int j = 0; j < cols; ++j) {
				result(i, j) = test::support::random_complex(gen);
			}
		}
	} else {
		for (int i = 0; i < rows; ++i) {
			for (int j = 0; j < cols; ++j) {
				result(i, j) = test::support::uniform_real(gen, -1.0, 1.0);
			}
		}
	}
	return result;
}

auto random_hermitian_matrix(int size) -> Eigen::MatrixXcd {
	static auto gen = test::support::make_rng(1337U);
	return test::support::random_hermitian_matrix(size, gen);
}

auto generate_test_angles(int num_angles) -> std::vector<std::pair<double, double>> {
	static auto gen = test::support::make_rng(7U);
	return test::support::random_angle_pairs(static_cast<std::size_t>(num_angles),
	                                         gen);
}

auto query_qubits(Eigen::MatrixXcd const& matrix) -> int {
	auto const encoding = qsvt_tools::block_encoding::create_block_encoding(matrix);
	if (!encoding) {
		throw std::runtime_error("failed to build block encoding for test matrix");
	}
	return static_cast<int>(std::countr_zero(
			static_cast<std::uint64_t>(encoding->U.rows())));
}

void set_odd_right_input(Qureg& qureg, Eigen::VectorXcd const& data_state) {
	std::vector<qcomp> amps(static_cast<std::size_t>(qureg.numAmps),
	                        qcomp{0.0, 0.0});
	for (int i = 0; i < data_state.size(); ++i) {
		qindex const idx = (static_cast<qindex>(i) << 2) | qindex{0b10};
		amps[static_cast<std::size_t>(idx)] = data_state(i);
	}
	setQuregAmps(qureg, 0, amps);
}

auto extract_data_block(Qureg qureg, int herm_ancilla_state) -> Eigen::VectorXcd {
	auto amps = getQuregAmps(qureg, 0, qureg.numAmps);
	int const dim = 1 << (qureg.numQubits - 2);
	Eigen::VectorXcd result = Eigen::VectorXcd::Zero(dim);
	for (int i = 0; i < dim; ++i) {
		qindex const idx =
				(static_cast<qindex>(i) << 2) |
				(static_cast<qindex>(herm_ancilla_state) << 1);
		result(i) = amps[static_cast<std::size_t>(idx)];
	}
	return result;
}

auto inverse_action_error_with_fixed_angles(
		Eigen::Matrix2cd const& matrix,
		std::vector<std::pair<double, double>> const& angles,
		double lambda,
		Eigen::Vector2cd const& input_state) -> double {
	int const total_qubits = query_qubits(matrix) + 2;
	Qureg qureg = createQureg(total_qubits);
	Eigen::VectorXcd input = Eigen::VectorXcd::Zero(1 << (total_qubits - 2));
	input(0) = input_state(0);
	input(1) = input_state(1);
	set_odd_right_input(qureg, input);

	bool const success = qsvt_tools::apply_gqsvt(
			qureg, matrix, angles, lambda, qsvt_tools::GQSVTPostselection::Odd, true);
	if (!success) {
		destroyQureg(qureg);
		return std::numeric_limits<double>::infinity();
	}

	Eigen::VectorXcd const output = extract_data_block(qureg, 0);
	destroyQureg(qureg);

	Eigen::Vector2cd actual = output.head(2).normalized();
	Eigen::Vector2cd const expected = (matrix.inverse() * input_state).normalized();

	std::complex<double> const overlap = expected.dot(actual);
	double const mag = std::abs(overlap);
	if (mag > 1e-12) {
		actual *= std::conj(overlap / mag);
	}
	return (actual - expected).norm();
}

auto inverse_poly_test_inputs()
				-> std::tuple<Eigen::MatrixXcd, std::vector<std::pair<double, double>>, double,
				              Eigen::Matrix2cd> {
	// Diagonal matrix with singular values {2, 3}; alpha = ||A|| = 3.
	Eigen::MatrixXcd matrix = Eigen::MatrixXcd::Zero(2, 2);
	matrix(0, 0) = 2.0;
	matrix(1, 1) = 3.0;

	// Precomputed degree-3 GQSP angles (theta, phi) implementing an odd inverse
	// approximation under the C24/C25 postselection pipeline for this matrix.
	std::vector<std::pair<double, double>> const angles{
			{4.442390455611707, 1.231958350719552},
			{0.417173705629521, 4.955999489946786},
			{3.816870969844594, 0.548008281191282},
			{2.967466739212089, 5.83058152134815},
	};
	return {matrix, angles, 0.0, matrix.inverse()};
}

}  // namespace

TEST_CASE("GQSVT circuit construction validates dimensions",
          "[unit][qsvt][circuit]") {
	constexpr int matrix_size = 4;
	constexpr int num_angles = 4;
	auto angles = generate_test_angles(num_angles);

	SECTION("Hermitian matrix") {
		auto matrix = random_hermitian_matrix(matrix_size);
		auto circuit_opt = qsvt_tools::create_gqsvt_circuit(matrix, angles);
		REQUIRE(circuit_opt.has_value());
		REQUIRE(circuit_opt->size() == 1 + 2 * (num_angles - 1));
	}

	SECTION("Non-Hermitian matrix") {
		auto matrix = qsvt_tools::block_encoding::pad_matrix_to_power_of_2(
				random_matrix<std::complex<double>>(matrix_size, matrix_size));
		auto circuit_opt = qsvt_tools::create_gqsvt_circuit(matrix, angles);
		REQUIRE(circuit_opt.has_value());
		REQUIRE(circuit_opt->size() == 1 + 2 * (num_angles - 1));
	}

	SECTION("Matrix rejected when m+n is not a power of two") {
		Eigen::MatrixXcd matrix = qsvt_tools::block_encoding::pad_matrix_to_power_of_2(
				random_matrix<std::complex<double>>(matrix_size + 2, matrix_size * 4));
		CHECK(utils::matrix::is_power_of_2(matrix.rows()));
		CHECK(utils::matrix::is_power_of_2(matrix.cols()));

		auto circuit_opt = qsvt_tools::create_gqsvt_circuit(matrix, angles);
		REQUIRE_FALSE(circuit_opt.has_value());
	}
}

TEST_CASE("GQSVT postselection fails on empty support",
          "[unit][qsvt][postselection]") {
	Eigen::MatrixXcd matrix = Eigen::MatrixXcd::Identity(2, 2);
	auto angles = generate_test_angles(3);

	int const total_qubits = query_qubits(matrix) + 2;
	Qureg qureg = createQureg(total_qubits);
	initZeroState(qureg);  // no support on |0,1> ancilla-preparation branch

	bool const success = qsvt_tools::apply_gqsvt(
			qureg, matrix, angles, 0.0, qsvt_tools::GQSVTPostselection::Odd, true);
	REQUIRE_FALSE(success);

	destroyQureg(qureg);
}

TEST_CASE("GQSVT inverse polynomial matches expected odd SVT on basis states",
          "[integration][qsvt][inverse][basis]") {
	auto [matrix, angles, lambda, expected_inverse] = inverse_poly_test_inputs();

	int const total_qubits = query_qubits(matrix) + 2;
	Qureg qureg = createQureg(total_qubits);

	for (int basis_col = 0; basis_col < 2; ++basis_col) {
		Eigen::VectorXcd input = Eigen::VectorXcd::Zero(1 << (total_qubits - 2));
		input(basis_col) = 1.0;
		set_odd_right_input(qureg, input);

		bool const success = qsvt_tools::apply_gqsvt(
				qureg, matrix, angles, lambda, qsvt_tools::GQSVTPostselection::Odd,
				false);
		REQUIRE(success);

		Eigen::VectorXcd const output = extract_data_block(qureg, 0);
		Eigen::VectorXcd const output_h1 = extract_data_block(qureg, 1);
		Eigen::Vector2cd const expected =
				expected_inverse * Eigen::Vector2cd::Unit(basis_col);
		INFO("basis_col=" << basis_col);
		INFO("output_h0=" << output.transpose());
		INFO("output_h1=" << output_h1.transpose());
		INFO("expected=" << expected.transpose());

		REQUIRE_THAT(
				test::support::range_abs_diffs(
						std::vector<std::complex<double>>{output(0), output(1)},
						std::vector<std::complex<double>>{expected(0), expected(1)}),
				Catch::Matchers::AllMatch(
						Catch::Matchers::WithinAbs(0.0, kInverseTol)));
		REQUIRE_THAT(
				test::support::range_abs_values(std::vector<std::complex<double>>{
						output(2), output(3)}),
				Catch::Matchers::AllMatch(Catch::Matchers::WithinAbs(0.0, 2e-8)));
	}

	destroyQureg(qureg);
}

TEST_CASE("GQSVT inverse polynomial maps arbitrary state vector correctly",
          "[integration][qsvt][inverse][state]") {
	auto [matrix, angles, lambda, expected_inverse] = inverse_poly_test_inputs();

	int const total_qubits = query_qubits(matrix) + 2;
	Qureg qureg = createQureg(total_qubits);

	Eigen::Vector2cd const input_small{
			complex_t{0.6, 0.2}, complex_t{-0.3, 0.7}};
	Eigen::Vector2cd const normalised_input = input_small / input_small.norm();

	Eigen::VectorXcd input = Eigen::VectorXcd::Zero(1 << (total_qubits - 2));
	input(0) = normalised_input(0);
	input(1) = normalised_input(1);

	SECTION("Unnormalised postselected output equals A^{-1}|psi>") {
		set_odd_right_input(qureg, input);

		bool const success = qsvt_tools::apply_gqsvt(
				qureg, matrix, angles, lambda, qsvt_tools::GQSVTPostselection::Odd,
				false);
		REQUIRE(success);

		Eigen::VectorXcd const output = extract_data_block(qureg, 0);
		Eigen::Vector2cd const expected = expected_inverse * normalised_input;

		REQUIRE_THAT(
				test::support::range_abs_diffs(
						std::vector<std::complex<double>>{output(0), output(1)},
						std::vector<std::complex<double>>{expected(0), expected(1)}),
				Catch::Matchers::AllMatch(
						Catch::Matchers::WithinAbs(0.0, kInverseTol)));
		REQUIRE_THAT(
				test::support::range_abs_values(std::vector<std::complex<double>>{
						output(2), output(3)}),
				Catch::Matchers::AllMatch(Catch::Matchers::WithinAbs(0.0, 2e-8)));
		REQUIRE_THAT(std::abs(calcTotalProb(qureg) - expected.squaredNorm()),
		             Catch::Matchers::WithinAbs(0.0, kInverseTol));
	}

	SECTION("Renormalised postselected output matches normalised inverse action") {
		set_odd_right_input(qureg, input);

		bool const success = qsvt_tools::apply_gqsvt(
				qureg, matrix, angles, lambda, qsvt_tools::GQSVTPostselection::Odd,
				true);
		REQUIRE(success);

		Eigen::VectorXcd const output = extract_data_block(qureg, 0);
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
	}

	destroyQureg(qureg);
}

TEST_CASE("Fixed inverse angles are matrix-specific and not portable by default",
          "[integration][qsvt][inverse][portability]") {
	auto [fit_matrix_dynamic, angles, lambda, _] = inverse_poly_test_inputs();
	Eigen::Matrix2cd const fit_matrix = fit_matrix_dynamic;
	Eigen::Matrix2cd shifted_matrix = Eigen::Matrix2cd::Zero();
	shifted_matrix(0, 0) = 2.0;
	shifted_matrix(1, 1) = 2.7;

	Eigen::Vector2cd const input_small{
			complex_t{0.6, 0.2}, complex_t{-0.3, 0.7}};
	Eigen::Vector2cd const input_state = input_small / input_small.norm();

	double const fit_error =
			inverse_action_error_with_fixed_angles(fit_matrix, angles, lambda, input_state);
	double const shifted_error = inverse_action_error_with_fixed_angles(
			shifted_matrix, angles, lambda, input_state);

	REQUIRE(std::isfinite(fit_error));
	REQUIRE(std::isfinite(shifted_error));
	REQUIRE(fit_error < 1e-3);
	REQUIRE(shifted_error > fit_error * 20.0);
}

TEST_CASE("GQSVT block-encoding factory override",
          "[unit][qsvt][circuit][factory]") {
	constexpr int matrix_size = 4;
	constexpr int num_angles = 3;

	auto matrix = random_hermitian_matrix(matrix_size);
	auto angles = generate_test_angles(num_angles);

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
				matrix, angles, 0.0, 1e-12, mock_factory);
		REQUIRE(factory_called);
		REQUIRE(circuit_opt.has_value());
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
				qureg, matrix, angles, 0.0, qsvt_tools::GQSVTPostselection::None,
				true, 1e-12, mock_factory);

		REQUIRE(success);
		REQUIRE(factory_called);
		destroyQureg(qureg);
	}
}

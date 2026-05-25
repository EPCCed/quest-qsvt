//
// Created by Erich Essmann on 17/02/2025.
//
#include "config/eigen.hpp"

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstddef>
#include <complex>
#include <Eigen/Eigen>
#include <random>
#include <variant>

#include "encoding/hermitianisation.hpp"
#include "encoding/projected_unitary_encoding.hpp"
#include "circuit_utils.hpp"
#include "gates.hpp"
#include "utilities.hpp"

static constexpr bool VERBOSE = false;

namespace {

auto require_single_unitary(qsvt_tools::circuit::Circuit const& circuit)
		-> qsvt_tools::gates::StateControlledUnitaryOp const& {
	REQUIRE(circuit.size() == 1U);
	auto const* op =
			std::get_if<qsvt_tools::gates::StateControlledUnitaryOp>(
					&circuit.operations().front());
	REQUIRE(op != nullptr);
	return *op;
}

}  // namespace

TEST_CASE("Circuit utility helpers expose projector phases and qubit ranges",
          "[unit][encoding][circuit][utils]") {
	Eigen::MatrixXcd isometry = Eigen::MatrixXcd::Zero(2, 1);
	isometry(0, 0) = 1.0;
	auto const projector = qsvt_tools::circuit::projector_from_isometry(isometry);

	auto const phase =
			qsvt_tools::circuit::projector_phase_unitary(projector, 0.25);
	CHECK(phase.rows() == 2);
	CHECK(phase.cols() == 2);
	CHECK(utils::matrix::is_unitary(phase));

	CHECK(qsvt_tools::circuit::qubits_for_dimension(8) == std::optional<int>{3});
	CHECK_FALSE(qsvt_tools::circuit::qubits_for_dimension(6).has_value());
	CHECK(qsvt_tools::circuit::contiguous_qubit_range(2, 3) ==
	      std::vector<int>{2, 3, 4});
}

TEST_CASE("Default block encoding supports zero matrices with alpha one",
          "[unit][encoding][block][zero]") {
	Eigen::MatrixXcd matrix = Eigen::MatrixXcd::Zero(2, 2);

	auto const encoding = qsvt_tools::block_encoding::create_block_encoding(matrix);
	REQUIRE(encoding);

	CHECK(encoding->alpha == 1.0);
	CHECK(utils::matrix::is_unitary(encoding->U));

	Eigen::Matrix4cd expected = Eigen::Matrix4cd::Zero();
	expected.topRightCorner<2, 2>() = Eigen::Matrix2cd::Identity();
	expected.bottomLeftCorner<2, 2>() = Eigen::Matrix2cd::Identity();
	CHECK((encoding->U - expected).lpNorm<Eigen::Infinity>() < 1e-12);

	Eigen::MatrixXcd const projected =
			(encoding->PiL.adjoint() * encoding->U * encoding->PiR).eval();
	CHECK(projected.isZero(1e-12));
}

TEMPLATE_TEST_CASE("Block Embedding Fixed Matrix",
                   "[unit][unit][matrix]",
                   Eigen::Matrix2d,
                   Eigen::Matrix3d,
                   Eigen::Matrix4d,
                   Eigen::Matrix2cd,
                   Eigen::Matrix3cd,
                   Eigen::Matrix4cd) {
	SECTION("Constant Matrices") {
		TestType mat = TestType::Constant(1.0);
		auto const res = qsvt_tools::block_encoding::create_block_encoding(mat);
		REQUIRE(res);
		auto const& [U, PiL, PiR, alpha] = *res;
		REQUIRE(utils::matrix::is_unitary(U));
		REQUIRE(utils::matrix::is_power_of_2(U.cols()));
		REQUIRE(utils::matrix::is_power_of_2(U.rows()));

		if constexpr (VERBOSE) {
			std::println("alpha: {}", alpha);
			std::println("U:\n{}", U);
			std::println("PiL:\n{}", PiL);
			std::println("PiR:\n{}", PiR);
		}

		auto const res_hermitian =
				qsvt_tools::hermitianise::hermitianise_block_encoding(*res);
		REQUIRE(res_hermitian);
		auto const& [Ubar, Pibar, alpha_bar] = *res_hermitian;
		REQUIRE(utils::matrix::is_hermitian(Ubar));

		if constexpr (VERBOSE) {
			std::println("alpha: {}", alpha_bar);
			std::println("U_bar:\n{}", Ubar);
			std::println("Pi_bar:\n{}", Pibar);
		}
	}

	SECTION("Random Matrices") {
		using Scalar = typename TestType::Scalar;
		using RealScalar = typename TestType::RealScalar;

		thread_local std::random_device rd;
		thread_local std::mt19937 gen(rd());
		std::uniform_real_distribution<double> dis(-10, 10);

		TestType mat{};
		if constexpr (std::is_same_v<Scalar, std::complex<RealScalar>>) {
			mat = TestType::NullaryExpr([&dis]() -> std::complex<RealScalar> {
				return {dis(gen), dis(gen)};
			});
		} else {
			mat = TestType::NullaryExpr([&dis]() { return dis(gen); });
		}

		auto const res = qsvt_tools::block_encoding::create_block_encoding(mat);
		REQUIRE(res);
		auto const& [U, PiL, PiR, alpha] = *res;
		REQUIRE(utils::matrix::is_unitary(U));
		if constexpr (VERBOSE) {
			std::println("alpha: {}", alpha);
			std::println("U:\n{}", U);
			std::println("PiL:\n{}", PiL);
			std::println("PiR:\n{}", PiR);
		}

		auto const res_hermitian =
				qsvt_tools::hermitianise::hermitianise_block_encoding(*res);
		REQUIRE(res_hermitian);
		auto const& [Ubar, Pibar, alpha_bar] = *res_hermitian;
		REQUIRE(utils::matrix::is_hermitian(Ubar));
		if constexpr (VERBOSE) {
			std::println("alpha: {}", alpha_bar);
			std::println("U_bar:\n{}", Ubar);
			std::println("Pi_bar:\n{}", Pibar);
		}
	}
}

TEST_CASE("Default projected-unitary circuit encoding lifts dense block encoding",
          "[unit][encoding][circuit]") {
	Eigen::MatrixXcd matrix(2, 2);
	matrix << 0.25, std::complex<double>{0.0, -0.5},
			std::complex<double>{0.125, 0.25}, -0.375;

	auto const dense_encoding =
			qsvt_tools::block_encoding::create_block_encoding(matrix);
	REQUIRE(dense_encoding);

	auto const circuit_encoding =
			qsvt_tools::encoding::create_projected_unitary_encoding(matrix);
	REQUIRE(circuit_encoding);

	auto const query_qubits =
			static_cast<int>(std::log2(static_cast<double>(dense_encoding->U.rows())));
	REQUIRE(circuit_encoding->num_qubits == query_qubits);
	CHECK(std::abs(circuit_encoding->alpha - dense_encoding->alpha) < 1e-12);
	CHECK(circuit_encoding->left.layout.query_qubits ==
	      std::vector<int>{0, 1});
	CHECK(circuit_encoding->right.layout.query_qubits ==
	      std::vector<int>{0, 1});

	auto const& unitary = require_single_unitary(circuit_encoding->unitary);
	CHECK(unitary.control_qubits().empty());
	CHECK(unitary.target_qubits() == std::vector<int>{0, 1});
	CHECK_FALSE(unitary.conjugate_transpose());
	CHECK((unitary.unitary() - dense_encoding->U).lpNorm<Eigen::Infinity>() <
	      1e-12);

	auto const& adjoint = require_single_unitary(circuit_encoding->adjoint);
	CHECK(adjoint.target_qubits() == std::vector<int>{0, 1});
	CHECK(adjoint.conjugate_transpose());
	CHECK((adjoint.unitary() - dense_encoding->U).lpNorm<Eigen::Infinity>() <
	      1e-12);
}

TEST_CASE("Default projected-unitary projectors expose circuit phases and flags",
          "[unit][encoding][circuit]") {
	Eigen::MatrixXcd matrix(1, 1);
	matrix << 0.5;
	auto const dense_encoding =
			qsvt_tools::block_encoding::create_block_encoding(matrix);
	REQUIRE(dense_encoding);

	auto const circuit_encoding =
			qsvt_tools::encoding::create_projected_unitary_encoding(matrix);
	REQUIRE(circuit_encoding);

	double constexpr phase = 0.37;
	auto left_phase = circuit_encoding->left.phase(phase);
	REQUIRE(left_phase);
	auto const& left_phase_gate = require_single_unitary(*left_phase);
	auto const left_projector =
			(dense_encoding->PiL * dense_encoding->PiL.adjoint()).eval();
	CHECK((left_phase_gate.unitary() -
	       qsvt_tools::circuit::projector_phase_unitary(left_projector, phase))
	              .lpNorm<Eigen::Infinity>() < 1e-12);

	auto right_reflection = circuit_encoding->right.reflection;
	auto const& reflection_gate = require_single_unitary(right_reflection);
	auto const expected_reflection =
			qsvt_tools::gates::reflection_matrix<
					Eigen::MatrixXcd,
					qsvt_tools::gates::reflection_convention::Negative>(
					dense_encoding->PiR);
	CHECK((reflection_gate.unitary() - expected_reflection)
	              .lpNorm<Eigen::Infinity>() < 1e-12);

	auto flag_flip = circuit_encoding->left.flip_complement_into_flag(1);
	REQUIRE(flag_flip);
	auto const& flip_gate = require_single_unitary(*flag_flip);
	CHECK(flip_gate.target_qubits() == std::vector<int>{0, 1});
	CHECK(utils::matrix::is_unitary(flip_gate.unitary()));
	CHECK(flip_gate.unitary().rows() == dense_encoding->U.rows() * 2);
}

TEMPLATE_TEST_CASE("Block Embedding Dynamic Matrix",
                   "[unit][unit][matrix]",
                   double,
                   std::complex<double>) {
	using matrix_t = Eigen::Matrix<TestType, Eigen::Dynamic, Eigen::Dynamic>;
	auto dim_m = GENERATE(2, 4, 8, 16, 32);
	auto dim_n = GENERATE(2, 3, 8, 16, 32);

	SECTION("Constant Matrices") {
		matrix_t mat = matrix_t::Ones(dim_m, dim_n);
		auto const res = qsvt_tools::block_encoding::create_block_encoding(mat);
		REQUIRE(res);
		auto const& [U, PiL, PiR, alpha] = *res;
		REQUIRE(utils::matrix::is_unitary(U));

		auto const res_hermitian =
				qsvt_tools::hermitianise::hermitianise_block_encoding(*res);
		REQUIRE(res_hermitian);
		auto const& [Ubar, Pibar, alpha_bar] = *res_hermitian;
		REQUIRE(utils::matrix::is_hermitian(Ubar));
	}

	SECTION("Random Matrices") {
		using Scalar = typename matrix_t::Scalar;
		using RealScalar = typename matrix_t::RealScalar;

		thread_local std::random_device rd;
		thread_local std::mt19937 gen(rd());
		std::uniform_real_distribution<double> dis(-10, 10);

		matrix_t mat{};
		if constexpr (std::is_same_v<Scalar, std::complex<RealScalar>>) {
			mat = matrix_t::NullaryExpr(dim_m, dim_n,
			                            [&dis]() -> std::complex<RealScalar> {
																		return {dis(gen), dis(gen)};
																	});
		} else {
			mat = matrix_t::NullaryExpr(dim_m, dim_n, [&dis]() { return dis(gen); });
		}

		auto const res = qsvt_tools::block_encoding::create_block_encoding(mat);
		REQUIRE(res);
		auto const& [U, PiL, PiR, alpha] = *res;
		REQUIRE(utils::matrix::is_unitary(U));

		auto const res_hermitian =
				qsvt_tools::hermitianise::hermitianise_block_encoding(*res);
		REQUIRE(res_hermitian);
		auto const& [Ubar, Pibar, alpha_bar] = *res_hermitian;
		REQUIRE(utils::matrix::is_hermitian(Ubar));
	}
}

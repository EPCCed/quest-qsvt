#include "config/eigen.hpp"

#include <catch2/catch_test_macros.hpp>
#include <Eigen/Dense>

#include <array>
#include <cmath>
#include <complex>
#include <optional>
#include <vector>

import quest;
import quest.test.qsvt.helpers;

using namespace quest;
using namespace test::qsvt;

TEST_CASE("Classic public apply_qsvt reproduces simple monomials on scalar matrices",
          "[integration][qsvt][classic][scalar]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	for (int degree = 1; degree <= 5; ++degree) {
		qsp_tools::polynomial::Monomial<Scalar> poly(
				Eigen::VectorX<Scalar>::Zero(degree + 1));
		poly.coeffs_dense()(degree) = Scalar{0.5, 0.0};

		auto angles_res = solver.find_qsp_angles(poly);
		REQUIRE(angles_res.has_value());
		auto const& phases = angles_res->angles;

		for (double x : std::array{-0.9, -0.5, 0.0, 0.3, 0.8}) {
			Qureg qureg = createQureg(2);
			set_classic_top_block_input(qureg, Eigen::VectorXcd::Ones(1));
			REQUIRE(qsvt_tools::apply_qsvt(
					qureg, make_scalar_matrix(x), phases, 0.0,
					qsvt_tools::GQSVTPostselection::None,
					[x](Eigen::MatrixXcd const&) {
						return std::optional{make_scalar_block_encoding(x)};
					}));

			auto const output = extract_classic_output_block(qureg, 1, phases.size());
			auto const projections = extract_signal_projections(qureg);
			std::complex<double> const expected{0.5 * std::pow(x, degree), 0.0};

			INFO("degree=" << degree);
			INFO("x=" << x);
			INFO("output=" << output(0));
			INFO("top_plus=" << projections.top_plus);
			INFO("top_minus=" << projections.top_minus);
			INFO("bottom_plus=" << projections.bottom_plus);
			INFO("bottom_minus=" << projections.bottom_minus);
			INFO("expected=" << expected);

			CHECK(std::abs(output(0) - expected) < 1e-6);

			destroyQureg(qureg);
		}
	}
}

TEST_CASE("Classic public apply_qsvt preserves the degree-zero Wx scalar convention",
          "[integration][qsvt][classic][scalar][degree-zero]") {
	double constexpr phase = 0.37;
	double constexpr x = -0.4;
	std::vector<double> const phases{phase};

	Qureg qureg = createQureg(2);
	set_classic_top_block_input(qureg, Eigen::VectorXcd::Ones(1));
	REQUIRE(qsvt_tools::apply_qsvt(
			qureg, make_scalar_matrix(x), phases, 0.0,
			qsvt_tools::GQSVTPostselection::None,
			[x](Eigen::MatrixXcd const&) {
				return std::optional{make_scalar_block_encoding(x)};
			}));

	auto const output = extract_classic_output_block(qureg, 1, phases.size());
	std::complex<double> const expected{std::cos(phase), 0.0};
	INFO("output=" << output(0));
	INFO("expected=" << expected);
	CHECK(std::abs(output(0) - expected) < 1e-6);

	destroyQureg(qureg);
}

TEST_CASE("Classic public circuit builder reproduces simple monomials on scalar matrices",
          "[integration][qsvt][classic][scalar][ancilla]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	for (int degree = 1; degree <= 5; ++degree) {
		qsp_tools::polynomial::Monomial<Scalar> poly(
				Eigen::VectorX<Scalar>::Zero(degree + 1));
		poly.coeffs_dense()(degree) = Scalar{0.5, 0.0};

		auto angles_res = solver.find_qsp_angles(poly);
		REQUIRE(angles_res.has_value());

		for (double x : std::array{-0.9, -0.5, 0.0, 0.3, 0.8}) {
			auto circuit =
					qsvt_tools::create_qsvt_circuit(make_scalar_matrix(x),
					                                angles_res->angles, 0.0, 1e-12,
					                                [x](Eigen::MatrixXcd const&) {
						                                return std::optional{
								                                make_scalar_block_encoding(x)};
					                                });
			REQUIRE(circuit);

			Qureg qureg = createQureg(2);
			set_classic_top_block_input(qureg, Eigen::VectorXcd::Ones(1));
			circuit->apply(qureg);

			auto const output =
					extract_classic_output_block(qureg, 1, angles_res->angles.size());
			auto const projections = extract_signal_projections(qureg);
			std::complex<double> const expected{0.5 * std::pow(x, degree), 0.0};

			INFO("degree=" << degree);
			INFO("x=" << x);
			INFO("output=" << output(0));
			INFO("top_plus=" << projections.top_plus);
			INFO("top_minus=" << projections.top_minus);
			INFO("bottom_plus=" << projections.bottom_plus);
			INFO("bottom_minus=" << projections.bottom_minus);
			INFO("expected=" << expected);

			CHECK(std::abs(output(0) - expected) < 1e-6);

			destroyQureg(qureg);
		}
	}
}

TEST_CASE("Classic public circuit builder accepts projected-unitary encodings",
          "[integration][qsvt][classic][scalar][circuit-encoding]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	qsp_tools::polynomial::Monomial<Scalar> poly(
			Eigen::VectorX<Scalar>::Zero(4));
	poly.coeffs_dense()(3) = Scalar{0.5, 0.0};
	auto angles_res = solver.find_qsp_angles(poly);
	REQUIRE(angles_res.has_value());

	double constexpr x = 0.8;
	auto circuit = qsvt_tools::create_qsvt_circuit(
			make_scalar_projected_encoding(x), angles_res->angles, 0.0);
	REQUIRE(circuit);

	Qureg qureg = createQureg(2);
	set_classic_top_block_input(qureg, Eigen::VectorXcd::Ones(1));
	circuit->apply(qureg);

	auto const output =
			extract_classic_output_block(qureg, 1, angles_res->angles.size());
	std::complex<double> const expected{0.5 * std::pow(x, 3), 0.0};
	CHECK(std::abs(output(0) - expected) < 1e-6);

	destroyQureg(qureg);
}

TEST_CASE("Classic public scalar QSVT rejects postselection modes other than none",
          "[integration][qsvt][classic][scalar][postselect]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	qsp_tools::polynomial::Monomial<Scalar> poly(
			Eigen::VectorX<Scalar>::Zero(2));
	poly.coeffs_dense()(1) = Scalar{0.5, 0.0};
	auto angles_res = solver.find_qsp_angles(poly);
	REQUIRE(angles_res.has_value());

	Qureg qureg = createQureg(2);
	set_classic_top_block_input(qureg, Eigen::VectorXcd::Ones(1));
	REQUIRE_FALSE(qsvt_tools::apply_qsvt(
			qureg, make_scalar_matrix(0.8), angles_res->angles, 0.0,
			qsvt_tools::GQSVTPostselection::Odd,
			[](Eigen::MatrixXcd const&) {
				return std::optional{make_scalar_block_encoding(0.8)};
			}));
	destroyQureg(qureg);
}

TEST_CASE("Bare native reflection-QSVT matches simple monomials on scalar matrices",
          "[integration][qsvt][classic][scalar][bare]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	for (int degree = 1; degree <= 5; ++degree) {
		qsp_tools::polynomial::Monomial<Scalar> poly(
				Eigen::VectorX<Scalar>::Zero(degree + 1));
		poly.coeffs_dense()(degree) = Scalar{0.5, 0.0};

		auto angles_res = solver.find_qsp_angles(poly);
		REQUIRE(angles_res.has_value());

		for (double x : std::array{-0.9, -0.5, 0.0, 0.3, 0.8}) {
			auto circuit = qsvt_tools::circuit::create_qsvt_circuit(
					make_scalar_matrix(x), angles_res->angles, 0.0,
					[x](Eigen::MatrixXcd const&) {
						return std::optional{make_scalar_block_encoding(x)};
					});
			REQUIRE(circuit);

			Qureg qureg = createQureg(1);
			initZeroState(qureg);
			circuit->apply(qureg);

			auto const amps = getQuregAmps(qureg, 0, qureg.numAmps);
			std::complex<double> const output = amps[0];
			std::complex<double> const expected =
					eval_bare_reflection_qsvt_scalar(angles_res->angles, x)(0, 0);

			INFO("degree=" << degree);
			INFO("x=" << x);
			INFO("output=" << output);
			INFO("expected=" << expected);

			CHECK(std::abs(output - expected) < 1e-6);

			destroyQureg(qureg);
		}
	}
}

TEST_CASE("Bare native reflection-QSVT accepts projected-unitary encodings",
          "[integration][qsvt][classic][scalar][circuit-encoding]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	qsp_tools::polynomial::Monomial<Scalar> poly(
			Eigen::VectorX<Scalar>::Zero(4));
	poly.coeffs_dense()(3) = Scalar{0.5, 0.0};
	auto angles_res = solver.find_qsp_angles(poly);
	REQUIRE(angles_res.has_value());

	double constexpr x = 0.8;
	auto circuit = qsvt_tools::circuit::create_qsvt_circuit(
			make_scalar_projected_encoding(x), angles_res->angles, 0.0);
	REQUIRE(circuit);

	Qureg qureg = createQureg(1);
	initZeroState(qureg);
	circuit->apply(qureg);

	auto const amps = getQuregAmps(qureg, 0, qureg.numAmps);
	std::complex<double> const expected =
			eval_bare_reflection_qsvt_scalar(angles_res->angles, x)(0, 0);
	CHECK(std::abs(std::complex<double>{amps[0]} - expected) < 1e-6);

	destroyQureg(qureg);
}

#include "qsvt_test_helpers.hpp"

#include <catch2/benchmark/catch_benchmark.hpp>

TEST_CASE(
		"Classic public apply_qsvt reproduces simple monomials on scalar matrices",
		"[integration][qsvt][classic][scalar]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	for (int degree = 1; degree <= 5; ++degree) {
		qsp_tools::polynomial::Monomial<Scalar> poly(
				Eigen::VectorX<Scalar>::Zero(degree + 1));
		poly.coeffs_dense()(degree) = Scalar{0.5, 0.0};

		auto angles_res = solver.find_qsp_angles(poly);
		REQUIRE(angles_res.has_value());
		auto const& phases = *angles_res;

		for (double x : std::array{-0.9, -0.5, 0.0, 0.3, 0.8}) {
			Qureg qureg = createQureg(2);
			set_classic_top_block_input(qureg, Eigen::VectorXcd::Ones(1));
			REQUIRE(qsvt_tools::apply_qsvt(
					qureg, make_scalar_matrix(x), phases,
					qsvt_tools::GQSVTPostselection::None, [x](Eigen::MatrixXcd const&) {
						return std::optional{make_scalar_block_encoding(x)};
					}));

			auto const output =
					extract_classic_output_block(qureg, 1, phases.values().size());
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

TEST_CASE(
		"Classic public apply_qsvt uses the py-qsp degree-zero imag-U00 response",
		"[integration][qsvt][classic][scalar][degree-zero]") {
	double constexpr phase = 0.37;
	double constexpr x = -0.4;
	auto phases = qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(
			std::array{phase});
	REQUIRE(phases.has_value());

	Qureg qureg = createQureg(2);
	set_classic_top_block_input(qureg, Eigen::VectorXcd::Ones(1));
	REQUIRE(qsvt_tools::apply_qsvt(
			qureg, make_scalar_matrix(x), *phases,
			qsvt_tools::GQSVTPostselection::None, [x](Eigen::MatrixXcd const&) {
				return std::optional{make_scalar_block_encoding(x)};
			}));

	auto const output =
			extract_classic_output_block(qureg, 1, phases->values().size());
	std::complex<double> const expected{std::sin(phase), 0.0};
	INFO("output=" << output(0));
	INFO("expected=" << expected);
	CHECK(std::abs(output(0) - expected) < 1e-6);

	destroyQureg(qureg);
}

TEST_CASE("py-qsp 0.2.0 fixtures match QuEST standard-QSVT output",
          "[integration][qsvt][classic][oracle][convention]") {
	auto const fixture = test::oracles::load_pyqsp_conventions();
	REQUIRE(fixture);
	CHECK(fixture->pyqsp_version == "0.2.0");

	for (auto const& oracle : fixture->cases) {
		INFO("case=" << oracle.name);
		INFO("convention=" << oracle.convention);
		auto check = [&](auto const& phases) {
			for (auto const& sample : oracle.samples) {
				Qureg qureg = createQureg(2);
				set_classic_top_block_input(qureg, Eigen::VectorXcd::Ones(1));
				REQUIRE(qsvt_tools::apply_qsvt(
						qureg, make_scalar_matrix(sample.x), phases,
						qsvt_tools::GQSVTPostselection::None,
						[x = sample.x](Eigen::MatrixXcd const&) {
							return std::optional{make_scalar_block_encoding(x)};
						}));
				auto const output =
						extract_classic_output_block(qureg, 1, phases.values().size());
				INFO("x=" << sample.x);
				INFO("output=" << output(0));
				INFO("expected=" << sample.value);
				CHECK(std::abs(output(0) - sample.value) < 1e-6);
				destroyQureg(qureg);
			}
		};

		if (oracle.convention == "pyqsp-wx-symmetric") {
			auto phases = qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(
					oracle.angles);
			REQUIRE(phases);
			check(*phases);
		} else {
			REQUIRE(oracle.convention == "pyqsp-wx-laurent");
			auto phases = qsp_tools::solvers::make_pyqsp_wx_laurent_phases<double>(
					oracle.angles);
			REQUIRE(phases);
			check(*phases);
		}
	}
}

TEST_CASE("standard QSVT dense storage is independent of polynomial degree",
          "[unit][qsvt][classic][dag][storage]") {
	std::optional<std::size_t> dense_bytes;
	for (auto const degree : std::array<std::size_t, 4>{1, 16, 64, 128}) {
		auto phases = qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(
				std::vector<double>(degree + 1U, 0.0));
		REQUIRE(phases);
		auto circuit = qsvt_tools::create_qsvt_circuit(
				make_scalar_projected_encoding(0.5), *phases);
		REQUIRE(circuit);
		auto const stats = circuit->storage_stats();

		INFO("degree=" << degree);
		INFO("logical operations=" << stats.logical_operation_count);
		INFO("dense bytes=" << stats.unique_dense_payload_bytes);
		CHECK(stats.unique_dense_payload_count == 2U);
		CHECK(stats.logical_operation_count <= 8U * degree + 16U);
		if (dense_bytes) {
			CHECK(stats.unique_dense_payload_bytes == *dense_bytes);
		} else {
			dense_bytes = stats.unique_dense_payload_bytes;
		}
	}
}

TEST_CASE("standard QSVT immutable-DAG construction benchmarks",
          "[!benchmark][qsvt][classic][dag][storage]") {
	auto build = [](std::size_t degree) {
		auto phases = qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(
				std::vector<double>(degree + 1U, 0.0));
		return qsvt_tools::create_qsvt_circuit(make_scalar_projected_encoding(0.5),
		                                       phases.value());
	};

	BENCHMARK("degree 1") {
		return build(1);
	};
	BENCHMARK("degree 16") {
		return build(16);
	};
	BENCHMARK("degree 64") {
		return build(64);
	};
	BENCHMARK("degree 128") {
		return build(128);
	};
}

TEST_CASE(
		"Classic public circuit builder reproduces simple monomials on scalar "
		"matrices",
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
			auto circuit = qsvt_tools::create_qsvt_circuit(
					make_scalar_matrix(x), *angles_res, 1e-12,
					[x](Eigen::MatrixXcd const&) {
						return std::optional{make_scalar_block_encoding(x)};
					});
			REQUIRE(circuit);

			Qureg qureg = createQureg(2);
			set_classic_top_block_input(qureg, Eigen::VectorXcd::Ones(1));
			circuit->apply(qureg);

			auto const output =
					extract_classic_output_block(qureg, 1, angles_res->values().size());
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

	qsp_tools::polynomial::Monomial<Scalar> poly(Eigen::VectorX<Scalar>::Zero(4));
	poly.coeffs_dense()(3) = Scalar{0.5, 0.0};
	auto angles_res = solver.find_qsp_angles(poly);
	REQUIRE(angles_res.has_value());

	double constexpr x = 0.8;
	auto circuit = qsvt_tools::create_qsvt_circuit(
			make_scalar_projected_encoding(x), *angles_res);
	REQUIRE(circuit);

	Qureg qureg = createQureg(2);
	set_classic_top_block_input(qureg, Eigen::VectorXcd::Ones(1));
	circuit->apply(qureg);

	auto const output =
			extract_classic_output_block(qureg, 1, angles_res->values().size());
	std::complex<double> const expected{0.5 * std::pow(x, 3), 0.0};
	CHECK(std::abs(output(0) - expected) < 1e-6);

	destroyQureg(qureg);
}

TEST_CASE(
		"Classic public scalar QSVT rejects postselection modes other than none",
		"[integration][qsvt][classic][scalar][postselect]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	qsp_tools::polynomial::Monomial<Scalar> poly(Eigen::VectorX<Scalar>::Zero(2));
	poly.coeffs_dense()(1) = Scalar{0.5, 0.0};
	auto angles_res = solver.find_qsp_angles(poly);
	REQUIRE(angles_res.has_value());

	Qureg qureg = createQureg(2);
	set_classic_top_block_input(qureg, Eigen::VectorXcd::Ones(1));
	REQUIRE_FALSE(qsvt_tools::apply_qsvt(
			qureg, make_scalar_matrix(0.8), *angles_res,
			qsvt_tools::GQSVTPostselection::Odd, [](Eigen::MatrixXcd const&) {
				return std::optional{make_scalar_block_encoding(0.8)};
			}));
	destroyQureg(qureg);
}

TEST_CASE(
		"Bare native reflection-QSVT matches simple monomials on scalar matrices",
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
					make_scalar_matrix(x),
					qsp_tools::solvers::lower_to_canonical(*angles_res),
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
					eval_bare_reflection_qsvt_scalar(angles_res->values(), x)(0, 0);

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

	qsp_tools::polynomial::Monomial<Scalar> poly(Eigen::VectorX<Scalar>::Zero(4));
	poly.coeffs_dense()(3) = Scalar{0.5, 0.0};
	auto angles_res = solver.find_qsp_angles(poly);
	REQUIRE(angles_res.has_value());

	double constexpr x = 0.8;
	auto circuit = qsvt_tools::circuit::create_qsvt_circuit(
			make_scalar_projected_encoding(x),
			qsp_tools::solvers::lower_to_canonical(*angles_res));
	REQUIRE(circuit);

	Qureg qureg = createQureg(1);
	initZeroState(qureg);
	circuit->apply(qureg);

	auto const amps = getQuregAmps(qureg, 0, qureg.numAmps);
	std::complex<double> const expected =
			eval_bare_reflection_qsvt_scalar(angles_res->values(), x)(0, 0);
	CHECK(std::abs(std::complex<double>{amps[0]} - expected) < 1e-6);

	destroyQureg(qureg);
}

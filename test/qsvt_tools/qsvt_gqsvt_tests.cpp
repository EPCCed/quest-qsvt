#include "qsvt_test_helpers.hpp"

TEST_CASE(
		"Generalized public apply_gqsvt reproduces simple monomials on scalar "
		"matrices under full Hermitian extraction",
		"[integration][qsvt][generalized][scalar]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	for (int degree = 1; degree <= 5; ++degree) {
		qsp_tools::polynomial::Monomial<Scalar> poly(
				Eigen::VectorX<Scalar>::Zero(degree + 1));
		poly.coeffs_dense()(degree) = Scalar{0.5, 0.0};

		auto controls_res = solver.find_gqsp_control_gates(poly);
		REQUIRE(controls_res.has_value());

		for (double x : std::array{-0.9, -0.5, 0.0, 0.3, 0.8}) {
			auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
					make_scalar_matrix(x), admit_direct_controls(controls_res->gates),
					qsvt_tools::GQSVTPostselection::None,
					qsvt_tools::GQSVTStrategy::DirectHermitian, 1e-12,
					[x](Eigen::MatrixXcd const&) {
						return std::optional{make_scalar_block_encoding(x)};
					});
			REQUIRE(circuit_opt.has_value());
			auto const& layout = require_gqsvt_layout(*circuit_opt);
			Qureg qureg = createQureg(layout.total_qubits());
			set_qureg_state(qureg, embed_generalized_input(
																 *circuit_opt, Eigen::VectorXcd::Ones(1)));

			REQUIRE(qsvt_tools::apply_gqsvt(
					qureg, *circuit_opt, qsvt_tools::GQSVTPostselection::None, false));

			auto const output = extract_generalized_output(
					*circuit_opt, qureg, qsvt_tools::GQSVTPostselection::None);
			std::complex<double> const expected{0.5 * std::pow(x, degree), 0.0};

			INFO("degree=" << degree);
			INFO("x=" << x);
			INFO("output=" << output(0));
			INFO("expected=" << expected);

			CHECK(std::abs(output(0) - expected) < 1e-6);

			destroyQureg(qureg);
		}
	}
}

TEST_CASE("Legacy direct GQSVT preserves complex mixed-parity Ni order",
          "[integration][qsvt][generalized][direct][order]") {
	constexpr auto psi = std::array{0.23, -0.41, 0.17};
	constexpr auto phi = std::array{0.37, -0.29, 0.61};
	auto sequence =
			qsp_tools::solvers::make_gqsp_control_sequence<double>(psi, phi);
	REQUIRE(sequence.has_value());
	auto controls = admit_direct_controls(sequence->gates);
	double constexpr x = 0.37;
	auto circuit = qsvt_tools::create_gqsvt_circuit(
			make_scalar_matrix(x), controls, qsvt_tools::GQSVTPostselection::None,
			qsvt_tools::GQSVTStrategy::DirectHermitian, 1e-12,
			[x](Eigen::MatrixXcd const&) {
				return std::optional{make_scalar_block_encoding(x)};
			});
	REQUIRE(circuit.has_value());
	auto const& layout = require_gqsvt_layout(*circuit);
	Qureg qureg = createQureg(layout.total_qubits());
	set_qureg_state(qureg,
	                embed_generalized_input(*circuit, Eigen::VectorXcd::Ones(1)));
	REQUIRE(qsvt_tools::apply_gqsvt(qureg, *circuit,
	                                qsvt_tools::GQSVTPostselection::None, false));
	auto const output = extract_generalized_output(
			*circuit, qureg, qsvt_tools::GQSVTPostselection::None);
	destroyQureg(qureg);

	auto const c0 =
			std::complex<double>{0.19212372158445937, 0.074517714082836514};
	auto const c1 =
			std::complex<double>{-0.36199021278139093, 0.12406578859787783};
	auto const c2 =
			std::complex<double>{0.12382809133408047, 0.086545788713196389};
	auto const expected = c0 + c1 * x + c2 * (2.0 * x * x - 1.0);
	CHECK(std::abs(output(0) - expected) < 2e-11);
}

TEST_CASE("Generalized public builder accepts projected-unitary encodings",
          "[integration][qsvt][generalized][scalar][circuit-encoding]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	qsp_tools::polynomial::Monomial<Scalar> poly(Eigen::VectorX<Scalar>::Zero(2));
	poly.coeffs_dense()(1) = Scalar{0.5, 0.0};
	auto controls_res = solver.find_gqsp_control_gates(poly);
	REQUIRE(controls_res.has_value());

	double constexpr x = -0.6;
	auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
			make_scalar_projected_encoding(x),
			admit_direct_controls(controls_res->gates),
			qsvt_tools::GQSVTPostselection::None,
			qsvt_tools::GQSVTStrategy::DirectHermitian);
	REQUIRE(circuit_opt.has_value());

	auto const& layout = require_gqsvt_layout(*circuit_opt);
	Qureg qureg = createQureg(layout.total_qubits());
	set_qureg_state(
			qureg, embed_generalized_input(*circuit_opt, Eigen::VectorXcd::Ones(1)));

	REQUIRE(qsvt_tools::apply_gqsvt(qureg, *circuit_opt,
	                                qsvt_tools::GQSVTPostselection::None, false));

	auto const output = extract_generalized_output(
			*circuit_opt, qureg, qsvt_tools::GQSVTPostselection::None);
	CHECK(std::abs(output(0) - std::complex<double>{0.5 * x, 0.0}) < 1e-6);

	destroyQureg(qureg);
}

TEST_CASE("Typed GQSVT controls validate route contracts",
          "[unit][qsvt][generalized][controls]") {
	auto const gates = generate_test_controls(3);
	auto const direct = admit_direct_controls(gates);
	auto const odd = admit_reduced_odd_controls(gates);
	auto const even = admit_reduced_even_controls(gates);
	auto const encoding = make_scalar_projected_encoding(0.7);

	SECTION("direct controls are rejected on the multiplication route") {
		auto circuit = qsvt_tools::create_gqsvt_circuit(
				encoding, direct, qsvt_tools::GQSVTPostselection::Odd,
				qsvt_tools::GQSVTStrategy::Multiplication);
		CHECK_FALSE(circuit.has_value());
	}

	SECTION("multiplication controls require postselection") {
		auto circuit = qsvt_tools::create_gqsvt_circuit(
				encoding, odd, qsvt_tools::GQSVTPostselection::None,
				qsvt_tools::GQSVTStrategy::Multiplication);
		CHECK_FALSE(circuit.has_value());
	}

	SECTION("multiplication controls must match requested parity") {
		auto circuit = qsvt_tools::create_gqsvt_circuit(
				encoding, odd, qsvt_tools::GQSVTPostselection::Even,
				qsvt_tools::GQSVTStrategy::Multiplication);
		CHECK_FALSE(circuit.has_value());
	}

	SECTION("matching multiplication controls build the route") {
		auto circuit = qsvt_tools::create_gqsvt_circuit(
				encoding, even, qsvt_tools::GQSVTPostselection::Even,
				qsvt_tools::GQSVTStrategy::Multiplication);
		REQUIRE(circuit.has_value());
		auto const& layout = require_gqsvt_layout(*circuit);
		CHECK(layout.strategy == qsvt_tools::GQSVTStrategy::Multiplication);
		CHECK(layout.parity == qsvt_tools::GQSVTParity::Even);
	}

	SECTION("empty typed controls are rejected at semantic admission") {
		auto admitted = qsvt_tools::GQSVTControls::direct(
				qsp_tools::solvers::GQSPControlSequence<double>{});
		CHECK_FALSE(admitted.has_value());
	}
}

TEST_CASE("Typed GQSVT controls preserve scalar route action",
          "[integration][qsvt][generalized][controls][scalar]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	qsp_tools::polynomial::Monomial<Scalar> linear(
			Eigen::VectorX<Scalar>::Zero(2));
	linear.coeffs_dense()(1) = Scalar{0.5, 0.0};
	auto controls_res = solver.find_gqsp_control_gates(linear);
	REQUIRE(controls_res.has_value());

	double constexpr x = 0.7;
	auto const encoding = make_scalar_projected_encoding(x);

	SECTION("direct controls apply p(x)") {
		auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
				encoding, admit_direct_controls(controls_res->gates),
				qsvt_tools::GQSVTPostselection::None,
				qsvt_tools::GQSVTStrategy::DirectHermitian);
		REQUIRE(circuit_opt.has_value());

		auto const& layout = require_gqsvt_layout(*circuit_opt);
		Qureg qureg = createQureg(layout.total_qubits());
		set_qureg_state(qureg, embed_generalized_input(*circuit_opt,
		                                               Eigen::VectorXcd::Ones(1)));

		REQUIRE(qsvt_tools::apply_gqsvt(
				qureg, *circuit_opt, qsvt_tools::GQSVTPostselection::None, false));

		auto const output = extract_generalized_output(
				*circuit_opt, qureg, qsvt_tools::GQSVTPostselection::None);
		CHECK(std::abs(output(0) - std::complex<double>{0.5 * x, 0.0}) < 1e-6);
		destroyQureg(qureg);
	}

	SECTION("multiplication controls apply q(x^2) then append x") {
		auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
				encoding, admit_reduced_odd_controls(controls_res->gates),
				qsvt_tools::GQSVTPostselection::Odd,
				qsvt_tools::GQSVTStrategy::Multiplication);
		REQUIRE(circuit_opt.has_value());

		auto const& layout = require_gqsvt_layout(*circuit_opt);
		Qureg qureg = createQureg(layout.total_qubits());
		set_qureg_state(qureg, embed_generalized_input(*circuit_opt,
		                                               Eigen::VectorXcd::Ones(1)));

		REQUIRE(qsvt_tools::apply_gqsvt(
				qureg, *circuit_opt, qsvt_tools::GQSVTPostselection::Odd, false));

		auto const output = extract_generalized_output(
				*circuit_opt, qureg, qsvt_tools::GQSVTPostselection::Odd);
		CHECK(std::abs(output(0) - std::complex<double>{0.5 * x * x * x, 0.0}) <
		      1e-6);
		destroyQureg(qureg);
	}
}

TEST_CASE(
		"Generalized multiplication route composes projected-unitary encodings",
		"[integration][qsvt][generalized][scalar][multiplication][circuit-"
		"encoding]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	qsp_tools::polynomial::Monomial<Scalar> poly(Eigen::VectorX<Scalar>::Zero(2));
	poly.coeffs_dense()(1) = Scalar{0.5, 0.0};
	auto controls_res = solver.find_gqsp_control_gates(poly);
	REQUIRE(controls_res.has_value());

	double constexpr x = 0.7;
	auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
			make_scalar_projected_encoding(x),
			admit_reduced_odd_controls(controls_res->gates),
			qsvt_tools::GQSVTPostselection::Odd,
			qsvt_tools::GQSVTStrategy::Multiplication);
	REQUIRE(circuit_opt.has_value());

	auto const& layout = require_gqsvt_layout(*circuit_opt);
	Qureg qureg = createQureg(layout.total_qubits());
	set_qureg_state(
			qureg, embed_generalized_input(*circuit_opt, Eigen::VectorXcd::Ones(1)));

	REQUIRE(qsvt_tools::apply_gqsvt(qureg, *circuit_opt,
	                                qsvt_tools::GQSVTPostselection::Odd, false));

	auto const output = extract_generalized_output(
			*circuit_opt, qureg, qsvt_tools::GQSVTPostselection::Odd);
	CHECK(std::abs(output(0) - std::complex<double>{0.5 * x * x * x, 0.0}) <
	      1e-6);

	destroyQureg(qureg);
}

TEST_CASE("Generalized oracle fixtures match scalar GQSVT action",
          "[integration][qsvt][generalized][oracle]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	auto const fixture = test::oracles::load_generalized();
	if (!fixture) {
		SKIP(
				"Generalized oracle fixtures are not committed yet. Regenerate with "
				"`test/data/gen_qsp_oracles.py`.");
	}

	for (auto const& oracle : fixture->cases) {
		check_gqsp_case(solver, oracle);
	}
}

#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc2y-extensions"
#endif

#include "qsvt_test_helpers.hpp"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <complex>
#include <cstddef>
#include <Eigen/Eigen>
#include <numbers>
#include <ranges>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr double kTransformTolerance = 2e-5;

class ContractQureg {
 public:
	explicit ContractQureg(int qubits) : value_(createQureg(qubits)) {}
	~ContractQureg() { destroyQureg(value_); }

	ContractQureg(ContractQureg const&) = delete;
	auto operator=(ContractQureg const&) -> ContractQureg& = delete;

	[[nodiscard]] auto value() -> Qureg& { return value_; }

 private:
	Qureg value_;
};

void check_complex_vector(Eigen::VectorXcd const& actual,
	                        Eigen::VectorXcd const& expected,
	                        double tolerance = kTransformTolerance) {
	REQUIRE(actual.size() == expected.size());
	for (Eigen::Index index = 0; index < actual.size(); ++index) {
		CAPTURE(index);
		CHECK_THAT(actual(index).real(),
		           Catch::Matchers::WithinAbs(expected(index).real(), tolerance));
		CHECK_THAT(actual(index).imag(),
		           Catch::Matchers::WithinAbs(expected(index).imag(), tolerance));
	}
}

auto contract_input() -> Eigen::Vector2cd {
	Eigen::Vector2cd input;
	input << complex_t{0.61, -0.17}, complex_t{-0.28, 0.71};
	return input.normalized();
}

auto nonhermitian_matrix() -> Eigen::Matrix2cd {
	return (Eigen::Matrix2cd{} << complex_t{0.41, 0.08},
	        complex_t{-0.19, 0.04}, complex_t{0.13, -0.11},
	        complex_t{0.56, -0.03})
			.finished();
}

auto positive_hermitian_matrix() -> Eigen::Matrix2cd {
	return (Eigen::Matrix2cd{} << 0.72, complex_t{0.14, 0.05},
	        complex_t{0.14, -0.05}, 0.39)
			.finished();
}

auto monomial_controls(std::size_t power, double coefficient)
		-> std::vector<Eigen::Matrix2cd> {
	using scalar_type = std::complex<double>;
	qsp_tools::polynomial::Monomial<scalar_type> polynomial(
			Eigen::VectorX<scalar_type>::Zero(
					static_cast<Eigen::Index>(power + 1U)));
	polynomial.coeffs_dense()(static_cast<Eigen::Index>(power)) = coefficient;
	qsp_tools::solvers::NLFTSolver<scalar_type> solver;
	auto controls = solver.find_gqsp_control_gates(polynomial);
	if (!controls) {
		throw std::runtime_error("failed to synthesize characterization controls");
	}
	return std::move(controls->gates);
}

auto monomial_phases(std::size_t power, double coefficient)
		-> qsp_tools::solvers::WxSymmetricPhases<double> {
	using scalar_type = std::complex<double>;
	qsp_tools::polynomial::Monomial<scalar_type> polynomial(
			Eigen::VectorX<scalar_type>::Zero(
					static_cast<Eigen::Index>(power + 1U)));
	polynomial.coeffs_dense()(static_cast<Eigen::Index>(power)) = coefficient;
	qsp_tools::solvers::NLFTSolver<scalar_type> solver;
	auto phases = solver.find_qsp_angles(polynomial);
	if (!phases) {
		throw std::runtime_error("failed to synthesize characterization phases");
	}
	return std::move(*phases);
}

enum class SVDOutput { LeftFromRight, LeftFromLeft, RightFromRight };

auto svd_polynomial_operator(Eigen::MatrixXcd const& matrix,
	                           std::size_t power,
	                           double coefficient,
	                           SVDOutput output) -> Eigen::MatrixXcd {
	Eigen::JacobiSVD<Eigen::MatrixXcd> svd(
			matrix, Eigen::ComputeFullU | Eigen::ComputeFullV);
	if (svd.singularValues().size() == 0 ||
	    svd.singularValues()(0) <= 0.0) {
		throw std::runtime_error("characterization matrix has no singular values");
	}
	auto const alpha = svd.singularValues()(0);
	Eigen::VectorXcd transformed(svd.singularValues().size());
	for (Eigen::Index index = 0; index < transformed.size(); ++index) {
		transformed(index) = coefficient *
		                     std::pow(svd.singularValues()(index) / alpha,
		                              static_cast<double>(power));
	}
	Eigen::MatrixXcd const diagonal = transformed.asDiagonal();
	if (output == SVDOutput::LeftFromRight) {
		return (svd.matrixU() * diagonal * svd.matrixV().adjoint()).eval();
	}
	if (output == SVDOutput::LeftFromLeft) {
		return (svd.matrixU() * diagonal * svd.matrixU().adjoint()).eval();
	}
	return (svd.matrixV() * diagonal * svd.matrixV().adjoint()).eval();
}

struct RouteSpec {
	std::string name;
	Eigen::MatrixXcd matrix;
	qsvt_tools::GQSVTControls controls;
	qsvt_tools::GQSVTPostselection postselection;
	qsvt_tools::GQSVTStrategy strategy;
	std::size_t expected_power;
	SVDOutput output;
};

void check_route(RouteSpec const& spec, double coefficient) {
	auto circuit = qsvt_tools::create_gqsvt_circuit(
			spec.matrix, spec.controls, spec.postselection, spec.strategy);
	REQUIRE(circuit);
	auto const& layout = require_gqsvt_layout(*circuit);
	CHECK(layout.strategy == spec.strategy);
	CHECK(layout.parity ==
	      (spec.postselection == qsvt_tools::GQSVTPostselection::Odd
				 ? qsvt_tools::GQSVTParity::Odd
				 : qsvt_tools::GQSVTParity::Even));
	REQUIRE(layout.output);

	auto const input = contract_input();
	ContractQureg qureg(layout.total_qubits());
	set_qureg_state(qureg.value(), embed_generalized_input(*circuit, input));
	REQUIRE(qsvt_tools::apply_gqsvt(qureg.value(), *circuit,
	                                spec.postselection, false));

	auto const extracted =
			extract_generalized_output(*circuit, qureg.value(), spec.postselection);
	Eigen::VectorXcd const actual = extracted.head(input.size());
	Eigen::VectorXcd const expected =
			svd_polynomial_operator(spec.matrix, spec.expected_power, coefficient,
			                        spec.output) *
			input;
	check_complex_vector(actual, expected);
	CHECK_THAT(calcTotalProb(qureg.value()),
	           Catch::Matchers::WithinAbs(expected.squaredNorm(),
	                                      kTransformTolerance));
}

template <typename Phases>
void check_pyqsp_samples(test::oracles::PyQSPConventionCase const& oracle,
	                       Phases const& phases) {
	for (auto const& sample : oracle.samples) {
		CAPTURE(sample.x);
		ContractQureg qureg(2);
		set_classic_top_block_input(qureg.value(), Eigen::VectorXcd::Ones(1));
		REQUIRE(qsvt_tools::apply_qsvt(
				qureg.value(), make_scalar_matrix(sample.x), phases,
				qsvt_tools::GQSVTPostselection::None,
				[x = sample.x](Eigen::MatrixXcd const&) {
					return std::optional{make_scalar_block_encoding(x)};
				}));
		auto const actual = extract_classic_output_block(
				qureg.value(), 1, phases.values().size());
		CHECK_THAT(actual(0).real(),
		           Catch::Matchers::WithinAbs(sample.value, 1e-6));
		CHECK_THAT(actual(0).imag(), Catch::Matchers::WithinAbs(0.0, 1e-6));
	}
}

}  // namespace

TEST_CASE("legacy contract standard QSVT matches the dense SVD output block",
	          "[legacy-contract][transform]") {
	double constexpr coefficient = 0.23;
	auto const matrix = nonhermitian_matrix();
	auto const input = contract_input();
	auto const required = query_qubits(matrix) + 1;
	REQUIRE_FALSE(matrix.isApprox(matrix.adjoint()));

	auto const odd_phases = monomial_phases(1, coefficient);
	ContractQureg odd_qureg(required);
	set_classic_top_block_input(odd_qureg.value(), input);
	REQUIRE(qsvt_tools::apply_qsvt(odd_qureg.value(), matrix, odd_phases));
	Eigen::VectorXcd const odd_actual = extract_classic_output_block(
			odd_qureg.value(), 2, odd_phases.values().size());
	Eigen::VectorXcd const odd_expected =
			svd_polynomial_operator(matrix, 1, coefficient,
			                        SVDOutput::LeftFromRight) *
			input;
	check_complex_vector(odd_actual, odd_expected);
	CHECK_THAT(calcTotalProb(odd_qureg.value()),
	           Catch::Matchers::WithinAbs(1.0, kTransformTolerance));

	auto const even_phases = monomial_phases(2, coefficient);
	ContractQureg even_qureg(required);
	set_classic_top_block_input(even_qureg.value(), input);
	REQUIRE(qsvt_tools::apply_qsvt(even_qureg.value(), matrix, even_phases));
	Eigen::VectorXcd const even_actual = extract_classic_output_block(
			even_qureg.value(), 2, even_phases.values().size());
	Eigen::VectorXcd const even_expected =
			svd_polynomial_operator(matrix, 2, coefficient,
			                        SVDOutput::RightFromRight) *
			input;
	Eigen::VectorXcd const left_from_right =
			svd_polynomial_operator(matrix, 2, coefficient,
			                        SVDOutput::LeftFromRight) *
			input;
	Eigen::VectorXcd const left_from_left =
			svd_polynomial_operator(matrix, 2, coefficient,
			                        SVDOutput::LeftFromLeft) *
			input;
	REQUIRE((even_expected - left_from_right).norm() > 1e-3);
	REQUIRE((even_expected - left_from_left).norm() > 1e-3);
	check_complex_vector(even_actual, even_expected);
	CHECK_THAT(calcTotalProb(even_qureg.value()),
	           Catch::Matchers::WithinAbs(1.0, kTransformTolerance));

	ContractQureg odd_rejected(required);
	set_classic_top_block_input(odd_rejected.value(), input);
	Eigen::VectorXcd const odd_before = qureg_state(odd_rejected.value());
	CHECK(qsvt_tools::apply_qsvt_checked(
			odd_rejected.value(), matrix, odd_phases,
			qsvt_tools::GQSVTPostselection::Odd) ==
	      qsvt_tools::QSVTApplyStatus::UnsupportedPostselection);
	check_complex_vector(qureg_state(odd_rejected.value()), odd_before, 0.0);

	ContractQureg even_rejected(required);
	set_classic_top_block_input(even_rejected.value(), input);
	Eigen::VectorXcd const even_before = qureg_state(even_rejected.value());
	CHECK(qsvt_tools::apply_qsvt_checked(
			even_rejected.value(), matrix, even_phases,
			qsvt_tools::GQSVTPostselection::Even) ==
	      qsvt_tools::QSVTApplyStatus::UnsupportedPostselection);
	check_complex_vector(qureg_state(even_rejected.value()), even_before, 0.0);
}

TEST_CASE("legacy contract GQSVT routes preserve postselected SVD blocks",
	          "[legacy-contract][transform]") {
	double constexpr coefficient = 0.23;
	auto const linear = monomial_controls(1, coefficient);
	auto const quadratic = monomial_controls(2, coefficient);
	auto const hermitian = positive_hermitian_matrix();
	auto const general = nonhermitian_matrix();

	std::vector<RouteSpec> const routes{
			{.name = "direct Hermitian odd",
			 .matrix = hermitian,
			 .controls = qsvt_tools::GQSVTControls::direct(linear),
			 .postselection = qsvt_tools::GQSVTPostselection::Odd,
			 .strategy = qsvt_tools::GQSVTStrategy::DirectHermitian,
			 .expected_power = 1,
			 .output = SVDOutput::LeftFromRight},
			{.name = "direct Hermitian even",
			 .matrix = hermitian,
			 .controls = qsvt_tools::GQSVTControls::direct(quadratic),
			 .postselection = qsvt_tools::GQSVTPostselection::Even,
			 .strategy = qsvt_tools::GQSVTStrategy::DirectHermitian,
			 .expected_power = 2,
			 .output = SVDOutput::RightFromRight},
			{.name = "Hermitianized odd",
			 .matrix = general,
			 .controls = qsvt_tools::GQSVTControls::direct(linear),
			 .postselection = qsvt_tools::GQSVTPostselection::Odd,
			 .strategy = qsvt_tools::GQSVTStrategy::Hermitianized,
			 .expected_power = 1,
			 .output = SVDOutput::LeftFromRight},
			{.name = "Hermitianized even",
			 .matrix = general,
			 .controls = qsvt_tools::GQSVTControls::direct(quadratic),
			 .postselection = qsvt_tools::GQSVTPostselection::Even,
			 .strategy = qsvt_tools::GQSVTStrategy::Hermitianized,
			 .expected_power = 2,
			 .output = SVDOutput::RightFromRight},
			{.name = "multiplication odd",
			 .matrix = general,
			 .controls = qsvt_tools::GQSVTControls::reduced_odd(linear),
			 .postselection = qsvt_tools::GQSVTPostselection::Odd,
			 .strategy = qsvt_tools::GQSVTStrategy::Multiplication,
			 .expected_power = 3,
			 .output = SVDOutput::LeftFromRight},
			{.name = "multiplication even",
			 .matrix = general,
			 .controls = qsvt_tools::GQSVTControls::reduced_even(linear),
			 .postselection = qsvt_tools::GQSVTPostselection::Even,
			 .strategy = qsvt_tools::GQSVTStrategy::Multiplication,
			 .expected_power = 2,
			 .output = SVDOutput::RightFromRight},
	};

	for (auto const& route : routes) {
		DYNAMIC_SECTION(route.name) { check_route(route, coefficient); }
	}
}

TEST_CASE("legacy contract tagged py-qsp fixtures preserve phase order",
	          "[legacy-contract][transform]") {
	auto const fixture = test::oracles::load_pyqsp_conventions();
	REQUIRE(fixture);
	REQUIRE(fixture->pyqsp_version == "0.2.0");

	for (auto const& oracle : fixture->cases) {
		DYNAMIC_SECTION(oracle.convention << " / " << oracle.name) {
			if (oracle.convention == "pyqsp-wx-symmetric") {
				auto phases =
						qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(
								oracle.angles);
				REQUIRE(phases);
				REQUIRE(phases->values().size() == oracle.angles.size());
				for (std::size_t index = 0; index < oracle.angles.size(); ++index) {
					CAPTURE(index);
					CHECK(phases->values()[index] == oracle.angles[index]);
				}
				auto const canonical = qsp_tools::solvers::lower_to_canonical(*phases);
				CHECK(std::ranges::equal(canonical.values(), oracle.angles));
				check_pyqsp_samples(oracle, *phases);
			} else {
				REQUIRE(oracle.convention == "pyqsp-wx-laurent");
				auto phases =
						qsp_tools::solvers::make_pyqsp_wx_laurent_phases<double>(
								oracle.angles);
				REQUIRE(phases);
				REQUIRE(phases->values().size() == oracle.angles.size());
				for (std::size_t index = 0; index < oracle.angles.size(); ++index) {
					CAPTURE(index);
					CHECK(phases->values()[index] == oracle.angles[index]);
				}
				auto const canonical = qsp_tools::solvers::lower_to_canonical(*phases);
				REQUIRE(canonical.values().size() == oracle.angles.size());
				CHECK(canonical.values().front() ==
				      oracle.angles.front() + std::numbers::pi / 2.0);
				for (std::size_t index = 1; index < oracle.angles.size(); ++index) {
					CAPTURE(index);
					CHECK(canonical.values()[index] == oracle.angles[index]);
				}
				check_pyqsp_samples(oracle, *phases);
			}
		}
	}
}

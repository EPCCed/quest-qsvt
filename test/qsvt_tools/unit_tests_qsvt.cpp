//
// Created by erich on 3/7/25.
//

#include "config/eigen.hpp"
#include "standard_qsvt.hpp"
#include "qsvt.hpp"
#include "encoding/projected_unitary_encoding.hpp"
#include "qsp_solver.hpp"
#include "qsp_oracles.hpp"
#include "test_helpers.hpp"
#include "../../src/io/json_reader/include/pennylane_inverse_catalog.hpp"

#include <quest.h>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>
#include <array>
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
constexpr double kDefaultInverseActionTol = 3e-2;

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

auto generate_test_controls(int num_angles) -> std::vector<Eigen::Matrix2cd> {
	static auto gen = test::support::make_rng(7U);
	auto const angle_pairs =
			test::support::random_angle_pairs(static_cast<std::size_t>(num_angles), gen);
	std::vector<Eigen::Matrix2cd> controls;
	controls.reserve(angle_pairs.size());
	for (auto const& [theta, phi] : angle_pairs) {
		controls.push_back(qsvt_tools::gates::qubit_r_gate_matrix(theta, phi));
	}
	return controls;
}

auto query_qubits(Eigen::MatrixXcd const& matrix) -> int {
	auto const encoding = qsvt_tools::block_encoding::create_block_encoding(matrix);
	if (!encoding) {
		throw std::runtime_error("failed to build block encoding for test matrix");
	}
	return static_cast<int>(std::countr_zero(
			static_cast<std::uint64_t>(encoding->U.rows())));
}

auto require_generalized_layout(qsvt_tools::circuit::Circuit const& circuit)
		-> qsvt_tools::circuit::GeneralizedCircuitLayout const& {
	if (!circuit.generalized_layout().has_value()) {
		throw std::runtime_error("generalized circuit is missing layout metadata");
	}
	return circuit.generalized_layout().value();
}

void set_qureg_state(Qureg& qureg, Eigen::VectorXcd const& state) {
	std::vector<qcomp> amps(static_cast<std::size_t>(qureg.numAmps),
	                        qcomp{0.0, 0.0});
	for (Eigen::Index i = 0; i < state.size(); ++i) {
		amps[static_cast<std::size_t>(i)] = state(i);
	}
	setQuregAmps(qureg, 0, amps);
}

auto qureg_state(Qureg qureg) -> Eigen::VectorXcd {
	auto amps = getQuregAmps(qureg, 0, qureg.numAmps);
	Eigen::VectorXcd state(qureg.numAmps);
	for (Eigen::Index i = 0; i < state.size(); ++i) {
		state(i) = amps[static_cast<std::size_t>(i)];
	}
	return state;
}

auto embed_generalized_input(qsvt_tools::circuit::Circuit const& circuit,
                             Eigen::VectorXcd const& logical_state)
		-> Eigen::VectorXcd {
	auto const& layout = require_generalized_layout(circuit);
	auto embedded = qsvt_tools::circuit::embed_logical_state(
			layout.input, logical_state, layout.total_qubits());
	if (!embedded) {
		throw std::runtime_error("failed to embed generalized logical input");
	}
	return *embedded;
}

auto extract_generalized_output(qsvt_tools::circuit::Circuit const& circuit,
                                Qureg qureg,
                                qsvt_tools::GQSVTPostselection postselection)
		-> Eigen::VectorXcd {
	auto const& layout = require_generalized_layout(circuit);
	auto const* logical_layout = &layout.input;
	if (postselection != qsvt_tools::GQSVTPostselection::None) {
		if (!layout.output.has_value()) {
			throw std::runtime_error(
					"missing generalized output layout for postselected circuit");
		}
		logical_layout = &layout.output.value();
	}
	auto extracted = qsvt_tools::circuit::extract_logical_state(
			qureg_state(qureg), *logical_layout);
	if (!extracted) {
		throw std::runtime_error("failed to extract generalized logical output");
	}
	return *extracted;
}

void set_classic_top_block_input(Qureg& qureg, Eigen::VectorXcd const& data_state) {
	std::vector<qcomp> amps(static_cast<std::size_t>(qureg.numAmps),
	                        qcomp{0.0, 0.0});
	for (int i = 0; i < data_state.size(); ++i) {
		amps[static_cast<std::size_t>(i) << 1U] = data_state(i);
	}
	setQuregAmps(qureg, 0, amps);
}

auto extract_classic_output_block(Qureg qureg,
                                  int dim,
                                  std::size_t phase_count) -> Eigen::VectorXcd {
	(void)phase_count;
	auto amps = getQuregAmps(qureg, 0, qureg.numAmps);
	Eigen::VectorXcd result(dim);
	for (int i = 0; i < dim; ++i) {
		result(i) = amps[static_cast<std::size_t>(i) << 1U];
	}
	return result;
}

auto make_scalar_matrix(double x) -> Eigen::MatrixXcd {
	Eigen::MatrixXcd matrix(1, 1);
	matrix(0, 0) = x;
	return matrix;
}

template <typename Scalar>
auto monomial_poly(std::vector<double> const& coeffs)
		-> qsp_tools::polynomial::Monomial<Scalar> {
	qsp_tools::polynomial::Monomial<Scalar> poly(
			Eigen::VectorX<Scalar>::Zero(
					static_cast<Eigen::Index>(coeffs.size())));
	for (std::size_t idx = 0; idx < coeffs.size(); ++idx) {
		poly.coeffs_dense()(static_cast<Eigen::Index>(idx)) =
				Scalar{coeffs[idx], 0.0};
	}
	return poly;
}

auto make_scalar_block_encoding(double x)
		-> qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>;

auto check_gqsp_case(qsp_tools::solvers::NLFTSolver<std::complex<double>> const& solver,
                     test::oracles::GeneralizedCase const& oracle) -> void {
	auto const poly =
			monomial_poly<std::complex<double>>(oracle.monomial_coefficients);
	auto const controls = solver.find_gqsp_control_gates(poly);
	REQUIRE(controls.has_value());

	double const tol = oracle.min_abs_x > 0.0 ? 2e-5 : 1e-6;
	for (auto const& sample : oracle.samples) {
		auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
				make_scalar_matrix(sample.x), controls->gates,
				qsvt_tools::GQSVTPostselection::None,
				qsvt_tools::GQSVTStrategy::DirectHermitian, 1e-12,
				[sample](Eigen::MatrixXcd const&) {
					return std::optional{make_scalar_block_encoding(sample.x)};
				});
		REQUIRE(circuit_opt.has_value());
		auto const& layout = require_generalized_layout(*circuit_opt);
		Qureg qureg = createQureg(layout.total_qubits());
		set_qureg_state(qureg,
		                embed_generalized_input(*circuit_opt, Eigen::VectorXcd::Ones(1)));

		REQUIRE(qsvt_tools::apply_gqsvt(
				qureg, *circuit_opt, qsvt_tools::GQSVTPostselection::None, false));

		auto const output = extract_generalized_output(
				*circuit_opt, qureg, qsvt_tools::GQSVTPostselection::None);
		std::complex<double> const expected{sample.value, 0.0};

		INFO("case=" << oracle.name);
		INFO("solver=" << oracle.solver);
		INFO("x=" << sample.x);
		INFO("output=" << output(0));
		INFO("expected=" << expected);

		CHECK(std::abs(output(0) - expected) < tol);

		destroyQureg(qureg);
	}
}

auto make_scalar_block_encoding(double x)
		-> qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd> {
	double const s = std::sqrt(std::max(0.0, 1.0 - x * x));

	qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd> encoding;
	encoding.U = (Eigen::Matrix2cd{} << x, s, s, -x).finished();
	encoding.PiL = (Eigen::Matrix<std::complex<double>, 2, 1>{} << 1.0, 0.0).finished();
	encoding.PiR = encoding.PiL;
	encoding.alpha = 1.0;
	return encoding;
}

auto make_scalar_projected_encoding(double x)
		-> qsvt_tools::encoding::ProjectedUnitaryEncodingCircuit {
	auto projected =
			qsvt_tools::encoding::from_block_encoding(make_scalar_block_encoding(x));
	if (!projected) {
		throw std::runtime_error("failed to create scalar circuit encoding");
	}
	return *projected;
}

auto scalar_projector_phase_unitary(double phase) -> Eigen::Matrix2cd {
	std::complex<double> const plus = std::exp(std::complex<double>{0.0, phase});
	std::complex<double> const minus =
			std::exp(std::complex<double>{0.0, -phase});
	return (Eigen::Matrix2cd{} << plus, 0.0, 0.0, minus).finished();
}

auto wx_to_reflection_phases_for_test(std::vector<double> const& phases,
                                      double lambda) -> std::vector<double> {
	std::vector<double> shifted = phases;
	if (shifted.empty()) {
		return shifted;
	}

	shifted.front() += lambda - std::numbers::pi / 4.0;
	if (shifted.size() == 1U) {
		shifted.front() -= std::numbers::pi / 4.0;
		return shifted;
	}

	for (std::size_t idx = 1; idx + 1 < shifted.size(); ++idx) {
		shifted[idx] -= std::numbers::pi / 2.0;
	}
	shifted.back() -= std::numbers::pi / 4.0;
	return shifted;
}

auto eval_bare_reflection_qsvt_scalar(std::vector<double> const& phases,
                                      double x,
                                      double lambda = 0.0) -> Eigen::Matrix2cd {
	auto const encoding = make_scalar_block_encoding(x);
	auto const reflection_phases = wx_to_reflection_phases_for_test(phases, lambda);
	auto const degree = reflection_phases.size() - 1U;

	Eigen::Matrix2cd seq =
			scalar_projector_phase_unitary(reflection_phases.front());
	if (degree == 0U) {
		return seq;
	}

	if ((degree & 1U) == 1U) {
		seq *= encoding.U;
		seq *= scalar_projector_phase_unitary(reflection_phases[1]);
		for (std::size_t j = 1; j <= (degree - 1U) / 2U; ++j) {
			seq *= encoding.U.adjoint();
			seq *= scalar_projector_phase_unitary(reflection_phases[2U * j]);
			seq *= encoding.U;
			seq *= scalar_projector_phase_unitary(reflection_phases[2U * j + 1U]);
		}
	} else {
		for (std::size_t j = 1; j <= degree / 2U; ++j) {
			seq *= encoding.U.adjoint();
			seq *= scalar_projector_phase_unitary(reflection_phases[2U * j - 1U]);
			seq *= encoding.U;
			seq *= scalar_projector_phase_unitary(reflection_phases[2U * j]);
		}
	}

	return seq;
}

struct SignalProjection {
	std::complex<double> top_plus{};
	std::complex<double> top_minus{};
	std::complex<double> bottom_plus{};
	std::complex<double> bottom_minus{};
};

auto extract_signal_projections(Qureg qureg) -> SignalProjection {
	auto amps = getQuregAmps(qureg, 0, qureg.numAmps);
	double const inv_sqrt2 = 1.0 / std::sqrt(2.0);
	return SignalProjection{
			.top_plus = (amps[0] + amps[1]) * inv_sqrt2,
			.top_minus = (amps[0] - amps[1]) * inv_sqrt2,
			.bottom_plus = (amps[2] + amps[3]) * inv_sqrt2,
			.bottom_minus = (amps[2] - amps[3]) * inv_sqrt2,
	};
}

auto align_global_phase(Eigen::VectorXcd actual, Eigen::VectorXcd const& expected)
		-> Eigen::VectorXcd {
	std::complex<double> const overlap = expected.dot(actual);
	double const magnitude = std::abs(overlap);
	if (magnitude > 1e-12) {
		actual *= std::conj(overlap / magnitude);
	}
	return actual;
}

auto align_global_phase(Eigen::MatrixXcd actual, Eigen::MatrixXcd const& expected)
		-> Eigen::MatrixXcd {
	std::complex<double> const overlap =
			(expected.adjoint() * actual).trace();
	double const magnitude = std::abs(overlap);
	if (magnitude > 1e-12) {
		actual *= std::conj(overlap / magnitude);
	}
	return actual;
}

enum class InverseMethod : std::uint8_t { Generalized, Classic };

using inverse_catalog = utils::reader::inverse::PennylaneInverseCatalog;

auto default_inverse_classic_angles(Eigen::MatrixXcd const& matrix)
		-> std::vector<double>;

template <typename Scalar>
auto make_inverse_family_poly(inverse_catalog::Family const& family)
		-> qsp_tools::polynomial::Chebyshev<Scalar> {
	Eigen::Map<const Eigen::VectorXd> coeffs_real(
			family.chebyshev_coefficients.data(),
			static_cast<Eigen::Index>(family.chebyshev_coefficients.size()));
	return qsp_tools::polynomial::Chebyshev<Scalar>{
			coeffs_real.template cast<Scalar>(), 0};
}

auto inverse_family_value(inverse_catalog::Family const& family, double x) -> double {
	auto const poly = make_inverse_family_poly<std::complex<double>>(family);
	return std::real(poly.evaluate(x));
}

auto select_default_inverse_family(Eigen::MatrixXcd const& matrix)
		-> inverse_catalog::Family const& {
	Eigen::JacobiSVD<Eigen::MatrixXcd> svd(
			matrix, Eigen::ComputeThinU | Eigen::ComputeThinV);
	if (svd.singularValues().size() == 0 || !std::isfinite(svd.singularValues()(0)) ||
	    svd.singularValues()(0) <= 1e-15) {
		throw std::runtime_error(
				"failed to compute inverse family condition number");
	}
	double const sigma_max = svd.singularValues()(0);
	double const sigma_min =
			svd.singularValues()(svd.singularValues().size() - 1);
	if (!std::isfinite(sigma_min) || sigma_min <= 1e-15) {
		throw std::runtime_error("inverse family selection requires full rank");
	}

	auto selection =
			inverse_catalog::select_for_condition_number(sigma_max / sigma_min, 0.01);
	if (!selection) {
		throw std::runtime_error(selection.error());
	}
	return selection->families.front().get();
}

template <typename Scalar>
auto make_selected_inverse_poly(Eigen::MatrixXcd const& matrix)
		-> qsp_tools::polynomial::Chebyshev<Scalar> {
	auto const& family = select_default_inverse_family(matrix);
	return make_inverse_family_poly<Scalar>(family);
}

auto default_inverse_generalized_controls(Eigen::MatrixXcd const& matrix)
		-> std::vector<Eigen::Matrix2cd> {
	using Scalar = std::complex<double>;
	using Solver = qsp_tools::solvers::NLFTSolver<Scalar>;

	Solver solver;
	auto res = solver.find_gqsp_control_gates(
			make_selected_inverse_poly<Scalar>(matrix));
	if (!res) {
		throw std::runtime_error(
				"failed to synthesize generalized default inverse controls");
	}
	return res->gates;
}

auto default_inverse_classic_angles(Eigen::MatrixXcd const& matrix)
		-> std::vector<double> {
	using Scalar = std::complex<double>;
	using Solver = qsp_tools::solvers::NLFTSolver<Scalar>;

	Solver solver;
	auto res = solver.find_qsp_angles(make_selected_inverse_poly<Scalar>(matrix));
	if (!res) {
		throw std::runtime_error("failed to synthesize classic default inverse phases");
	}
	return res->angles;
}

auto direct_inverse_family_operator(Eigen::MatrixXcd const& matrix,
                                    inverse_catalog::Family const& family)
		-> Eigen::MatrixXcd {
	Eigen::JacobiSVD<Eigen::MatrixXcd> svd(
			matrix, Eigen::ComputeFullU | Eigen::ComputeFullV);
	if (svd.singularValues().size() == 0 || !std::isfinite(svd.singularValues()(0)) ||
	    svd.singularValues()(0) <= 1e-15) {
		throw std::runtime_error(
				"failed to compute singular values for direct inverse-family operator");
	}

	double const alpha = svd.singularValues()(0);
	Eigen::VectorXcd transformed(svd.singularValues().size());
	for (Eigen::Index idx = 0; idx < transformed.size(); ++idx) {
		transformed(idx) = std::complex<double>{
				inverse_family_value(family, svd.singularValues()(idx) / alpha), 0.0};
	}

	return (svd.matrixU() * transformed.asDiagonal() *
	        svd.matrixV().adjoint())
			.eval();
}

auto solve_inverse_family_operator(Eigen::MatrixXcd const& matrix,
                                   inverse_catalog::Family const& family)
		-> Eigen::MatrixXcd {
	Eigen::JacobiSVD<Eigen::MatrixXcd> svd(
			matrix, Eigen::ComputeFullU | Eigen::ComputeFullV);
	if (svd.singularValues().size() == 0 || !std::isfinite(svd.singularValues()(0)) ||
	    svd.singularValues()(0) <= 1e-15) {
		throw std::runtime_error(
				"failed to compute singular values for solve inverse-family operator");
	}

	double const alpha = svd.singularValues()(0);
	double const physical_scale = alpha * family.reciprocal_scale;
	Eigen::VectorXcd transformed(svd.singularValues().size());
	for (Eigen::Index idx = 0; idx < transformed.size(); ++idx) {
		transformed(idx) = std::complex<double>{
				inverse_family_value(family, svd.singularValues()(idx) / alpha) /
						physical_scale,
				0.0};
	}

	return (svd.matrixV() * transformed.asDiagonal() *
	        svd.matrixU().adjoint())
			.eval();
}

auto default_inverse_direct_operator(Eigen::MatrixXcd const& matrix)
		-> Eigen::MatrixXcd {
	return direct_inverse_family_operator(matrix, select_default_inverse_family(matrix));
}

auto default_inverse_solve_operator_expected(Eigen::MatrixXcd const& matrix)
		-> Eigen::MatrixXcd {
	return solve_inverse_family_operator(matrix, select_default_inverse_family(matrix));
}

auto apply_default_inverse(Eigen::MatrixXcd const& matrix,
                           Eigen::VectorXcd const& input_state,
                           InverseMethod method) -> Eigen::VectorXcd {
	if (method == InverseMethod::Generalized) {
		auto const controls = default_inverse_generalized_controls(matrix);
		auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
				matrix, controls, qsvt_tools::GQSVTPostselection::Odd,
				qsvt_tools::GQSVTStrategy::Auto);
		if (!circuit_opt) {
			throw std::runtime_error("failed to build generalized default inverse");
		}
		auto const& layout = require_generalized_layout(*circuit_opt);
		Qureg qureg = createQureg(layout.total_qubits());

		Eigen::VectorXcd input =
				Eigen::VectorXcd::Zero(layout.input.isometry.cols());
		input.head(input_state.size()) = input_state;
		set_qureg_state(qureg, embed_generalized_input(*circuit_opt, input));

		bool const success = qsvt_tools::apply_gqsvt(
				qureg, *circuit_opt, qsvt_tools::GQSVTPostselection::Odd, false);
		if (!success) {
			destroyQureg(qureg);
			throw std::runtime_error("failed to apply generalized default inverse");
		}

		Eigen::VectorXcd const output =
				extract_generalized_output(*circuit_opt, qureg,
				                           qsvt_tools::GQSVTPostselection::Odd)
						.head(matrix.rows());
		destroyQureg(qureg);
		return output;
	}

	auto const angles = default_inverse_classic_angles(matrix);
	int const total_qubits = query_qubits(matrix) + 1;
	Qureg qureg = createQureg(total_qubits);

	Eigen::VectorXcd input = Eigen::VectorXcd::Zero(1 << (total_qubits - 1));
	input.head(input_state.size()) = input_state;
	set_classic_top_block_input(qureg, input);

	bool const success =
			qsvt_tools::apply_qsvt(qureg, matrix, angles, 0.0,
			                       qsvt_tools::GQSVTPostselection::None);
	if (!success) {
		destroyQureg(qureg);
		throw std::runtime_error("failed to apply classic default inverse");
	}

	Eigen::VectorXcd const output =
			extract_classic_output_block(qureg,
			                             static_cast<int>(matrix.rows()),
			                             angles.size());
	destroyQureg(qureg);
	return output;
}

auto reconstruct_default_inverse_operator(Eigen::MatrixXcd const& matrix,
                                          InverseMethod method) -> Eigen::MatrixXcd {
	Eigen::MatrixXcd reconstructed(matrix.rows(), matrix.cols());
	for (int col = 0; col < matrix.cols(); ++col) {
		reconstructed.col(col) =
				apply_default_inverse(matrix, Eigen::VectorXcd::Unit(matrix.cols(), col),
				                      method);
	}
	return reconstructed;
}

template <typename Engine>
auto random_unitary(Eigen::Index dim, Engine& rng) -> Eigen::MatrixXcd {
	Eigen::MatrixXcd mat = test::support::random_complex_matrix(dim, dim, rng);
	Eigen::HouseholderQR<Eigen::MatrixXcd> qr(mat);
	Eigen::MatrixXcd unitary =
			qr.householderQ() * Eigen::MatrixXcd::Identity(dim, dim);
	Eigen::MatrixXcd const upper =
			qr.matrixQR().template triangularView<Eigen::Upper>();
	for (Eigen::Index idx = 0; idx < dim; ++idx) {
		auto const diag = upper(idx, idx);
		double const mag = std::abs(diag);
		if (mag > 1e-12) {
			unitary.col(idx) *= std::conj(diag / mag);
		}
	}
	return unitary;
}

template <typename Engine>
auto random_bounded_hermitian(Eigen::Index dim,
                              Engine& rng,
                              double kappa = 2.0) -> Eigen::MatrixXcd {
	Eigen::VectorXd diag(dim);
	for (Eigen::Index idx = 0; idx < dim; ++idx) {
		double const magnitude = test::support::uniform_real(rng, 1.0 / kappa, 1.0);
		double const sign = test::support::uniform_real(rng, 0.0, 1.0) < 0.5 ? -1.0 : 1.0;
		diag(idx) = sign * magnitude;
	}
	diag(0) = 1.0;

	Eigen::MatrixXcd const unitary = random_unitary(dim, rng);
	Eigen::MatrixXcd const diagonal =
			diag.cast<std::complex<double>>().asDiagonal().toDenseMatrix();
	return unitary * diagonal *
	       unitary.adjoint();
}

auto padded_dim(Eigen::Index dim) -> Eigen::Index {
	return static_cast<Eigen::Index>(std::bit_ceil(
			static_cast<std::uint64_t>(std::max<Eigen::Index>(1, dim))));
}

auto apply_default_inverse_solve_style(Eigen::MatrixXcd const& matrix,
                                       Eigen::VectorXcd const& rhs,
                                       InverseMethod method) -> Eigen::VectorXcd {
	auto const& family = select_default_inverse_family(matrix);
	Eigen::JacobiSVD<Eigen::MatrixXcd> svd(
			matrix, Eigen::ComputeThinU | Eigen::ComputeThinV);
	if (svd.singularValues().size() == 0 || !std::isfinite(svd.singularValues()(0)) ||
	    svd.singularValues()(0) <= 1e-15) {
		throw std::runtime_error(
				"failed to compute solve-style inverse physical scale");
	}
	double const physical_scale = svd.singularValues()(0) * family.reciprocal_scale;

	Eigen::MatrixXcd const solve_matrix = matrix.adjoint();
	Eigen::Index const rhs_dim = padded_dim(matrix.rows());
	Eigen::Index const solution_dim = padded_dim(matrix.cols());

	Eigen::VectorXcd rhs_padded = Eigen::VectorXcd::Zero(rhs_dim);
	rhs_padded.head(rhs.size()) = rhs;

	if (method == InverseMethod::Generalized) {
		auto const controls = default_inverse_generalized_controls(matrix);
		auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
				solve_matrix, controls, qsvt_tools::GQSVTPostselection::Odd,
				qsvt_tools::GQSVTStrategy::Auto);
		if (!circuit_opt) {
			throw std::runtime_error(
					"failed to build generalized default inverse solve circuit");
		}
		auto const& layout = require_generalized_layout(*circuit_opt);
		Qureg qureg = createQureg(layout.total_qubits());
		set_qureg_state(qureg, embed_generalized_input(*circuit_opt, rhs_padded));

		bool const success = qsvt_tools::apply_gqsvt(
				qureg, *circuit_opt, qsvt_tools::GQSVTPostselection::Odd, false);
		if (!success) {
			destroyQureg(qureg);
			throw std::runtime_error(
					"failed to apply generalized default inverse in solve layout");
		}

		Eigen::VectorXcd const output =
				extract_generalized_output(*circuit_opt, qureg,
				                           qsvt_tools::GQSVTPostselection::Odd)
						.head(solution_dim);
		destroyQureg(qureg);
		return output.head(matrix.cols()) / physical_scale;
	}

	auto const angles = default_inverse_classic_angles(matrix);
	int const total_qubits = query_qubits(solve_matrix) + 1;
	Qureg qureg = createQureg(total_qubits);
	set_classic_top_block_input(qureg, rhs_padded);

	bool const success =
			qsvt_tools::apply_qsvt(qureg, solve_matrix, angles, 0.0,
			                       qsvt_tools::GQSVTPostselection::None);
	if (!success) {
		destroyQureg(qureg);
		throw std::runtime_error(
				"failed to apply classic default inverse in solve layout");
	}

	Eigen::VectorXcd const output =
			extract_classic_output_block(qureg, static_cast<int>(solution_dim),
			                             angles.size());
	destroyQureg(qureg);
	return output.head(matrix.cols()) / physical_scale;
}

auto reconstruct_default_inverse_solve_operator(Eigen::MatrixXcd const& matrix,
                                                InverseMethod method)
		-> Eigen::MatrixXcd {
	Eigen::MatrixXcd reconstructed(matrix.cols(), matrix.rows());
	for (Eigen::Index col = 0; col < matrix.rows(); ++col) {
		reconstructed.col(col) = apply_default_inverse_solve_style(
				matrix, Eigen::VectorXcd::Unit(matrix.rows(), col), method);
	}
	return reconstructed;
}

template <typename Engine>
auto random_bounded_matrix(Eigen::Index rows,
                           Eigen::Index cols,
                           Engine& rng,
                           double kappa = 2.0) -> Eigen::MatrixXcd {
	Eigen::Index const rank = std::min(rows, cols);
	Eigen::VectorXd singular_values(rank);
	singular_values(0) = 1.0;
	for (Eigen::Index idx = 1; idx < rank; ++idx) {
		singular_values(idx) = test::support::uniform_real(rng, 1.0 / kappa, 1.0);
	}

	Eigen::MatrixXcd const left = random_unitary(rows, rng).leftCols(rank);
	Eigen::MatrixXcd const right = random_unitary(cols, rng).leftCols(rank);
	return left * singular_values.cast<std::complex<double>>().asDiagonal() *
	       right.adjoint();
}

auto inverse_action_error_with_fixed_controls(
		Eigen::Matrix2cd const& matrix,
		std::vector<Eigen::Matrix2cd> const& controls,
		Eigen::Vector2cd const& input_state) -> double {
	auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
			matrix, controls, qsvt_tools::GQSVTPostselection::Odd,
			qsvt_tools::GQSVTStrategy::Auto);
	if (!circuit_opt) {
		return std::numeric_limits<double>::infinity();
	}
	auto const& layout = require_generalized_layout(*circuit_opt);
	Qureg qureg = createQureg(layout.total_qubits());
	Eigen::VectorXcd input = Eigen::VectorXcd::Zero(layout.input.isometry.cols());
	input(0) = input_state(0);
	input(1) = input_state(1);
	set_qureg_state(qureg, embed_generalized_input(*circuit_opt, input));

	bool const success = qsvt_tools::apply_gqsvt(
			qureg, *circuit_opt, qsvt_tools::GQSVTPostselection::Odd, true);
	if (!success) {
		destroyQureg(qureg);
		return std::numeric_limits<double>::infinity();
	}

	Eigen::VectorXcd const output =
			extract_generalized_output(*circuit_opt, qureg,
			                           qsvt_tools::GQSVTPostselection::Odd);
	destroyQureg(qureg);

	Eigen::Vector2cd actual = output.head(2).normalized();
	Eigen::Vector2cd const expected =
			(default_inverse_direct_operator(matrix) * input_state).normalized();

	std::complex<double> const overlap = expected.dot(actual);
	double const mag = std::abs(overlap);
	if (mag > 1e-12) {
		actual *= std::conj(overlap / mag);
	}
	return (actual - expected).norm();
}

auto inverse_poly_test_inputs()
				-> std::tuple<Eigen::MatrixXcd, std::vector<Eigen::Matrix2cd>,
				              Eigen::Matrix2cd> {
	// Diagonal matrix with singular values {2, 3}; alpha = ||A|| = 3.
	Eigen::MatrixXcd matrix = Eigen::MatrixXcd::Zero(2, 2);
	matrix(0, 0) = 2.0;
	matrix(1, 1) = 3.0;

	return {matrix, default_inverse_generalized_controls(matrix),
	        default_inverse_direct_operator(matrix)};
}

}  // namespace

TEST_CASE("GQSVT circuit construction validates dimensions",
          "[unit][qsvt][circuit]") {
	constexpr int matrix_size = 4;
	constexpr int num_angles = 4;
	auto controls = generate_test_controls(num_angles);

	SECTION("Hermitian matrix") {
		auto matrix = random_hermitian_matrix(matrix_size);
		auto circuit_opt = qsvt_tools::create_gqsvt_circuit(matrix, controls);
		REQUIRE(circuit_opt);
		CHECK(circuit_opt->size() >= static_cast<std::size_t>(num_angles));
		auto const& layout = require_generalized_layout(*circuit_opt);
		CHECK(layout.strategy == qsvt_tools::GQSVTStrategy::DirectHermitian);
		CHECK(layout.total_qubits() == query_qubits(matrix) + 1);
	}

	SECTION("Non-Hermitian matrix") {
		auto matrix = qsvt_tools::block_encoding::pad_matrix_to_power_of_2(
				random_matrix<std::complex<double>>(matrix_size, matrix_size));
		auto circuit_opt = qsvt_tools::create_gqsvt_circuit(matrix, controls);
		REQUIRE(circuit_opt);
		CHECK(circuit_opt->size() >= static_cast<std::size_t>(num_angles));
		auto const& layout = require_generalized_layout(*circuit_opt);
		CHECK(layout.strategy == qsvt_tools::GQSVTStrategy::Hermitianized);
		CHECK(layout.total_qubits() == query_qubits(matrix) + 2);
	}

	SECTION("Rectangular matrix is lifted into a power-of-two ambient block encoding") {
		Eigen::MatrixXcd const matrix =
				random_matrix<std::complex<double>>(matrix_size + 2, matrix_size * 4);
		auto const encoding = qsvt_tools::block_encoding::create_block_encoding(matrix);
		REQUIRE(encoding);
		REQUIRE(utils::matrix::is_power_of_2(encoding->U.rows()));

		auto circuit_opt = qsvt_tools::create_gqsvt_circuit(matrix, controls);
		REQUIRE(circuit_opt);
		CHECK(circuit_opt->size() >= static_cast<std::size_t>(num_angles));
		auto const& layout = require_generalized_layout(*circuit_opt);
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
				matrix, controls, qsvt_tools::GQSVTPostselection::None,
				qsvt_tools::GQSVTStrategy::DirectHermitian);
		REQUIRE(circuit_opt.has_value());
		REQUIRE(circuit_opt->generalized_layout().has_value());
		auto const& layout = circuit_opt->generalized_layout().value();
		CHECK(layout.strategy == qsvt_tools::GQSVTStrategy::DirectHermitian);
		CHECK(layout.total_qubits() == query_qubits(matrix) + 1);
		CHECK(layout.input.ancilla_state == std::vector<int>{0});
		CHECK(layout.input.query_qubits == std::vector<int>{1, 2, 3});
	}

	SECTION("Non-Hermitian explicit controls remain on the Hermitianised route") {
		Eigen::MatrixXcd const matrix =
				random_matrix<std::complex<double>>(4, 4);
		std::vector<Eigen::Matrix2cd> control_gates{
				qsvt_tools::gates::qubit_r_gate_matrix(0.2, 0.4, 0.1),
				qsvt_tools::gates::qubit_r_gate_matrix(0.5, 0.1, 0.0),
				qsvt_tools::gates::qubit_r_gate_matrix(0.3, 0.7, 0.0),
		};

		auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
				matrix, control_gates, qsvt_tools::GQSVTPostselection::Odd,
				qsvt_tools::GQSVTStrategy::Auto);
		REQUIRE(circuit_opt.has_value());
		REQUIRE(circuit_opt->generalized_layout().has_value());
		auto const& layout = circuit_opt->generalized_layout().value();
		CHECK(layout.strategy == qsvt_tools::GQSVTStrategy::Hermitianized);
		CHECK(layout.parity == qsvt_tools::GQSVTParity::Odd);
		REQUIRE(layout.output.has_value());
		CHECK(layout.output->ancilla_state == std::vector<int>{0, 0});
	}

	SECTION("Controlled generalized circuits shift layout metadata") {
		auto const matrix = random_hermitian_matrix(4);
		auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
				matrix, controls, qsvt_tools::GQSVTPostselection::Even,
				qsvt_tools::GQSVTStrategy::DirectHermitian);
		REQUIRE(circuit_opt.has_value());
		REQUIRE(circuit_opt->generalized_layout().has_value());

		auto controlled = circuit_opt->make_controlled();
		REQUIRE(controlled.generalized_layout().has_value());

		auto const& original_layout = circuit_opt->generalized_layout().value();
		auto const& controlled_layout = controlled.generalized_layout().value();
		REQUIRE(original_layout.output.has_value());
		REQUIRE(controlled_layout.output.has_value());
		CHECK(controlled_layout.input.ancilla_qubits ==
		      std::vector<int>{original_layout.input.ancilla_qubits[0] + 1});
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
			matrix, controls, qsvt_tools::GQSVTPostselection::Odd,
			qsvt_tools::GQSVTStrategy::Hermitianized);
	REQUIRE(circuit_opt.has_value());
	Qureg qureg = createQureg(require_generalized_layout(*circuit_opt).total_qubits());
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
			matrix, controls, qsvt_tools::GQSVTPostselection::Odd,
			qsvt_tools::GQSVTStrategy::Auto);
	REQUIRE(circuit_opt.has_value());
	auto const& layout = require_generalized_layout(*circuit_opt);

	for (int basis_col = 0; basis_col < 2; ++basis_col) {
		Qureg qureg = createQureg(layout.total_qubits());
		Eigen::VectorXcd input = Eigen::VectorXcd::Zero(layout.input.isometry.cols());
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
			matrix, controls, qsvt_tools::GQSVTPostselection::Odd,
			qsvt_tools::GQSVTStrategy::Auto);
	REQUIRE(circuit_opt.has_value());
	auto const& layout = require_generalized_layout(*circuit_opt);

	Eigen::Vector2cd const input_small{
			complex_t{0.6, 0.2}, complex_t{-0.3, 0.7}};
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

	SECTION("Renormalised postselected output matches normalised inverse action") {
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

TEST_CASE("Catalog inverse controls remain portable across matrices that share a family",
          "[integration][qsvt][inverse][portability]") {
	auto [fit_matrix_dynamic, controls, _] = inverse_poly_test_inputs();
	Eigen::Matrix2cd const fit_matrix = fit_matrix_dynamic;
	Eigen::Matrix2cd shifted_matrix = Eigen::Matrix2cd::Zero();
	shifted_matrix(0, 0) = 2.0;
	shifted_matrix(1, 1) = 2.7;

	Eigen::Vector2cd const input_small{
			complex_t{0.6, 0.2}, complex_t{-0.3, 0.7}};
	Eigen::Vector2cd const input_state = input_small / input_small.norm();

	double const fit_error =
			inverse_action_error_with_fixed_controls(fit_matrix, controls, input_state);
	double const shifted_error = inverse_action_error_with_fixed_controls(
			shifted_matrix, controls, input_state);

	REQUIRE(std::isfinite(fit_error));
	REQUIRE(std::isfinite(shifted_error));
	REQUIRE(fit_error < 1e-3);
	REQUIRE(shifted_error < 1e-3);
}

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

TEST_CASE("Generalized public apply_gqsvt reproduces simple monomials on scalar matrices under full Hermitian extraction",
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
					make_scalar_matrix(x), controls_res->gates,
					qsvt_tools::GQSVTPostselection::None,
					qsvt_tools::GQSVTStrategy::DirectHermitian, 1e-12,
					[x](Eigen::MatrixXcd const&) {
						return std::optional{make_scalar_block_encoding(x)};
					});
			REQUIRE(circuit_opt.has_value());
			auto const& layout = require_generalized_layout(*circuit_opt);
			Qureg qureg = createQureg(layout.total_qubits());
			set_qureg_state(
					qureg, embed_generalized_input(*circuit_opt, Eigen::VectorXcd::Ones(1)));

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

TEST_CASE("Generalized public builder accepts projected-unitary encodings",
          "[integration][qsvt][generalized][scalar][circuit-encoding]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	qsp_tools::polynomial::Monomial<Scalar> poly(
			Eigen::VectorX<Scalar>::Zero(2));
	poly.coeffs_dense()(1) = Scalar{0.5, 0.0};
	auto controls_res = solver.find_gqsp_control_gates(poly);
	REQUIRE(controls_res.has_value());

	double constexpr x = -0.6;
	auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
			make_scalar_projected_encoding(x), controls_res->gates,
			qsvt_tools::GQSVTPostselection::None,
			qsvt_tools::GQSVTStrategy::DirectHermitian);
	REQUIRE(circuit_opt.has_value());

	auto const& layout = require_generalized_layout(*circuit_opt);
	Qureg qureg = createQureg(layout.total_qubits());
	set_qureg_state(
			qureg, embed_generalized_input(*circuit_opt, Eigen::VectorXcd::Ones(1)));

	REQUIRE(qsvt_tools::apply_gqsvt(
			qureg, *circuit_opt, qsvt_tools::GQSVTPostselection::None, false));

	auto const output = extract_generalized_output(
			*circuit_opt, qureg, qsvt_tools::GQSVTPostselection::None);
	CHECK(std::abs(output(0) - std::complex<double>{0.5 * x, 0.0}) < 1e-6);

	destroyQureg(qureg);
}

TEST_CASE("Typed GQSVT controls validate route contracts",
          "[unit][qsvt][generalized][controls]") {
	auto const gates = generate_test_controls(3);
	auto const direct = qsvt_tools::GQSVTControls::direct(gates);
	auto const odd = qsvt_tools::GQSVTControls::multiplication_odd(gates);
	auto const even = qsvt_tools::GQSVTControls::multiplication_even(gates);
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
		auto const& layout = require_generalized_layout(*circuit);
		CHECK(layout.strategy == qsvt_tools::GQSVTStrategy::Multiplication);
		CHECK(layout.parity == qsvt_tools::GQSVTParity::Even);
	}

	SECTION("empty typed controls are rejected before route construction") {
		auto circuit = qsvt_tools::create_gqsvt_circuit(
				encoding, qsvt_tools::GQSVTControls::direct({}),
				qsvt_tools::GQSVTPostselection::None,
				qsvt_tools::GQSVTStrategy::DirectHermitian);
		CHECK_FALSE(circuit.has_value());
	}

	SECTION("legacy raw controls remain source-compatible") {
		auto circuit = qsvt_tools::create_gqsvt_circuit(
				encoding, gates, qsvt_tools::GQSVTPostselection::Odd,
				qsvt_tools::GQSVTStrategy::Multiplication);
		REQUIRE(circuit.has_value());
		auto const& layout = require_generalized_layout(*circuit);
		CHECK(layout.strategy == qsvt_tools::GQSVTStrategy::Multiplication);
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
				encoding, qsvt_tools::GQSVTControls::direct(controls_res->gates),
				qsvt_tools::GQSVTPostselection::None,
				qsvt_tools::GQSVTStrategy::DirectHermitian);
		REQUIRE(circuit_opt.has_value());

		auto const& layout = require_generalized_layout(*circuit_opt);
		Qureg qureg = createQureg(layout.total_qubits());
		set_qureg_state(
				qureg, embed_generalized_input(*circuit_opt, Eigen::VectorXcd::Ones(1)));

		REQUIRE(qsvt_tools::apply_gqsvt(
				qureg, *circuit_opt, qsvt_tools::GQSVTPostselection::None, false));

		auto const output = extract_generalized_output(
				*circuit_opt, qureg, qsvt_tools::GQSVTPostselection::None);
		CHECK(std::abs(output(0) - std::complex<double>{0.5 * x, 0.0}) < 1e-6);
		destroyQureg(qureg);
	}

	SECTION("multiplication controls apply q(x^2) then append x") {
		auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
				encoding,
				qsvt_tools::GQSVTControls::multiplication_odd(controls_res->gates),
				qsvt_tools::GQSVTPostselection::Odd,
				qsvt_tools::GQSVTStrategy::Multiplication);
		REQUIRE(circuit_opt.has_value());

		auto const& layout = require_generalized_layout(*circuit_opt);
		Qureg qureg = createQureg(layout.total_qubits());
		set_qureg_state(
				qureg, embed_generalized_input(*circuit_opt, Eigen::VectorXcd::Ones(1)));

		REQUIRE(qsvt_tools::apply_gqsvt(
				qureg, *circuit_opt, qsvt_tools::GQSVTPostselection::Odd, false));

		auto const output = extract_generalized_output(
				*circuit_opt, qureg, qsvt_tools::GQSVTPostselection::Odd);
		CHECK(std::abs(output(0) - std::complex<double>{0.5 * x * x * x, 0.0}) <
		      1e-6);
		destroyQureg(qureg);
	}
}

TEST_CASE("Generalized multiplication route composes projected-unitary encodings",
          "[integration][qsvt][generalized][scalar][multiplication][circuit-encoding]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	qsp_tools::polynomial::Monomial<Scalar> poly(
			Eigen::VectorX<Scalar>::Zero(2));
	poly.coeffs_dense()(1) = Scalar{0.5, 0.0};
	auto controls_res = solver.find_gqsp_control_gates(poly);
	REQUIRE(controls_res.has_value());

	double constexpr x = 0.7;
	auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
			make_scalar_projected_encoding(x), controls_res->gates,
			qsvt_tools::GQSVTPostselection::Odd,
			qsvt_tools::GQSVTStrategy::Multiplication);
	REQUIRE(circuit_opt.has_value());

	auto const& layout = require_generalized_layout(*circuit_opt);
	Qureg qureg = createQureg(layout.total_qubits());
	set_qureg_state(
			qureg, embed_generalized_input(*circuit_opt, Eigen::VectorXcd::Ones(1)));

	REQUIRE(qsvt_tools::apply_gqsvt(
			qureg, *circuit_opt, qsvt_tools::GQSVTPostselection::Odd, false));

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
		SKIP("Generalized oracle fixtures are not committed yet. Regenerate with "
		     "`test/data/gen_qsp_oracles.py`.");
	}

	for (auto const& oracle : fixture->cases) {
		check_gqsp_case(solver, oracle);
	}
}

TEST_CASE("Classic and generalized solve-layout QSVT reproduce 0.5x on full-rank square matrices",
          "[integration][qsvt][square][linear][solve]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	qsp_tools::polynomial::Monomial<Scalar> poly(
			Eigen::VectorX<Scalar>::Zero(2));
	poly.coeffs_dense()(1) = Scalar{0.5, 0.0};

	auto const angles_res = solver.find_qsp_angles(poly);
	auto const controls_res = solver.find_gqsp_control_gates(poly);
	REQUIRE(angles_res.has_value());
	REQUIRE(controls_res.has_value());

	auto rng = test::support::make_rng(20260410U);
	std::array<Eigen::MatrixXcd, 2> const matrices{
			random_bounded_matrix(3, 3, rng, 2.0),
			random_bounded_matrix(4, 4, rng, 2.0),
	};

	for (auto const& matrix : matrices) {
		auto input_rng = test::support::make_rng(static_cast<std::uint32_t>(
				matrix.rows() * 113 + matrix.cols() * 181));
		Eigen::VectorXcd const rhs = test::support::normalize(
				test::support::random_complex_vector(matrix.rows(), input_rng));
		Eigen::MatrixXcd const solve_matrix = matrix.adjoint();
		Eigen::VectorXcd const expected = 0.5 * solve_matrix * rhs;
		Eigen::Index const rhs_dim = padded_dim(matrix.rows());
		Eigen::Index const solution_dim = padded_dim(matrix.cols());

		SECTION("generalized") {
			Eigen::VectorXcd padded = Eigen::VectorXcd::Zero(rhs_dim);
			padded.head(rhs.size()) = rhs;
			auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
					solve_matrix, controls_res->gates,
					qsvt_tools::GQSVTPostselection::Odd,
					qsvt_tools::GQSVTStrategy::Auto);
			REQUIRE(circuit_opt.has_value());
			auto const& layout = require_generalized_layout(*circuit_opt);
			Qureg qureg = createQureg(layout.total_qubits());
			set_qureg_state(qureg, embed_generalized_input(*circuit_opt, padded));

			REQUIRE(qsvt_tools::apply_gqsvt(
					qureg, *circuit_opt, qsvt_tools::GQSVTPostselection::Odd, false));

			Eigen::VectorXcd actual = extract_generalized_output(
					*circuit_opt, qureg, qsvt_tools::GQSVTPostselection::Odd)
					                        .head(solution_dim)
					                        .head(matrix.cols());
			actual = align_global_phase(actual, expected);

			INFO("shape=" << matrix.rows() << "x" << matrix.cols());
			INFO("method=generalized");
			INFO("relative_error=" << (actual - expected).norm() / expected.norm());
			CHECK((actual - expected).norm() / expected.norm() < 5e-5);

			destroyQureg(qureg);
		}

		SECTION("classic") {
			int const total_qubits = query_qubits(solve_matrix) + 1;
			Qureg qureg = createQureg(total_qubits);

			Eigen::VectorXcd padded = Eigen::VectorXcd::Zero(rhs_dim);
			padded.head(rhs.size()) = rhs;
			set_classic_top_block_input(qureg, padded);

			REQUIRE(qsvt_tools::apply_qsvt(
					qureg, solve_matrix, angles_res->angles, 0.0,
					qsvt_tools::GQSVTPostselection::None));

			Eigen::VectorXcd actual =
					extract_classic_output_block(
							qureg, static_cast<int>(solution_dim),
							angles_res->angles.size())
							.head(matrix.cols());
			actual = align_global_phase(actual, expected);

			INFO("shape=" << matrix.rows() << "x" << matrix.cols());
			INFO("method=classic");
			INFO("relative_error=" << (actual - expected).norm() / expected.norm());
			CHECK((actual - expected).norm() / expected.norm() < 5e-5);

			destroyQureg(qureg);
		}
	}
}

TEST_CASE("Default inverse matches scaled inverse action on reported diagonal matrices",
          "[integration][qsvt][inverse][default][regression]") {
	std::array<Eigen::Vector4d, 2> const spectra{
			Eigen::Vector4d{-1.0, -0.7, 0.5, 0.9},
			Eigen::Vector4d{2.0, 2.5, 2.8, 3.0},
	};
	Eigen::Vector4cd input;
	input << complex_t{0.61, -0.12}, complex_t{-0.22, 0.49},
	        complex_t{0.18, 0.31}, complex_t{-0.41, 0.14};
	input.normalize();

	for (auto const& spectrum : spectra) {
		Eigen::Matrix4cd const matrix = spectrum.asDiagonal();
		Eigen::Matrix4cd const expected_operator =
				default_inverse_direct_operator(matrix);
		Eigen::Vector4cd const expected_state = expected_operator * input;

		for (auto method : {InverseMethod::Generalized, InverseMethod::Classic}) {
			Eigen::MatrixXcd actual_operator =
					reconstruct_default_inverse_operator(matrix, method);
			actual_operator = align_global_phase(actual_operator, expected_operator);
			double const relative_operator_error =
					(actual_operator - expected_operator).norm() /
					expected_operator.norm();

			Eigen::VectorXcd actual_state = apply_default_inverse(matrix, input, method);
			actual_state = align_global_phase(actual_state, expected_state);
			double const relative_state_error =
					(actual_state - expected_state).norm() / expected_state.norm();

			Eigen::VectorXcd const normalized_expected = expected_state.normalized();
			Eigen::VectorXcd normalized_actual =
					align_global_phase(actual_state.normalized(), normalized_expected);

			INFO("spectrum=" << spectrum.transpose());
			INFO("method=" << (method == InverseMethod::Generalized ? "generalized"
			                                                          : "classic"));
			INFO("relative_operator_error=" << relative_operator_error);
			INFO("relative_state_error=" << relative_state_error);

			REQUIRE(relative_operator_error < kDefaultInverseActionTol);
			REQUIRE(relative_state_error < kDefaultInverseActionTol);
			REQUIRE((normalized_actual - normalized_expected).norm() <
			        kDefaultInverseActionTol);
		}
	}
}

TEST_CASE("Default inverse tracks scaled inverse action on seeded Hermitian systems",
          "[integration][qsvt][inverse][default][property]") {
	auto rng = test::support::make_rng(20260409U);

	for (int trial = 0; trial < 3; ++trial) {
		Eigen::MatrixXcd const matrix = random_bounded_hermitian(4, rng, 2.0);
		Eigen::VectorXcd const input =
				test::support::normalize(test::support::random_complex_vector(4, rng));
		Eigen::MatrixXcd const expected_operator =
				default_inverse_direct_operator(matrix);
		Eigen::VectorXcd const expected_state = expected_operator * input;

		for (auto method : {InverseMethod::Generalized, InverseMethod::Classic}) {
			Eigen::VectorXcd actual_state = apply_default_inverse(matrix, input, method);
			actual_state = align_global_phase(actual_state, expected_state);
			double const relative_state_error =
					(actual_state - expected_state).norm() / expected_state.norm();

			Eigen::VectorXcd const normalized_expected = expected_state.normalized();
			Eigen::VectorXcd normalized_actual =
					align_global_phase(actual_state.normalized(), normalized_expected);

			INFO("trial=" << trial);
			INFO("method=" << (method == InverseMethod::Generalized ? "generalized"
			                                                          : "classic"));
			INFO("relative_state_error=" << relative_state_error);

			REQUIRE(relative_state_error < 5e-2);
			REQUIRE((normalized_actual - normalized_expected).norm() < 5e-2);
		}
	}
}

TEST_CASE("Default inverse matches scaled inverse action on full-rank general square matrices",
          "[integration][qsvt][inverse][default][general-square]") {
	std::array<Eigen::MatrixXcd, 3> const matrices{
			(Eigen::Matrix2cd{} << complex_t{0.82, 0.11}, complex_t{0.18, -0.07},
			 complex_t{-0.14, 0.05}, complex_t{0.63, 0.09})
					.finished(),
			(Eigen::Matrix<complex_t, 3, 3>{}
					 << complex_t{0.80, 0.02}, complex_t{0.10, -0.03},
					    complex_t{-0.18, 0.06}, complex_t{0.12, -0.04},
					    complex_t{0.67, 0.01}, complex_t{0.36, -0.02},
					    complex_t{0.44, -0.01}, complex_t{-0.15, 0.05},
					    complex_t{0.72, 0.04})
					.finished(),
			(Eigen::Matrix<complex_t, 4, 4>{}
					 << complex_t{0.85, 0.04}, complex_t{-0.25, 0.03},
					    complex_t{0.10, -0.02}, complex_t{0.00, 0.05},
					    complex_t{0.05, -0.01}, complex_t{0.62, 0.02},
					    complex_t{-0.18, 0.07}, complex_t{0.35, -0.04},
					    complex_t{-0.11, 0.03}, complex_t{0.09, -0.06},
					    complex_t{0.74, 0.02}, complex_t{0.21, 0.01},
					    complex_t{0.08, 0.02}, complex_t{-0.17, 0.03},
					    complex_t{0.12, -0.04}, complex_t{0.68, -0.01})
					.finished(),
	};

	for (auto const& matrix : matrices) {
		Eigen::MatrixXcd const expected_operator =
				default_inverse_solve_operator_expected(matrix);
		auto input_rng = test::support::make_rng(static_cast<std::uint32_t>(
				matrix.rows() * 97 + matrix.cols() * 131));
		Eigen::VectorXcd const input = test::support::normalize(
				test::support::random_complex_vector(matrix.rows(), input_rng));
		Eigen::VectorXcd const expected_state = expected_operator * input;

		for (auto method : {InverseMethod::Generalized, InverseMethod::Classic}) {
			Eigen::MatrixXcd actual_operator =
					reconstruct_default_inverse_solve_operator(matrix, method);
			actual_operator = align_global_phase(actual_operator, expected_operator);
			double const relative_operator_error =
					(actual_operator - expected_operator).norm() /
					expected_operator.norm();

			Eigen::VectorXcd actual_state =
					apply_default_inverse_solve_style(matrix, input, method);
			actual_state = align_global_phase(actual_state, expected_state);
			double const relative_state_error =
					(actual_state - expected_state).norm() / expected_state.norm();

			Eigen::VectorXcd const normalized_expected = expected_state.normalized();
			Eigen::VectorXcd normalized_actual =
					align_global_phase(actual_state.normalized(), normalized_expected);

			INFO("shape=" << matrix.rows() << "x" << matrix.cols());
			INFO("method=" << (method == InverseMethod::Generalized ? "generalized"
			                                                          : "classic"));
			INFO("relative_operator_error=" << relative_operator_error);
			INFO("relative_state_error=" << relative_state_error);

			REQUIRE(relative_operator_error < 5e-2);
			REQUIRE(relative_state_error < 5e-2);
			REQUIRE((normalized_actual - normalized_expected).norm() < 5e-2);
		}
	}
}

TEST_CASE("Default inverse tracks scaled inverse action on seeded general square systems",
          "[integration][qsvt][inverse][default][property][general-square]") {
	auto rng = test::support::make_rng(20260410U);
	std::array<Eigen::Index, 3> const sizes{3, 4, 5};

	for (int trial = 0; trial < 2; ++trial) {
		for (auto const size : sizes) {
			Eigen::MatrixXcd const matrix = random_bounded_matrix(size, size, rng, 2.0);
			Eigen::VectorXcd const input =
					test::support::normalize(
							test::support::random_complex_vector(size, rng));
			Eigen::MatrixXcd const expected_operator =
					default_inverse_solve_operator_expected(matrix);
			Eigen::VectorXcd const expected_state = expected_operator * input;

			for (auto method : {InverseMethod::Generalized, InverseMethod::Classic}) {
				Eigen::VectorXcd actual_state =
						apply_default_inverse_solve_style(matrix, input, method);
				actual_state = align_global_phase(actual_state, expected_state);
				double const relative_state_error =
						(actual_state - expected_state).norm() / expected_state.norm();

				Eigen::VectorXcd const normalized_expected =
						expected_state.normalized();
				Eigen::VectorXcd normalized_actual = align_global_phase(
						actual_state.normalized(), normalized_expected);

				INFO("trial=" << trial);
				INFO("shape=" << size << "x" << size);
				INFO("method=" << (method == InverseMethod::Generalized
					                          ? "generalized"
					                          : "classic"));
				INFO("relative_state_error=" << relative_state_error);

				REQUIRE(relative_state_error < 7e-2);
				REQUIRE((normalized_actual - normalized_expected).norm() < 7e-2);
			}
		}
	}
}

TEST_CASE("GQSVT block-encoding factory override",
          "[unit][qsvt][circuit][factory]") {
	constexpr int matrix_size = 4;
	constexpr int num_angles = 3;

	auto matrix = random_hermitian_matrix(matrix_size);
	auto controls = generate_test_controls(num_angles);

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
				matrix, controls, 1e-12, mock_factory);
		REQUIRE(factory_called);
		REQUIRE(circuit_opt);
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
				qureg, matrix, controls, qsvt_tools::GQSVTPostselection::None, true,
				1e-12, mock_factory);

		REQUIRE(success);
		REQUIRE(factory_called);
		destroyQureg(qureg);
	}
}

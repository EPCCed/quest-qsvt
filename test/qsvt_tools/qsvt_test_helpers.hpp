//
// Created by erich on 3/7/25.
//

#include "../../src/io/json_reader/include/pennylane_inverse_catalog.hpp"
#include "config/eigen.hpp"
#include "encoding/projected_unitary_encoding.hpp"
#include "qsp_oracles.hpp"
#include "qsp_solver.hpp"
#include "qsvt.hpp"
#include "standard_qsvt.hpp"
#include "test_helpers.hpp"

#include <quest.h>
#include <array>
#include <bit>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>
#include <cmath>
#include <complex>
#include <cstdint>
#include <limits>
#include <numbers>
#include <random>
#include <span>
#include <stdexcept>
#include <vector>
#include "utilities.hpp"

namespace {
using complex_t = std::complex<double>;
constexpr double kInverseTol = 2e-4;
constexpr double kDefaultInverseActionTol = 3e-2;

template <typename Scalar>
[[maybe_unused]] auto random_matrix(int rows, int cols)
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

[[maybe_unused]] auto random_hermitian_matrix(int size) -> Eigen::MatrixXcd {
	static auto gen = test::support::make_rng(1337U);
	return test::support::random_hermitian_matrix(size, gen);
}

[[maybe_unused]] auto generate_test_controls(int num_angles)
		-> std::vector<Eigen::Matrix2cd> {
	static auto gen = test::support::make_rng(7U);
	auto const angle_pairs = test::support::random_angle_pairs(
			static_cast<std::size_t>(num_angles), gen);
	auto psi = std::vector<double>{};
	auto phi = std::vector<double>{};
	psi.reserve(angle_pairs.size());
	phi.reserve(angle_pairs.size());
	for (auto const& [theta, pair_phi] : angle_pairs) {
		psi.push_back(theta);
		phi.push_back(pair_phi);
	}
	auto controls =
			qsp_tools::solvers::make_gqsp_control_sequence<double>(psi, phi);
	if (!controls) {
		throw std::runtime_error("failed to construct test Ni controls");
	}
	return std::move(controls->gates);
}

[[maybe_unused]] auto admit_direct_controls(std::vector<Eigen::Matrix2cd> gates)
		-> qsvt_tools::GQSVTControls {
	auto admitted = qsvt_tools::GQSVTControls::direct(
			qsp_tools::solvers::GQSPControlSequence<double>{std::move(gates)});
	REQUIRE(admitted.has_value());
	return std::move(*admitted);
}

[[maybe_unused]] auto admit_reduced_odd_controls(
		std::vector<Eigen::Matrix2cd> gates) -> qsvt_tools::GQSVTControls {
	auto admitted = qsvt_tools::GQSVTControls::reduced_odd(
			qsp_tools::solvers::GQSPControlSequence<double>{std::move(gates)});
	REQUIRE(admitted.has_value());
	return std::move(*admitted);
}

[[maybe_unused]] auto admit_reduced_even_controls(
		std::vector<Eigen::Matrix2cd> gates) -> qsvt_tools::GQSVTControls {
	auto admitted = qsvt_tools::GQSVTControls::reduced_even(
			qsp_tools::solvers::GQSPControlSequence<double>{std::move(gates)});
	REQUIRE(admitted.has_value());
	return std::move(*admitted);
}

[[maybe_unused]] auto query_qubits(Eigen::MatrixXcd const& matrix) -> int {
	auto const encoding =
			qsvt_tools::block_encoding::create_block_encoding(matrix);
	if (!encoding) {
		throw std::runtime_error("failed to build block encoding for test matrix");
	}
	return static_cast<int>(
			std::countr_zero(static_cast<std::uint64_t>(encoding->U.rows())));
}

[[maybe_unused]] auto require_gqsvt_layout(
		qsvt_tools::circuit::Circuit const& circuit)
		-> qsvt_tools::circuit::GQSVTLayout const& {
	if (!circuit.gqsvt_layout().has_value()) {
		throw std::runtime_error("generalized circuit is missing layout metadata");
	}
	return circuit.gqsvt_layout().value();
}

[[maybe_unused]] void set_qureg_state(Qureg& qureg,
                                      Eigen::VectorXcd const& state) {
	std::vector<qcomp> amps(static_cast<std::size_t>(qureg.numAmps),
	                        qcomp{0.0, 0.0});
	for (Eigen::Index i = 0; i < state.size(); ++i) {
		amps[static_cast<std::size_t>(i)] = state(i);
	}
	setQuregAmps(qureg, 0, amps);
}

[[maybe_unused]] auto qureg_state(Qureg qureg) -> Eigen::VectorXcd {
	auto amps = getQuregAmps(qureg, 0, qureg.numAmps);
	Eigen::VectorXcd state(qureg.numAmps);
	for (Eigen::Index i = 0; i < state.size(); ++i) {
		state(i) = amps[static_cast<std::size_t>(i)];
	}
	return state;
}

[[maybe_unused]] auto embed_generalized_input(
		qsvt_tools::circuit::Circuit const& circuit,
		Eigen::VectorXcd const& logical_state) -> Eigen::VectorXcd {
	auto const& layout = require_gqsvt_layout(circuit);
	auto embedded = qsvt_tools::circuit::embed_logical_state(
			layout.input, logical_state, layout.total_qubits());
	if (!embedded) {
		throw std::runtime_error("failed to embed generalized logical input");
	}
	return *embedded;
}

[[maybe_unused]] auto extract_generalized_output(
		qsvt_tools::circuit::Circuit const& circuit,
		Qureg qureg,
		qsvt_tools::GQSVTPostselection postselection) -> Eigen::VectorXcd {
	auto const& layout = require_gqsvt_layout(circuit);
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

[[maybe_unused]] void set_classic_top_block_input(
		Qureg& qureg,
		Eigen::VectorXcd const& data_state) {
	std::vector<qcomp> amps(static_cast<std::size_t>(qureg.numAmps),
	                        qcomp{0.0, 0.0});
	for (int i = 0; i < data_state.size(); ++i) {
		amps[static_cast<std::size_t>(i) << 1U] = data_state(i);
	}
	setQuregAmps(qureg, 0, amps);
}

[[maybe_unused]] auto extract_classic_output_block(Qureg qureg,
                                                   int dim,
                                                   std::size_t phase_count)
		-> Eigen::VectorXcd {
	(void)phase_count;
	auto amps = getQuregAmps(qureg, 0, qureg.numAmps);
	Eigen::VectorXcd result(dim);
	for (int i = 0; i < dim; ++i) {
		result(i) = amps[static_cast<std::size_t>(i) << 1U];
	}
	return result;
}

[[maybe_unused]] auto make_scalar_matrix(double x) -> Eigen::MatrixXcd {
	Eigen::MatrixXcd matrix(1, 1);
	matrix(0, 0) = x;
	return matrix;
}

template <typename Scalar>
[[maybe_unused]] auto monomial_poly(std::vector<double> const& coeffs)
		-> qsp_tools::polynomial::Monomial<Scalar> {
	qsp_tools::polynomial::Monomial<Scalar> poly(
			Eigen::VectorX<Scalar>::Zero(static_cast<Eigen::Index>(coeffs.size())));
	for (std::size_t idx = 0; idx < coeffs.size(); ++idx) {
		poly.coeffs_dense()(static_cast<Eigen::Index>(idx)) =
				Scalar{coeffs[idx], 0.0};
	}
	return poly;
}

[[maybe_unused]] auto make_scalar_block_encoding(double x)
		-> qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd>;

[[maybe_unused]] auto check_gqsp_case(
		qsp_tools::solvers::NLFTSolver<std::complex<double>> const& solver,
		test::oracles::GeneralizedCase const& oracle) -> void {
	auto const poly =
			monomial_poly<std::complex<double>>(oracle.monomial_coefficients);
	auto const controls = solver.find_gqsp_control_gates(poly);
	REQUIRE(controls.has_value());

	double const tol = oracle.min_abs_x > 0.0 ? 2e-5 : 1e-6;
	for (auto const& sample : oracle.samples) {
		auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
				make_scalar_matrix(sample.x), admit_direct_controls(controls->gates),
				qsvt_tools::GQSVTPostselection::None,
				qsvt_tools::GQSVTStrategy::DirectHermitian, 1e-12,
				[sample](Eigen::MatrixXcd const&) {
					return std::optional{make_scalar_block_encoding(sample.x)};
				});
		REQUIRE(circuit_opt.has_value());
		auto const& layout = require_gqsvt_layout(*circuit_opt);
		Qureg qureg = createQureg(layout.total_qubits());
		set_qureg_state(qureg, embed_generalized_input(*circuit_opt,
		                                               Eigen::VectorXcd::Ones(1)));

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

[[maybe_unused]] auto make_scalar_block_encoding(double x)
		-> qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd> {
	double const s = std::sqrt(std::max(0.0, 1.0 - x * x));

	qsvt_tools::block_encoding::BlockEncoding<Eigen::MatrixXcd> encoding;
	encoding.U = (Eigen::Matrix2cd{} << x, s, s, -x).finished();
	encoding.PiL =
			(Eigen::Matrix<std::complex<double>, 2, 1>{} << 1.0, 0.0).finished();
	encoding.PiR = encoding.PiL;
	encoding.alpha = 1.0;
	return encoding;
}

[[maybe_unused]] auto make_scalar_projected_encoding(double x)
		-> qsvt_tools::encoding::ProjectedUnitaryEncodingCircuit {
	auto projected =
			qsvt_tools::encoding::from_block_encoding(make_scalar_block_encoding(x));
	if (!projected) {
		throw std::runtime_error("failed to create scalar circuit encoding");
	}
	return *projected;
}

[[maybe_unused]] auto scalar_projector_phase_unitary(double phase)
		-> Eigen::Matrix2cd {
	std::complex<double> const plus = std::exp(std::complex<double>{0.0, phase});
	std::complex<double> const minus =
			std::exp(std::complex<double>{0.0, -phase});
	return (Eigen::Matrix2cd{} << plus, 0.0, 0.0, minus).finished();
}

[[maybe_unused]] auto wx_to_reflection_phases_for_test(
		std::span<double const> phases) -> std::vector<double> {
	std::vector<double> shifted(phases.begin(), phases.end());
	if (shifted.empty()) {
		return shifted;
	}

	shifted.front() -= std::numbers::pi / 4.0;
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

[[maybe_unused]] auto eval_bare_reflection_qsvt_scalar(
		std::span<double const> phases,
		double x) -> Eigen::Matrix2cd {
	auto const encoding = make_scalar_block_encoding(x);
	auto const reflection_phases = wx_to_reflection_phases_for_test(phases);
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

[[maybe_unused]] auto extract_signal_projections(Qureg qureg)
		-> SignalProjection {
	auto amps = getQuregAmps(qureg, 0, qureg.numAmps);
	double const inv_sqrt2 = 1.0 / std::sqrt(2.0);
	return SignalProjection{
			.top_plus = (amps[0] + amps[1]) * inv_sqrt2,
			.top_minus = (amps[0] - amps[1]) * inv_sqrt2,
			.bottom_plus = (amps[2] + amps[3]) * inv_sqrt2,
			.bottom_minus = (amps[2] - amps[3]) * inv_sqrt2,
	};
}

[[maybe_unused]] auto align_global_phase(Eigen::VectorXcd actual,
                                         Eigen::VectorXcd const& expected)
		-> Eigen::VectorXcd {
	std::complex<double> const overlap = expected.dot(actual);
	double const magnitude = std::abs(overlap);
	if (magnitude > 1e-12) {
		actual *= std::conj(overlap / magnitude);
	}
	return actual;
}

[[maybe_unused]] auto align_global_phase(Eigen::MatrixXcd actual,
                                         Eigen::MatrixXcd const& expected)
		-> Eigen::MatrixXcd {
	std::complex<double> const overlap = (expected.adjoint() * actual).trace();
	double const magnitude = std::abs(overlap);
	if (magnitude > 1e-12) {
		actual *= std::conj(overlap / magnitude);
	}
	return actual;
}

enum class InverseMethod : std::uint8_t { Generalized, Classic };

using inverse_catalog = utils::reader::inverse::PennylaneInverseCatalog;

[[maybe_unused]] auto default_inverse_classic_angles(
		Eigen::MatrixXcd const& matrix)
		-> qsp_tools::solvers::WxSymmetricPhases<double>;

template <typename Scalar>
[[maybe_unused]] auto make_inverse_family_poly(
		inverse_catalog::Family const& family)
		-> qsp_tools::polynomial::Chebyshev<Scalar> {
	Eigen::Map<Eigen::VectorXd const> coeffs_real(
			family.chebyshev_coefficients.data(),
			static_cast<Eigen::Index>(family.chebyshev_coefficients.size()));
	return qsp_tools::polynomial::Chebyshev<Scalar>{
			coeffs_real.template cast<Scalar>(), 0};
}

[[maybe_unused]] auto inverse_family_value(
		inverse_catalog::Family const& family,
		double x) -> double {
	auto const poly = make_inverse_family_poly<std::complex<double>>(family);
	return std::real(poly.evaluate(x));
}

[[maybe_unused]] auto select_default_inverse_family(
		Eigen::MatrixXcd const& matrix) -> inverse_catalog::Family const& {
	Eigen::JacobiSVD<Eigen::MatrixXcd> svd(
			matrix, Eigen::ComputeThinU | Eigen::ComputeThinV);
	if (svd.singularValues().size() == 0 ||
	    !std::isfinite(svd.singularValues()(0)) ||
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
[[maybe_unused]] auto make_selected_inverse_poly(Eigen::MatrixXcd const& matrix)
		-> qsp_tools::polynomial::Chebyshev<Scalar> {
	auto const& family = select_default_inverse_family(matrix);
	return make_inverse_family_poly<Scalar>(family);
}

[[maybe_unused]] auto default_inverse_controls(Eigen::MatrixXcd const& matrix)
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

[[maybe_unused]] auto default_inverse_classic_angles(
		Eigen::MatrixXcd const& matrix)
		-> qsp_tools::solvers::WxSymmetricPhases<double> {
	using Scalar = std::complex<double>;
	using Solver = qsp_tools::solvers::NLFTSolver<Scalar>;

	Solver solver;
	auto res = solver.find_qsp_angles(make_selected_inverse_poly<Scalar>(matrix));
	if (!res) {
		throw std::runtime_error(
				"failed to synthesize classic default inverse phases");
	}
	return *res;
}

[[maybe_unused]] auto direct_inverse_family_operator(
		Eigen::MatrixXcd const& matrix,
		inverse_catalog::Family const& family) -> Eigen::MatrixXcd {
	Eigen::JacobiSVD<Eigen::MatrixXcd> svd(
			matrix, Eigen::ComputeFullU | Eigen::ComputeFullV);
	if (svd.singularValues().size() == 0 ||
	    !std::isfinite(svd.singularValues()(0)) ||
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

	return (svd.matrixU() * transformed.asDiagonal() * svd.matrixV().adjoint())
	    .eval();
}

[[maybe_unused]] auto solve_inverse_family_operator(
		Eigen::MatrixXcd const& matrix,
		inverse_catalog::Family const& family) -> Eigen::MatrixXcd {
	Eigen::JacobiSVD<Eigen::MatrixXcd> svd(
			matrix, Eigen::ComputeFullU | Eigen::ComputeFullV);
	if (svd.singularValues().size() == 0 ||
	    !std::isfinite(svd.singularValues()(0)) ||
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

	return (svd.matrixV() * transformed.asDiagonal() * svd.matrixU().adjoint())
	    .eval();
}

[[maybe_unused]] auto default_inverse_direct_operator(
		Eigen::MatrixXcd const& matrix) -> Eigen::MatrixXcd {
	return direct_inverse_family_operator(matrix,
	                                      select_default_inverse_family(matrix));
}

[[maybe_unused]] auto expected_default_solve(Eigen::MatrixXcd const& matrix)
		-> Eigen::MatrixXcd {
	return solve_inverse_family_operator(matrix,
	                                     select_default_inverse_family(matrix));
}

[[maybe_unused]] auto apply_default_inverse(Eigen::MatrixXcd const& matrix,
                                            Eigen::VectorXcd const& input_state,
                                            InverseMethod method)
		-> Eigen::VectorXcd {
	if (method == InverseMethod::Generalized) {
		auto const controls = default_inverse_controls(matrix);
		auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
				matrix, admit_direct_controls(controls),
				qsvt_tools::GQSVTPostselection::Odd, qsvt_tools::GQSVTStrategy::Auto);
		if (!circuit_opt) {
			throw std::runtime_error("failed to build generalized default inverse");
		}
		auto const& layout = require_gqsvt_layout(*circuit_opt);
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

	bool const success = qsvt_tools::apply_qsvt(
			qureg, matrix, angles, qsvt_tools::GQSVTPostselection::None);
	if (!success) {
		destroyQureg(qureg);
		throw std::runtime_error("failed to apply classic default inverse");
	}

	Eigen::VectorXcd const output = extract_classic_output_block(
			qureg, static_cast<int>(matrix.rows()), angles.values().size());
	destroyQureg(qureg);
	return output;
}

[[maybe_unused]] auto reconstruct_inverse_op(Eigen::MatrixXcd const& matrix,
                                             InverseMethod method)
		-> Eigen::MatrixXcd {
	Eigen::MatrixXcd reconstructed(matrix.rows(), matrix.cols());
	for (int col = 0; col < matrix.cols(); ++col) {
		reconstructed.col(col) = apply_default_inverse(
				matrix, Eigen::VectorXcd::Unit(matrix.cols(), col), method);
	}
	return reconstructed;
}

template <typename Engine>
[[maybe_unused]] auto random_unitary(Eigen::Index dim, Engine& rng)
		-> Eigen::MatrixXcd {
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
[[maybe_unused]] auto random_bounded_hermitian(Eigen::Index dim,
                                               Engine& rng,
                                               double kappa = 2.0)
		-> Eigen::MatrixXcd {
	Eigen::VectorXd diag(dim);
	for (Eigen::Index idx = 0; idx < dim; ++idx) {
		double const magnitude = test::support::uniform_real(rng, 1.0 / kappa, 1.0);
		double const sign =
				test::support::uniform_real(rng, 0.0, 1.0) < 0.5 ? -1.0 : 1.0;
		diag(idx) = sign * magnitude;
	}
	diag(0) = 1.0;

	Eigen::MatrixXcd const unitary = random_unitary(dim, rng);
	Eigen::MatrixXcd const diagonal =
			diag.cast<std::complex<double>>().asDiagonal().toDenseMatrix();
	return unitary * diagonal * unitary.adjoint();
}

[[maybe_unused]] auto padded_dim(Eigen::Index dim) -> Eigen::Index {
	return static_cast<Eigen::Index>(std::bit_ceil(
			static_cast<std::uint64_t>(std::max<Eigen::Index>(1, dim))));
}

[[maybe_unused]] auto apply_default_inverse_solve_style(
		Eigen::MatrixXcd const& matrix,
		Eigen::VectorXcd const& rhs,
		InverseMethod method) -> Eigen::VectorXcd {
	auto const& family = select_default_inverse_family(matrix);
	Eigen::JacobiSVD<Eigen::MatrixXcd> svd(
			matrix, Eigen::ComputeThinU | Eigen::ComputeThinV);
	if (svd.singularValues().size() == 0 ||
	    !std::isfinite(svd.singularValues()(0)) ||
	    svd.singularValues()(0) <= 1e-15) {
		throw std::runtime_error(
				"failed to compute solve-style inverse physical scale");
	}
	double const physical_scale =
			svd.singularValues()(0) * family.reciprocal_scale;

	Eigen::MatrixXcd const solve_matrix = matrix.adjoint();
	Eigen::Index const rhs_dim = padded_dim(matrix.rows());
	Eigen::Index const solution_dim = padded_dim(matrix.cols());

	Eigen::VectorXcd rhs_padded = Eigen::VectorXcd::Zero(rhs_dim);
	rhs_padded.head(rhs.size()) = rhs;

	if (method == InverseMethod::Generalized) {
		auto const controls = default_inverse_controls(matrix);
		auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
				solve_matrix, admit_direct_controls(controls),
				qsvt_tools::GQSVTPostselection::Odd, qsvt_tools::GQSVTStrategy::Auto);
		if (!circuit_opt) {
			throw std::runtime_error(
					"failed to build generalized default inverse solve circuit");
		}
		auto const& layout = require_gqsvt_layout(*circuit_opt);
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

	bool const success = qsvt_tools::apply_qsvt(
			qureg, solve_matrix, angles, qsvt_tools::GQSVTPostselection::None);
	if (!success) {
		destroyQureg(qureg);
		throw std::runtime_error(
				"failed to apply classic default inverse in solve layout");
	}

	Eigen::VectorXcd const output = extract_classic_output_block(
			qureg, static_cast<int>(solution_dim), angles.values().size());
	destroyQureg(qureg);
	return output.head(matrix.cols()) / physical_scale;
}

[[maybe_unused]] auto reconstruct_solve_op(Eigen::MatrixXcd const& matrix,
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
[[maybe_unused]] auto random_bounded_matrix(Eigen::Index rows,
                                            Eigen::Index cols,
                                            Engine& rng,
                                            double kappa = 2.0)
		-> Eigen::MatrixXcd {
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

[[maybe_unused]] auto inverse_action_error(
		Eigen::Matrix2cd const& matrix,
		std::vector<Eigen::Matrix2cd> const& controls,
		Eigen::Vector2cd const& input_state) -> double {
	auto circuit_opt = qsvt_tools::create_gqsvt_circuit(
			matrix, admit_direct_controls(controls),
			qsvt_tools::GQSVTPostselection::Odd, qsvt_tools::GQSVTStrategy::Auto);
	if (!circuit_opt) {
		return std::numeric_limits<double>::infinity();
	}
	auto const& layout = require_gqsvt_layout(*circuit_opt);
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

	Eigen::VectorXcd const output = extract_generalized_output(
			*circuit_opt, qureg, qsvt_tools::GQSVTPostselection::Odd);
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

[[maybe_unused]] auto inverse_poly_test_inputs() -> std::
		tuple<Eigen::MatrixXcd, std::vector<Eigen::Matrix2cd>, Eigen::Matrix2cd> {
	// Diagonal matrix with singular values {2, 3}; alpha = ||A|| = 3.
	Eigen::MatrixXcd matrix = Eigen::MatrixXcd::Zero(2, 2);
	matrix(0, 0) = 2.0;
	matrix(1, 1) = 3.0;

	return {matrix, default_inverse_controls(matrix),
	        default_inverse_direct_operator(matrix)};
}

}  // namespace

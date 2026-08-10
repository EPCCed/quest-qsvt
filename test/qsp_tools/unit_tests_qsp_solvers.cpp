//
// Created by Erich Essmann on 14/07/2025.
//
#include <spdlog/spdlog.h>
#include <algorithm>
#include <array>
#include <catch2/benchmark/catch_benchmark.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <complex>
#include <concepts>
#include <limits>
#include <numbers>
#include <random>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

#include "formatter.hpp"
#include "pennylane_inverse_catalog.hpp"
#include "polynomial.hpp"
#include "qsp_oracles.hpp"
#include "qsp_solver.hpp"

using namespace qsp_tools;
using namespace qsp_tools::solvers;

static_assert(QSPPhaseConvention<WxSymmetricPhases<double>>);
static_assert(QSPPhaseConvention<WxLaurentPhases<double>>);
static_assert(QSPPhaseConvention<CanonicalWxImagU00Phases<double>>);
static_assert(std::same_as<typename QSPAngleResult<double>::value_type,
                           WxSymmetricPhases<double>>);
static_assert(std::is_nothrow_move_constructible_v<WxSymmetricPhases<double>>);
static_assert(std::is_nothrow_move_assignable_v<WxSymmetricPhases<double>>);
static_assert(std::is_nothrow_move_constructible_v<WxLaurentPhases<double>>);
static_assert(std::is_nothrow_move_assignable_v<WxLaurentPhases<double>>);
static_assert(
		std::is_nothrow_move_constructible_v<CanonicalWxImagU00Phases<double>>);
static_assert(
		std::is_nothrow_move_assignable_v<CanonicalWxImagU00Phases<double>>);

namespace {
auto wx_signal(double x) -> Eigen::Matrix2cd {
	double const s = std::sqrt(std::max(0.0, 1.0 - x * x));
	return (Eigen::Matrix2cd{} << x, std::complex<double>{0.0, s},
	        std::complex<double>{0.0, s}, x)
	    .finished();
}

auto z_phase(double phi) -> Eigen::Matrix2cd {
	return (Eigen::Matrix2cd{} << std::exp(std::complex<double>{0.0, phi}), 0.0,
	        0.0, std::exp(std::complex<double>{0.0, -phi}))
	    .finished();
}

auto eval_qsp_sequence(std::span<double const> phases,
                       Eigen::Matrix2cd const& signal) -> Eigen::Matrix2cd {
	Eigen::Matrix2cd seq = z_phase(phases.front());
	for (std::size_t idx = 1; idx < phases.size(); ++idx) {
		seq = seq * signal * z_phase(phases[idx]);
	}
	return seq;
}

auto analytic_signal(std::complex<double> z) -> Eigen::Matrix2cd {
	return (Eigen::Matrix2cd{} << z, 0.0, 0.0, 1.0).finished();
}

auto eval_gqsp_sequence(std::vector<Eigen::Matrix2cd> const& controls,
                        std::complex<double> z) -> Eigen::Matrix2cd {
	Eigen::Matrix2cd seq = controls.front();
	for (std::size_t idx = 1; idx < controls.size(); ++idx) {
		seq = seq * analytic_signal(z) * controls[idx];
	}
	return seq;
}

template <typename Poly>
auto eval_real_poly(Poly const& poly, double x) -> double {
	std::complex<double> value = poly.evaluate(x);
	return std::real(value);
}

auto wrap_phase(double angle) -> double {
	return std::remainder(angle, 2.0 * std::numbers::pi);
}

auto phase_gap(std::span<double const> lhs, std::span<double const> rhs)
		-> double {
	if (lhs.size() != rhs.size() || lhs.empty()) {
		return std::numeric_limits<double>::infinity();
	}

	double const shift = wrap_phase(lhs.front() - rhs.front());
	double gap = 0.0;
	for (std::size_t idx = 0; idx < lhs.size(); ++idx) {
		gap = std::max(gap, std::abs(wrap_phase(lhs[idx] - rhs[idx] - shift)));
	}
	return gap;
}

template <typename Scalar>
auto monomial_poly(std::vector<double> const& coeffs)
		-> qsp_tools::polynomial::Monomial<Scalar> {
	qsp_tools::polynomial::Monomial<Scalar> poly(
			Eigen::VectorX<Scalar>::Zero(static_cast<Eigen::Index>(coeffs.size())));
	for (std::size_t idx = 0; idx < coeffs.size(); ++idx) {
		poly.coeffs_dense()(static_cast<Eigen::Index>(idx)) =
				Scalar{coeffs[idx], 0.0};
	}
	return poly;
}

template <typename Scalar>
auto chebyshev_poly(std::span<double const> coeffs)
		-> qsp_tools::polynomial::Chebyshev<Scalar> {
	Eigen::Map<Eigen::VectorXd const> coeffs_real(
			coeffs.data(), static_cast<Eigen::Index>(coeffs.size()));
	return qsp_tools::polynomial::Chebyshev<Scalar>{
			coeffs_real.template cast<Scalar>(), 0};
}

auto check_classic_case(
		qsp_tools::solvers::NLFTSolver<std::complex<double>> const& solver,
		test::oracles::ClassicCase const& oracle) -> void {
	auto const poly =
			monomial_poly<std::complex<double>>(oracle.monomial_coefficients);
	auto ours = solver.find_qsp_angles(poly);
	REQUIRE(ours.has_value());
	REQUIRE_FALSE(oracle.pyqsp_angles.empty());
	REQUIRE_FALSE(oracle.nlft_qsp_angles.empty());
	REQUIRE(oracle.pyqsp_samples.size() == oracle.nlft_qsp_samples.size());

	INFO("case=" << oracle.name);
	INFO("pyqsp_phase_gap=" << phase_gap(ours->values(), oracle.pyqsp_angles));
	INFO("nlft_phase_gap=" << phase_gap(ours->values(), oracle.nlft_qsp_angles));

	for (std::size_t sample = 0; sample < oracle.pyqsp_samples.size(); ++sample) {
		auto const& py = oracle.pyqsp_samples[sample];
		auto const& nlft = oracle.nlft_qsp_samples[sample];
		REQUIRE(py.x == nlft.x);

		double const x = py.x;
		auto const signal = wx_signal(x);
		double const ours_value =
				std::imag(eval_qsp_sequence(ours->values(), signal)(0, 0));
		double const target = eval_real_poly(poly, x);

		INFO("x=" << x);
		INFO("target=" << target);
		INFO("ours=" << ours_value);
		INFO("pyqsp=" << py.value);
		INFO("nlft_qsp=" << nlft.value);

		CHECK_THAT(py.value, Catch::Matchers::WithinAbs(target, 5e-8));
		CHECK_THAT(nlft.value, Catch::Matchers::WithinAbs(target, 5e-8));
		CHECK_THAT(ours_value, Catch::Matchers::WithinAbs(py.value, 5e-8));
		CHECK_THAT(ours_value, Catch::Matchers::WithinAbs(nlft.value, 5e-8));
	}
}

}  // namespace

TEST_CASE("QSP approximation returns the complete Remez report",
          "[unit][qsp_solver][remez][evidence]") {
	NLFTSolver<std::complex<double>> solver;
	auto const exact_constant = []<typename Scalar>(Scalar) {
		return Scalar{1.0};
	};

	auto approximation = solver.approximate(exact_constant, 0);

	REQUIRE(approximation);
	REQUIRE(approximation->termination() ==
	        qsp_tools::remez::RemezTermination::Certified);
	REQUIRE(approximation->proof_kind() ==
	        qsp_tools::remez::RemezProofKind::ExactZeroGlobalBound);
	REQUIRE_THAT(approximation->polynomial().evaluate(0.25),
	             Catch::Matchers::WithinAbs(1.0, 1e-12));
}

TEST_CASE("QSP phase conventions validate and lower explicitly",
          "[unit][qsp_solver][convention]") {
	using std::numbers::pi;

	SECTION("symmetric py-qsp phases are checked modulo two pi") {
		std::array const raw{0.2, -0.4, 0.2 + 2.0 * pi};
		auto phases = make_pyqsp_wx_symmetric_phases<double>(raw);
		REQUIRE(phases);
		REQUIRE(phases->values().size() == raw.size());

		auto canonical = lower_to_canonical(*phases);
		REQUIRE(canonical.values().size() == raw.size());
		CHECK_THAT(canonical.values().front(),
		           Catch::Matchers::WithinAbs(raw.front(), 1e-12));

		std::array const asymmetric{0.2, -0.4, 0.3};
		auto rejected = make_pyqsp_wx_symmetric_phases<double>(asymmetric);
		REQUIRE_FALSE(rejected);
		CHECK(rejected.error() == QSPPhaseError::NotSymmetric);
	}

	SECTION("invalid symmetry tolerances are rejected before comparison") {
		std::array const asymmetric{0.2, -0.4, 0.3};
		for (auto const tolerance : {
						 -1.0,
						 std::numeric_limits<double>::infinity(),
						 std::numeric_limits<double>::quiet_NaN(),
				 }) {
			auto rejected =
					make_pyqsp_wx_symmetric_phases<double>(asymmetric, tolerance);
			INFO("tolerance=" << tolerance);
			REQUIRE_FALSE(rejected);
			CHECK(rejected.error() == QSPPhaseError::InvalidTolerance);
		}
	}

	SECTION("Laurent response is gauged into imag U00") {
		std::array const raw{0.1, -0.2, 0.3};
		auto phases = make_pyqsp_wx_laurent_phases<double>(raw);
		REQUIRE(phases);

		auto canonical = lower_to_canonical(*phases);
		REQUIRE(canonical.values().size() == raw.size());
		CHECK_THAT(canonical.values().front(),
		           Catch::Matchers::WithinAbs(raw.front() + pi / 2.0, 1e-12));
		CHECK_THAT(canonical.values()[1],
		           Catch::Matchers::WithinAbs(raw[1], 1e-12));
	}

	SECTION("all public phase inputs reject empty and non-finite sequences") {
		std::array<double, 0> const empty{};
		auto empty_symmetric = make_pyqsp_wx_symmetric_phases<double>(empty);
		auto empty_laurent = make_pyqsp_wx_laurent_phases<double>(empty);
		REQUIRE_FALSE(empty_symmetric);
		REQUIRE_FALSE(empty_laurent);
		CHECK(empty_symmetric.error() == QSPPhaseError::Empty);
		CHECK(empty_laurent.error() == QSPPhaseError::Empty);

		std::array const non_finite{0.1, std::numeric_limits<double>::infinity(),
		                            0.1};
		auto rejected = make_pyqsp_wx_symmetric_phases<double>(non_finite);
		REQUIRE_FALSE(rejected);
		CHECK(rejected.error() == QSPPhaseError::NonFinite);
	}

	SECTION("phase moves preserve the validated non-empty invariant") {
		std::array const symmetric_raw{0.2, -0.4, 0.2};
		auto symmetric = make_pyqsp_wx_symmetric_phases<double>(symmetric_raw);
		REQUIRE(symmetric);
		auto symmetric_owner = std::move(*symmetric);
		CHECK(std::ranges::equal(symmetric->values(), symmetric_raw));
		CHECK(std::ranges::equal(symmetric_owner.values(), symmetric_raw));
		CHECK(lower_to_canonical(*symmetric).values().size() ==
		      symmetric_raw.size());

		std::array const laurent_raw{0.1, -0.3};
		std::array const replacement_raw{0.8};
		auto laurent = make_pyqsp_wx_laurent_phases<double>(laurent_raw);
		auto replacement = make_pyqsp_wx_laurent_phases<double>(replacement_raw);
		REQUIRE(laurent);
		REQUIRE(replacement);
		*replacement = std::move(*laurent);
		CHECK(std::ranges::equal(laurent->values(), laurent_raw));
		CHECK(std::ranges::equal(replacement->values(), laurent_raw));

		auto canonical = lower_to_canonical(*laurent);
		auto canonical_owner = std::move(canonical);
		CHECK(canonical.values().size() == laurent_raw.size());
		CHECK(std::ranges::equal(canonical.values(), canonical_owner.values()));
		CHECK(wx_to_projector_phases(canonical).size() == laurent_raw.size());
	}

	SECTION("canonical Wx lowering uses the single projector conversion") {
		std::array const raw{0.25, -0.5, 0.25};
		auto phases = make_pyqsp_wx_symmetric_phases<double>(raw);
		REQUIRE(phases);
		auto projector = wx_to_projector_phases(lower_to_canonical(*phases));
		REQUIRE(projector.size() == raw.size());
		CHECK_THAT(projector[0],
		           Catch::Matchers::WithinAbs(raw[0] - pi / 4.0, 1e-12));
		CHECK_THAT(projector[1],
		           Catch::Matchers::WithinAbs(raw[1] - pi / 2.0, 1e-12));
		CHECK_THAT(projector[2],
		           Catch::Matchers::WithinAbs(raw[2] - pi / 4.0, 1e-12));
	}

	SECTION("the conjugate response gauge is an explicit canonical transform") {
		std::array const raw{0.25, -0.5, 0.25};
		auto phases = make_pyqsp_wx_symmetric_phases<double>(raw);
		REQUIRE(phases);
		auto conjugate =
				canonical_wx_conjugate_response(lower_to_canonical(*phases));
		CHECK_THAT(conjugate.values()[0],
		           Catch::Matchers::WithinAbs(pi / 2.0 - raw[0], 1e-12));
		CHECK_THAT(conjugate.values()[1],
		           Catch::Matchers::WithinAbs(pi - raw[1], 1e-12));
		CHECK_THAT(conjugate.values()[2],
		           Catch::Matchers::WithinAbs(pi / 2.0 - raw[2], 1e-12));
	}
}

TEST_CASE("Error Promotion", "[unit][qsp_solver][error]") {
	SECTION("NLFT errors") {
		REQUIRE(solvers::details::promote_error(nlft::NLFTError::FftDomain) ==
		        QSPError::NumericalInstability);
		REQUIRE(solvers::details::promote_error(nlft::NLFTError::MultiplyFailed) ==
		        QSPError::NumericalInstability);
		REQUIRE(solvers::details::promote_error(nlft::NLFTError::InvalidInput) ==
		        QSPError::InvalidPolynomial);
		REQUIRE(solvers::details::promote_error(nlft::NLFTError::SizeMismatch) ==
		        QSPError::InvalidPolynomial);
	}
}

TEST_CASE("QSP-Known Example", "[unit][qsp_solver][known]") {
	using Scalar = std::complex<double>;
	polynomial::Laurent b{
			{Scalar{0.1, 0.0}, Scalar{0.1, 0.0}, Scalar{0.1, 0.0}, Scalar{0.1, 0.0}},
			0};
	auto weiss_res = weiss::completion(b);
	REQUIRE(weiss_res.has_value());
	auto a = weiss_res.value();

	spdlog::info("b(z) = {}", b);
	spdlog::info("a(z) = {}", a);

	auto nlft_res = nlft::inverse_transform(a, b);
	REQUIRE(nlft_res.has_value());
	auto& [gamma, xi, eta] = nlft_res.value();
	spdlog::info("xi = {}", xi);
	spdlog::info("eta = {}", eta);
	NLFTSolver<Scalar> solver;

	auto reflection = solver.solve_reflection(b);
	REQUIRE(reflection.has_value());
	REQUIRE(reflection->a.offset() == a.offset());
	REQUIRE(reflection->a.size() == a.size());
	REQUIRE(reflection->b.offset() == b.offset());
	REQUIRE(reflection->b.size() == b.size());
	for (int idx = 0; idx < a.size(); ++idx) {
		REQUIRE_THAT(
				std::abs(reflection->a.coeffs_dense()(idx) - a.coeffs_dense()(idx)),
				Catch::Matchers::WithinAbs(0.0, 1e-12));
	}
	for (int idx = 0; idx < b.size(); ++idx) {
		REQUIRE_THAT(
				std::abs(reflection->b.coeffs_dense()(idx) - b.coeffs_dense()(idx)),
				Catch::Matchers::WithinAbs(0.0, 1e-12));
	}
	REQUIRE(reflection->gamma.size() == gamma.size());
	for (std::size_t idx = 0; idx < gamma.size(); ++idx) {
		REQUIRE_THAT(std::abs(reflection->gamma[idx] - gamma[idx]),
		             Catch::Matchers::WithinAbs(0.0, 1e-12));
	}

	std::vector<double> psi;
	std::vector<double> phi;
	psi.reserve(reflection->gamma.size());
	phi.reserve(reflection->gamma.size());
	for (auto const& gamma_k : reflection->gamma) {
		psi.push_back(std::atan(std::abs(gamma_k)));
		phi.push_back(std::arg(gamma_k));
	}

	auto controls = make_gqsp_control_sequence<double>(psi, phi);
	auto solver_controls = solver.find_gqsp_control_gates(b);
	REQUIRE(controls.has_value());
	REQUIRE(solver_controls.has_value());
	REQUIRE(controls->gates.size() == reflection->gamma.size());
	REQUIRE(solver_controls->gates.size() == controls->gates.size());

	Eigen::Matrix2cd const k_matrix =
			(Eigen::Matrix2cd{} << std::complex<double>{0.0, 0.0},
	     std::complex<double>{-1.0, 0.0}, std::complex<double>{1.0, 0.0},
	     std::complex<double>{0.0, 0.0})
					.finished();
	for (std::size_t idx = 0; idx < controls->gates.size(); ++idx) {
		auto const& gate = controls->gates[idx];
		CHECK(
				(gate.adjoint() * gate).isApprox(Eigen::Matrix2cd::Identity(), 1e-12));
		CHECK(gate.isApprox(solver_controls->gates[idx], 1e-12));
		if (idx + 1U == controls->gates.size()) {
			std::complex<double> const phase =
					std::exp(std::complex<double>{0.0, phi[idx]});
			Eigen::Matrix2cd const raw_gate =
					(Eigen::Matrix2cd{} << std::cos(psi[idx]), phase * std::sin(psi[idx]),
			     -std::conj(phase) * std::sin(psi[idx]), std::cos(psi[idx]))
							.finished();
			CHECK(gate.isApprox(raw_gate * k_matrix, 1e-12));
		}
	}

	polynomial::Laurent<double> p{{0.3, 0.2, 0.1, 0.0, 0.1, 0.2, 0.3}, -3};
	spdlog::info("p(x) = {}", p);
	auto poly_res = p.convert_to<polynomial::Basis::Chebyshev>();
	REQUIRE(poly_res.has_value());
	auto& p_cheb = poly_res.value();
	spdlog::info("T(x) = {}", p_cheb);
	auto back_res = p_cheb.convert_to<polynomial::Basis::Laurent>();
	REQUIRE(back_res.has_value());
	auto& p_back = back_res.value();
	spdlog::info("p(x) = {}", p_back);
}

TEST_CASE("NLFT solver normalizes Laurent inputs with negative support",
          "[unit][qsp_solver][support]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	Eigen::VectorX<Scalar> coeffs(2);
	coeffs << Scalar{0.1, 0.0}, Scalar{0.2, 0.0};
	polynomial::Laurent<Scalar> non_analytic{coeffs, -1};
	auto reflection = solver.solve_reflection(non_analytic);
	auto controls = solver.find_gqsp_control_gates(non_analytic);
	REQUIRE(reflection.has_value());
	REQUIRE_FALSE(controls.has_value());
	REQUIRE(controls.error() == QSPError::InvalidPolynomial);
	REQUIRE(reflection->b.offset() == 0);
}

TEST_CASE(
		"NLFT reflection solve shifts support, while GQSP controls preserve "
		"analytic targets",
		"[unit][qsp_solver][support]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	polynomial::Laurent<Scalar> laurent_shifted{
			{Scalar{0.3, 0.0}, Scalar{0.4, 0.0}}, -1};
	polynomial::Monomial<Scalar> monomial_equiv{
			{Scalar{0.3, 0.0}, Scalar{0.4, 0.0}}, 0};

	auto shifted_res = solver.find_gqsp_control_gates(laurent_shifted);
	REQUIRE_FALSE(shifted_res.has_value());
	REQUIRE(shifted_res.error() == QSPError::InvalidPolynomial);

	auto reflection = solver.solve_reflection(laurent_shifted);
	auto monomial_res = solver.find_gqsp_control_gates(monomial_equiv);
	REQUIRE(reflection.has_value());
	REQUIRE(monomial_res.has_value());
	REQUIRE(reflection->b.offset() == 0);
	REQUIRE(reflection->gamma.size() == monomial_res->gates.size());
}

TEST_CASE("Generalized QSP controls evaluate the requested analytic polynomial",
          "[unit][qsp_solver][gqsp][controls][action]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	polynomial::Laurent<Scalar> poly{
			{Scalar{0.2, -0.1}, Scalar{0.15, 0.05}, Scalar{-0.25, 0.1}}, 0};
	auto controls = solver.find_gqsp_control_gates(poly);
	auto reflection = solver.solve_reflection(poly);
	REQUIRE(controls.has_value());
	REQUIRE(reflection.has_value());

	std::vector<double> psi;
	std::vector<double> phi;
	psi.reserve(reflection->gamma.size());
	phi.reserve(reflection->gamma.size());
	for (auto const& gamma_k : reflection->gamma) {
		psi.push_back(std::atan(std::abs(gamma_k)));
		phi.push_back(std::arg(gamma_k));
	}
	auto raw_controls = make_gqsp_control_sequence<double>(psi, phi, false);
	REQUIRE(raw_controls.has_value());

	for (int sample = 0; sample < 12; ++sample) {
		double const theta =
				2.0 * std::numbers::pi * static_cast<double>(sample) / 12.0;
		std::complex<double> const z = std::exp(std::complex<double>{0.0, theta});
		std::complex<double> const target = poly.evaluate(z);

		INFO("sample=" << sample);
		INFO("z=" << z);
		INFO("target=" << target);
		CHECK_THAT(std::abs(eval_gqsp_sequence(controls->gates, z)(0, 0) - target),
		           Catch::Matchers::WithinAbs(0.0, 5e-8));
		CHECK_THAT(
				std::abs(eval_gqsp_sequence(raw_controls->gates, z)(0, 1) - target),
				Catch::Matchers::WithinAbs(0.0, 5e-8));
	}
}

TEST_CASE("Generalized QSP controls preserve positive-offset Laurent targets",
          "[unit][qsp_solver][gqsp][controls][support]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	polynomial::Laurent<Scalar> poly{{Scalar{0.12, 0.03}, Scalar{-0.04, 0.02}},
	                                 2};
	auto controls = solver.find_gqsp_control_gates(poly);
	REQUIRE(controls.has_value());

	for (int sample = 0; sample < 12; ++sample) {
		double const theta =
				2.0 * std::numbers::pi * static_cast<double>(sample) / 12.0;
		std::complex<double> const z = std::exp(std::complex<double>{0.0, theta});
		std::complex<double> const target = poly.evaluate(z);

		INFO("sample=" << sample);
		INFO("z=" << z);
		INFO("target=" << target);
		CHECK_THAT(std::abs(eval_gqsp_sequence(controls->gates, z)(0, 0) - target),
		           Catch::Matchers::WithinAbs(0.0, 5e-8));
	}
}

TEST_CASE("Generalized QSP controls accept real Laurent targets",
          "[unit][qsp_solver][gqsp][controls][support]") {
	qsp_tools::solvers::NLFTSolver<std::complex<double>> solver;

	polynomial::Laurent<double> poly{{0.12, -0.04}, 2};
	auto controls = solver.find_gqsp_control_gates(poly);
	REQUIRE(controls.has_value());

	for (int sample = 0; sample < 12; ++sample) {
		double const theta =
				2.0 * std::numbers::pi * static_cast<double>(sample) / 12.0;
		std::complex<double> const z = std::exp(std::complex<double>{0.0, theta});
		std::complex<double> const target = poly.evaluate(z);

		INFO("sample=" << sample);
		INFO("z=" << z);
		INFO("target=" << target);
		CHECK_THAT(std::abs(eval_gqsp_sequence(controls->gates, z)(0, 0) - target),
		           Catch::Matchers::WithinAbs(0.0, 5e-8));
	}
}

TEST_CASE("Generalized QSP controls support the zero analytic target",
          "[unit][qsp_solver][gqsp][controls][zero]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	polynomial::Laurent<Scalar> zero{{Scalar{0.0, 0.0}}, 0};
	auto controls = solver.find_gqsp_control_gates(zero);
	REQUIRE(controls.has_value());
	REQUIRE(controls->gates.size() == 1U);
	CHECK((controls->gates.front().adjoint() * controls->gates.front())
	          .isApprox(Eigen::Matrix2cd::Identity(), 1e-12));

	for (int sample = 0; sample < 4; ++sample) {
		double const theta =
				2.0 * std::numbers::pi * static_cast<double>(sample) / 4.0;
		std::complex<double> const z = std::exp(std::complex<double>{0.0, theta});
		CHECK_THAT(std::abs(eval_gqsp_sequence(controls->gates, z)(0, 0)),
		           Catch::Matchers::WithinAbs(0.0, 1e-12));
	}
}

TEST_CASE("NLFT solver rejects non-finite coefficients in every input basis",
          "[unit][qsp_solver][invalid][finite]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;
	auto const reject_non_finite = [&]<typename Poly>() {
		for (double const invalid : {
						 std::numeric_limits<double>::quiet_NaN(),
						 std::numeric_limits<double>::infinity(),
				 }) {
			Eigen::VectorX<Scalar> coefficients(2);
			coefficients << Scalar{0.0, 0.0}, Scalar{invalid, 0.0};
			Poly const polynomial{coefficients, 0};
			auto controls = solver.find_gqsp_control_gates(polynomial);
			INFO("basis=" << static_cast<int>(Poly::basis_v));
			INFO("invalid=" << invalid);
			REQUIRE_FALSE(controls.has_value());
			CHECK(controls.error() == QSPError::InvalidPolynomial);
		}
	};

	reject_non_finite.template operator()<polynomial::Monomial<Scalar>>();
	reject_non_finite.template operator()<polynomial::Chebyshev<Scalar>>();
	reject_non_finite.template operator()<polynomial::Hermite<Scalar>>();
	reject_non_finite.template operator()<polynomial::Laguerre<Scalar>>();
	reject_non_finite.template operator()<polynomial::Jacobi<Scalar>>();
	reject_non_finite.template operator()<polynomial::Laurent<Scalar>>();
}

TEST_CASE(
		"NLFT solver rejects invalid public parameters before target analysis",
		"[unit][qsp_solver][invalid][parameters]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;
	polynomial::Monomial<Scalar> target{{Scalar{0.0, 0.0}, Scalar{0.5, 0.0}}, 0};
	auto const invalid_params = std::array{
			QSPParams<double>{.tolerance = std::numeric_limits<double>::quiet_NaN()},
			QSPParams<double>{.tolerance = std::numeric_limits<double>::infinity()},
			QSPParams<double>{.tolerance = 0.0},
			QSPParams<double>{.tolerance = -1.0},
			QSPParams<double>{.tolerance = 1.0e-12, .max_iterations = 0},
			QSPParams<double>{.tolerance = 1.0e-12, .max_iterations = -1},
	};

	for (auto const params : invalid_params) {
		auto reflection = solver.solve_reflection(target, params);
		auto classic = solver.find_qsp_angles(target, params);
		auto generalized = solver.find_gqsp_control_gates(target, params);
		INFO("tolerance=" << params.tolerance);
		INFO("max_iterations=" << params.max_iterations);
		REQUIRE_FALSE(reflection);
		REQUIRE_FALSE(classic);
		REQUIRE_FALSE(generalized);
		CHECK(reflection.error() == QSPError::InvalidParameters);
		CHECK(classic.error() == QSPError::InvalidParameters);
		CHECK(generalized.error() == QSPError::InvalidParameters);
	}
}

TEST_CASE("NLFT solver rejects polynomials with unit-disc sup norm >= 1",
          "[unit][qsp_solver][invalid]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	polynomial::Laurent<Scalar> non_contractive{
			{Scalar{-0.5, 0.0}, Scalar{0.0, 0.0}, Scalar{1.0, 0.0}}, 0};
	auto res = solver.find_gqsp_control_gates(non_contractive);
	REQUIRE_FALSE(res.has_value());
	REQUIRE(res.error() == QSPError::InvalidPolynomialNonContractive);
}

TEST_CASE("NLFT solver exports Wx QSP angles for simple 0.5x^n monomials",
          "[unit][qsp_solver][classic][wx]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	for (int degree = 1; degree <= 5; ++degree) {
		polynomial::Monomial<Scalar> poly(Eigen::VectorX<Scalar>::Zero(degree + 1));
		poly.coeffs_dense()(degree) = Scalar{0.5, 0.0};

		auto angles_res = solver.find_qsp_angles(poly);
		REQUIRE(angles_res.has_value());
		REQUIRE_FALSE(angles_res->values().empty());
		for (double angle : angles_res->values()) {
			CHECK(std::isfinite(angle));
			CHECK(std::abs(angle) < std::numbers::pi);
		}

		for (int sample = 0; sample <= 40; ++sample) {
			double const x = -1.0 + 2.0 * static_cast<double>(sample) / 40.0;
			auto const wx_seq = eval_qsp_sequence(angles_res->values(), wx_signal(x));
			auto const target = eval_real_poly(poly, x);
			CHECK_THAT(std::imag(wx_seq(0, 0)),
			           Catch::Matchers::WithinAbs(target, 5e-8));
		}
	}
}

TEST_CASE("Classic QSP export rejects parity-mixed real targets",
          "[unit][qsp_solver][classic][invalid]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	polynomial::Monomial<Scalar> parity_mixed{
			{Scalar{0.25, 0.0}, Scalar{0.1, 0.0}}, 0};
	auto res = solver.find_qsp_angles(parity_mixed);
	REQUIRE_FALSE(res.has_value());
	REQUIRE(res.error() == QSPError::InvalidPolynomial);
}

TEST_CASE(
		"Standard-polynomial GQSP export produces explicit generalized control "
		"gates",
		"[unit][qsp_solver][gqsp][controls]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	for (int degree = 1; degree <= 5; ++degree) {
		polynomial::Monomial<Scalar> poly(Eigen::VectorX<Scalar>::Zero(degree + 1));
		poly.coeffs_dense()(degree) = Scalar{0.5, 0.0};

		auto qsp_angles = solver.find_qsp_angles(poly);
		auto gqsp_controls = solver.find_gqsp_control_gates(poly);
		REQUIRE(qsp_angles.has_value());
		REQUIRE(gqsp_controls.has_value());
		REQUIRE(gqsp_controls->gates.size() == qsp_angles->values().size());

		for (auto const& gate : gqsp_controls->gates) {
			for (int row = 0; row < gate.rows(); ++row) {
				for (int col = 0; col < gate.cols(); ++col) {
					CHECK(std::isfinite(std::real(gate(row, col))));
					CHECK(std::isfinite(std::imag(gate(row, col))));
				}
			}
			CHECK((gate.adjoint() * gate)
			          .isApprox(Eigen::Matrix2cd::Identity(), 1e-12));
		}
	}
}

TEST_CASE("NLFT solver synthesizes representative Pennylane inverse families",
          "[unit][qsp_solver][inverse-catalog][nlft]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	std::array<std::pair<int, double>, 3> const representatives{
			std::pair{5, 0.01},
			std::pair{50, 0.01},
			std::pair{500, 0.1},
	};

	for (auto const& [kappa, epsilon] : representatives) {
		auto const* family =
				utils::reader::inverse::PennylaneInverseCatalog::find(kappa, epsilon);
		REQUIRE(family != nullptr);

		auto const poly = chebyshev_poly<Scalar>(family->chebyshev_coefficients);
		auto classic = solver.find_qsp_angles(poly);
		auto generalized = solver.find_gqsp_control_gates(poly);
		REQUIRE(classic.has_value());
		REQUIRE(generalized.has_value());
		REQUIRE_FALSE(classic->values().empty());
		REQUIRE_FALSE(generalized->gates.empty());
		REQUIRE(generalized->gates.size() == classic->values().size());

		INFO("family=" << family->id);
		INFO("degree=" << family->degree);
		INFO("kappa=" << family->kappa);
		INFO("epsilon=" << family->epsilon);
	}
}

TEST_CASE("Classic oracle fixtures match dense-grid Wx action",
          "[unit][qsp_solver][classic][oracle]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	auto const fixture = test::oracles::load_classic();
	if (!fixture) {
		SKIP(
				"Classic oracle fixtures are not committed yet. Regenerate with "
				"`test/data/gen_qsp_oracles.py`.");
	}

	for (auto const& oracle : fixture->cases) {
		check_classic_case(solver, oracle);
	}
}

TEST_CASE("py-qsp 0.2.0 Wx convention fixtures preserve response and order",
          "[unit][qsp_solver][convention][oracle]") {
	auto const fixture = test::oracles::load_pyqsp_conventions();
	REQUIRE(fixture);
	CHECK(fixture->pyqsp_version == "0.2.0");
	REQUIRE(fixture->cases.size() == 12U);

	for (auto const& oracle : fixture->cases) {
		INFO("case=" << oracle.name);
		INFO("convention=" << oracle.convention);
		CHECK(oracle.max_target_error < 1e-4);
		REQUIRE_FALSE(oracle.angles.empty());

		if (oracle.convention == "pyqsp-wx-symmetric") {
			auto phases = make_pyqsp_wx_symmetric_phases<double>(oracle.angles);
			REQUIRE(phases);
			for (auto const& sample : oracle.samples) {
				auto const unitary =
						eval_qsp_sequence(phases->values(), wx_signal(sample.x));
				CHECK_THAT(std::imag(unitary(0, 0)),
				           Catch::Matchers::WithinAbs(sample.value, 1e-12));
				auto const canonical = lower_to_canonical(*phases);
				CHECK_THAT(std::imag(eval_qsp_sequence(canonical.values(),
				                                       wx_signal(sample.x))(0, 0)),
				           Catch::Matchers::WithinAbs(sample.value, 1e-12));
			}
		} else {
			REQUIRE(oracle.convention == "pyqsp-wx-laurent");
			auto phases = make_pyqsp_wx_laurent_phases<double>(oracle.angles);
			REQUIRE(phases);
			Eigen::Vector2cd const plus =
					(Eigen::Vector2cd{} << 1.0, 1.0).finished() / std::sqrt(2.0);
			for (auto const& sample : oracle.samples) {
				auto const unitary =
						eval_qsp_sequence(phases->values(), wx_signal(sample.x));
				auto const expectation = (plus.adjoint() * unitary * plus)(0, 0);
				CHECK_THAT(std::real(expectation),
				           Catch::Matchers::WithinAbs(sample.value, 1e-12));

				auto const canonical = lower_to_canonical(*phases);
				CHECK_THAT(std::imag(eval_qsp_sequence(canonical.values(),
				                                       wx_signal(sample.x))(0, 0)),
				           Catch::Matchers::WithinAbs(sample.value, 1e-12));
			}
		}
	}
}

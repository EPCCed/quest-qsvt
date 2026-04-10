//
// Created by Erich Essmann on 14/07/2025.
//
#include <spdlog/spdlog.h>
#include <catch2/benchmark/catch_benchmark.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <algorithm>
#include <complex>
#include <limits>
#include <numbers>
#include <random>
#include <vector>

#include "formatter.hpp"
#include "polynomial.hpp"
#include "qsp_solver.hpp"
#include "qsp_oracles.hpp"

using namespace qsp_tools;
using namespace qsp_tools::solvers;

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

auto eval_qsp_sequence(std::vector<double> const& phases,
                       Eigen::Matrix2cd const& signal) -> Eigen::Matrix2cd {
	Eigen::Matrix2cd seq = z_phase(phases.front());
	for (std::size_t idx = 1; idx < phases.size(); ++idx) {
		seq = seq * signal * z_phase(phases[idx]);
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

auto phase_gap(std::vector<double> const& lhs,
               std::vector<double> const& rhs) -> double {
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
			Eigen::VectorX<Scalar>::Zero(
					static_cast<Eigen::Index>(coeffs.size())));
	for (std::size_t idx = 0; idx < coeffs.size(); ++idx) {
		poly.coeffs_dense()(static_cast<Eigen::Index>(idx)) =
				Scalar{coeffs[idx], 0.0};
	}
	return poly;
}

auto check_classic_case(qsp_tools::solvers::NLFTSolver<std::complex<double>> const& solver,
                        test::oracles::ClassicCase const& oracle) -> void {
	auto const poly =
			monomial_poly<std::complex<double>>(oracle.monomial_coefficients);
	auto ours = solver.find_qsp_angles(poly);
	REQUIRE(ours.has_value());
	REQUIRE_FALSE(oracle.pyqsp_angles.empty());
	REQUIRE_FALSE(oracle.nlft_qsp_angles.empty());
	REQUIRE(oracle.pyqsp_samples.size() == oracle.nlft_qsp_samples.size());

	INFO("case=" << oracle.name);
	INFO("pyqsp_phase_gap=" << phase_gap(ours->angles, oracle.pyqsp_angles));
	INFO("nlft_phase_gap=" << phase_gap(ours->angles, oracle.nlft_qsp_angles));

	for (std::size_t sample = 0; sample < oracle.pyqsp_samples.size(); ++sample) {
		auto const& py = oracle.pyqsp_samples[sample];
		auto const& nlft = oracle.nlft_qsp_samples[sample];
		REQUIRE(py.x == nlft.x);

		double const x = py.x;
		auto const signal = wx_signal(x);
		double const ours_value =
				std::imag(eval_qsp_sequence(ours->angles, signal)(0, 0));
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
		REQUIRE_THAT(std::abs(reflection->a.coeffs_dense()(idx) - a.coeffs_dense()(idx)),
		             Catch::Matchers::WithinAbs(0.0, 1e-12));
	}
	for (int idx = 0; idx < b.size(); ++idx) {
		REQUIRE_THAT(std::abs(reflection->b.coeffs_dense()(idx) - b.coeffs_dense()(idx)),
		             Catch::Matchers::WithinAbs(0.0, 1e-12));
	}
	REQUIRE(reflection->gamma.size() == gamma.size());
	for (std::size_t idx = 0; idx < gamma.size(); ++idx) {
		REQUIRE_THAT(std::abs(reflection->gamma[idx] - gamma[idx]),
		             Catch::Matchers::WithinAbs(0.0, 1e-12));
	}

	auto qsp_res = solver.find_phases(b);
	REQUIRE(qsp_res.has_value());
	auto& [theta, psi, lambda] = qsp_res.value();
	spdlog::info("theta = {}", theta);
	spdlog::info("psi = {}", psi);
	spdlog::info("lambda = {}", lambda);

	REQUIRE(theta.size() == 4);
	REQUIRE(psi.size() == 4);
	REQUIRE_THAT(theta[0], Catch::Matchers::WithinAbs(0.0, 1e-12));
	REQUIRE_THAT(theta[1], Catch::Matchers::WithinAbs(0.0, 1e-12));
	REQUIRE_THAT(theta[2], Catch::Matchers::WithinAbs(0.0, 1e-12));
	REQUIRE_THAT(theta[3], Catch::Matchers::WithinAbs(std::numbers::pi / 4, 1e-12));
	REQUIRE_THAT(psi[0], Catch::Matchers::WithinAbs(0.1017904364092951, 1e-12));
	REQUIRE_THAT(psi[1], Catch::Matchers::WithinAbs(0.10396798662444892, 1e-12));
	REQUIRE_THAT(psi[2], Catch::Matchers::WithinAbs(0.10396798662444891, 1e-12));
	REQUIRE_THAT(psi[3], Catch::Matchers::WithinAbs(0.10179043640929507, 1e-12));
	REQUIRE_THAT(lambda,
	             Catch::Matchers::WithinAbs(-std::numbers::pi / 4, 1e-12));

	auto qsp_res_alpha = solver.find_phases(b, -0.2);
	REQUIRE(qsp_res_alpha.has_value());
	auto& [theta_alpha, psi_alpha, lambda_alpha] = qsp_res_alpha.value();
	REQUIRE(theta_alpha.size() == theta.size());
	REQUIRE(psi_alpha.size() == psi.size());
	REQUIRE_THAT(lambda_alpha, Catch::Matchers::WithinAbs(lambda - 0.1, 1e-12));
	REQUIRE_THAT(theta_alpha.back(),
	             Catch::Matchers::WithinAbs(theta.back() - 0.1, 1e-12));

	auto mw = export_mw_gqsp(qsp_res.value());
	REQUIRE(mw.has_value());
	REQUIRE(mw->theta.size() == theta.size());
	REQUIRE(mw->psi.size() == psi.size());
	REQUIRE_THAT(mw->theta[0], Catch::Matchers::WithinAbs(psi[0], 1e-12));
	REQUIRE_THAT(mw->theta[1], Catch::Matchers::WithinAbs(psi[1], 1e-12));
	REQUIRE_THAT(mw->theta[2], Catch::Matchers::WithinAbs(psi[2], 1e-12));
	REQUIRE_THAT(mw->theta[3], Catch::Matchers::WithinAbs(psi[3], 1e-12));
	REQUIRE_THAT(mw->psi[0], Catch::Matchers::WithinAbs(-5.0 * std::numbers::pi, 1e-12));
	REQUIRE_THAT(mw->psi[1], Catch::Matchers::WithinAbs(-std::numbers::pi, 1e-12));
	REQUIRE_THAT(mw->psi[2], Catch::Matchers::WithinAbs(-std::numbers::pi, 1e-12));
	REQUIRE_THAT(mw->psi[3], Catch::Matchers::WithinAbs(-std::numbers::pi, 1e-12));
	REQUIRE_THAT(mw->lambda,
	             Catch::Matchers::WithinAbs(-4.0 * std::numbers::pi, 1e-12));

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
	coeffs << Scalar{0.0, 0.0}, Scalar{0.95, 0.0};
	polynomial::Laurent<Scalar> non_analytic{coeffs, -1};
	auto res = solver.find_phases(non_analytic);
	REQUIRE(res.has_value());
	REQUIRE(res->theta.size() == res->psi.size());
	REQUIRE_FALSE(res->theta.empty());
}

TEST_CASE("NLFT solver WLOG support shift matches analytic representation",
          "[unit][qsp_solver][support]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	polynomial::Laurent<Scalar> laurent_shifted{
			{Scalar{0.3, 0.0}, Scalar{0.4, 0.0}}, -1};
	polynomial::Monomial<Scalar> monomial_equiv{
			{Scalar{0.3, 0.0}, Scalar{0.4, 0.0}}, 0};

	auto shifted_res = solver.find_phases(laurent_shifted);
	auto monomial_res = solver.find_phases(monomial_equiv);
	REQUIRE(shifted_res.has_value());
	REQUIRE(monomial_res.has_value());

	REQUIRE(shifted_res->theta.size() == monomial_res->theta.size());
	REQUIRE(shifted_res->psi.size() == monomial_res->psi.size());

	for (std::size_t i = 0; i < shifted_res->theta.size(); ++i) {
		CHECK_THAT(shifted_res->theta[i],
		           Catch::Matchers::WithinAbs(monomial_res->theta[i], 1e-12));
	}
	for (std::size_t i = 0; i < shifted_res->psi.size(); ++i) {
		CHECK_THAT(shifted_res->psi[i],
		           Catch::Matchers::WithinAbs(monomial_res->psi[i], 1e-12));
	}
	CHECK_THAT(shifted_res->lambda,
	           Catch::Matchers::WithinAbs(monomial_res->lambda, 1e-12));
}

TEST_CASE("NLFT solver rejects polynomials with unit-disc sup norm >= 1",
          "[unit][qsp_solver][invalid]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	polynomial::Laurent<Scalar> non_contractive{
			{Scalar{-0.5, 0.0}, Scalar{0.0, 0.0}, Scalar{1.0, 0.0}}, 0};
	auto res = solver.find_phases(non_contractive);
	REQUIRE_FALSE(res.has_value());
	REQUIRE(res.error() == QSPError::InvalidPolynomialNonContractive);
}

TEST_CASE("NLFT solver exports Wx QSP angles for simple 0.5x^n monomials",
          "[unit][qsp_solver][classic][wx]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	for (int degree = 1; degree <= 5; ++degree) {
		polynomial::Monomial<Scalar> poly(
				Eigen::VectorX<Scalar>::Zero(degree + 1));
		poly.coeffs_dense()(degree) = Scalar{0.5, 0.0};

		auto angles_res = solver.find_qsp_angles(poly);
		REQUIRE(angles_res.has_value());
		REQUIRE_FALSE(angles_res->angles.empty());
		for (double angle : angles_res->angles) {
			CHECK(std::isfinite(angle));
			CHECK(std::abs(angle) < std::numbers::pi);
		}

		for (int sample = 0; sample <= 40; ++sample) {
			double const x = -1.0 + 2.0 * static_cast<double>(sample) / 40.0;
			auto const wx_seq = eval_qsp_sequence(angles_res->angles, wx_signal(x));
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

TEST_CASE("Standard-polynomial GQSP export produces explicit generalized control gates",
          "[unit][qsp_solver][gqsp][controls]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	for (int degree = 1; degree <= 5; ++degree) {
		polynomial::Monomial<Scalar> poly(
				Eigen::VectorX<Scalar>::Zero(degree + 1));
		poly.coeffs_dense()(degree) = Scalar{0.5, 0.0};

		auto qsp_angles = solver.find_qsp_angles(poly);
		auto gqsp_controls = solver.find_gqsp_control_gates(poly);
		REQUIRE(qsp_angles.has_value());
		REQUIRE(gqsp_controls.has_value());
		REQUIRE(gqsp_controls->gates.size() == qsp_angles->angles.size());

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

TEST_CASE("Classic oracle fixtures match dense-grid Wx action",
          "[unit][qsp_solver][classic][oracle]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	auto const fixture = test::oracles::load_classic();
	if (!fixture) {
		SKIP("Classic oracle fixtures are not committed yet. Regenerate with "
		     "`test/data/gen_qsp_oracles.py`.");
	}

	for (auto const& oracle : fixture->cases) {
		check_classic_case(solver, oracle);
	}
}

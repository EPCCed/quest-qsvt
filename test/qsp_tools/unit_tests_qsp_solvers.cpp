//
// Created by Erich Essmann on 14/07/2025.
//
#include <spdlog/spdlog.h>
#include <catch2/benchmark/catch_benchmark.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <numbers>
#include <random>

#include "formatter.hpp"
#include "polynomial.hpp"
#include "qsp_solver.hpp"

using namespace qsp_tools;
using namespace qsp_tools::solvers;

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

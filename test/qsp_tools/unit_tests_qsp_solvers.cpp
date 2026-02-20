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

TEST_CASE("NLFT solver rejects Laurent inputs with negative support",
          "[unit][qsp_solver][invalid]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	Eigen::VectorX<Scalar> coeffs(2);
	coeffs << Scalar{0.0, 0.0}, Scalar{0.95, 0.0};
	polynomial::Laurent<Scalar> non_analytic{coeffs, -1};
	auto res = solver.find_phases(non_analytic);
	REQUIRE_FALSE(res.has_value());
	REQUIRE(res.error() == QSPError::InvalidPolynomial);
}

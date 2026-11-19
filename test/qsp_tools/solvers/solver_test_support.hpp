#pragma once

#include <qsp_solver.hpp>

#include <Eigen/Core>

#include <complex>
#include <span>
#include <vector>

#include "polynomial.hpp"

namespace test::qsp_solvers {

using Real = double;
using Scalar = std::complex<Real>;
using Options = qsp_tools::solvers::PipelineOptions<Real>;
using Result = qsp_tools::solvers::PipelineResult<Real>;
using ControlResult = qsp_tools::solvers::
		PipelineResult<Real, qsp_tools::solvers::PipelineRoute::controls>;
using Monomial = qsp_tools::polynomial::Monomial<Scalar>;
using Chebyshev = qsp_tools::polynomial::Chebyshev<Scalar>;
using Laurent = qsp_tools::polynomial::Laurent<Scalar>;

[[nodiscard]] auto run_phase(Monomial polynomial, Options options = {})
		-> Result;

[[nodiscard]] auto run_phase(Chebyshev polynomial, Options options = {})
		-> Result;

[[nodiscard]] auto run_control(Laurent polynomial, Options options = {})
		-> ControlResult;

[[nodiscard]] auto phase_outcome(
		qsp_tools::solvers::PhaseSynthesisResult<Real> const& report)
		-> qsp_tools::solvers::NumericalPhaseResult<Real> const*;

[[nodiscard]] auto control_outcome(
		qsp_tools::solvers::ControlSynthesisResult<Real> const& report)
		-> qsp_tools::solvers::NumericalControlResult<Real> const*;

[[nodiscard]] auto wx_signal(Real x) -> Eigen::Matrix2cd;

[[nodiscard]] auto eval_qsp_sequence(std::span<Real const> phases,
                                     Eigen::Matrix2cd const& signal)
		-> Eigen::Matrix2cd;

[[nodiscard]] auto eval_gqsp_sequence(
		std::vector<Eigen::Matrix2cd> const& controls,
		Scalar z) -> Eigen::Matrix2cd;

[[nodiscard]] auto eval_real_poly(Monomial const& polynomial, Real x) -> Real;

[[nodiscard]] auto monomial_poly(std::vector<Real> const& coefficients)
		-> Monomial;

[[nodiscard]] auto chebyshev_poly(std::span<Real const> coefficients)
		-> Chebyshev;

}  // namespace test::qsp_solvers

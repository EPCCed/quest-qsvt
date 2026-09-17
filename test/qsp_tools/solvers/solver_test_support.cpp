#include "solver_test_support.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <utility>
#include <variant>

namespace test::qsp_solvers {

auto phase_outcome(qsp_tools::solvers::PipelineReport<Real> const& report)
		-> qsp_tools::solvers::PhasePipelineOutcome<Real> const* {
	return std::get_if<qsp_tools::solvers::PhasePipelineOutcome<Real>>(
			&report.outcome());
}

auto control_outcome(qsp_tools::solvers::PipelineReport<Real> const& report)
		-> qsp_tools::solvers::ControlPipelineOutcome<Real> const* {
	return std::get_if<qsp_tools::solvers::ControlPipelineOutcome<Real>>(
			&report.outcome());
}

namespace {

[[nodiscard]] auto z_phase(Real phase) -> Eigen::Matrix2cd {
	return (Eigen::Matrix2cd{} << std::exp(Scalar{0.0, phase}), 0.0, 0.0,
	        std::exp(Scalar{0.0, -phase}))
	    .finished();
}

[[nodiscard]] auto analytic_signal(Scalar z) -> Eigen::Matrix2cd {
	return (Eigen::Matrix2cd{} << z, 0.0, 0.0, 1.0).finished();
}

}  // namespace

auto wx_signal(Real x) -> Eigen::Matrix2cd {
	auto const sine = std::sqrt(std::max(0.0, 1.0 - x * x));
	return (Eigen::Matrix2cd{} << x, Scalar{0.0, sine}, Scalar{0.0, sine}, x)
	    .finished();
}

auto eval_qsp_sequence(std::span<Real const> phases,
                       Eigen::Matrix2cd const& signal) -> Eigen::Matrix2cd {
	auto sequence = z_phase(phases.front());
	for (std::size_t index = 1; index < phases.size(); ++index) {
		sequence = sequence * signal * z_phase(phases[index]);
	}
	return sequence;
}

auto eval_gqsp_sequence(std::vector<Eigen::Matrix2cd> const& controls, Scalar z)
		-> Eigen::Matrix2cd {
	auto sequence = controls.front();
	for (std::size_t index = 1; index < controls.size(); ++index) {
		sequence = sequence * analytic_signal(z) * controls[index];
	}
	return sequence;
}

auto eval_real_poly(Monomial const& polynomial, Real x) -> Real {
	return std::real(polynomial.evaluate(x));
}

auto monomial_poly(std::vector<Real> const& coefficients) -> Monomial {
	Eigen::VectorX<Scalar> values = Eigen::VectorX<Scalar>::Zero(
			static_cast<Eigen::Index>(coefficients.size()));
	for (std::size_t index = 0; index < coefficients.size(); ++index) {
		values(static_cast<Eigen::Index>(index)) = Scalar{coefficients[index], 0.0};
	}
	return Monomial{std::move(values), 0};
}

auto chebyshev_poly(std::span<Real const> coefficients) -> Chebyshev {
	auto const mapped = Eigen::Map<Eigen::VectorXd const>{
			coefficients.data(), static_cast<Eigen::Index>(coefficients.size())};
	return Chebyshev{mapped.cast<Scalar>(), 0};
}

}  // namespace test::qsp_solvers

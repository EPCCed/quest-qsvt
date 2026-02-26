//
// Unified QSP phase solvers and utilities.
//
#pragma once

#include "config/eigen.hpp"

#include <complex>
#include <expected>
#include <memory>
#include <numbers>
#include <optional>
#include <numeric>
#include <string>
#include <vector>

#include <fmt/format.h>
#include <fmt/os.h>
#include <fmt/std.h>
#include <autodiff/forward/dual.hpp>

#include "qsp_utils.hpp"

namespace qsp_tools::solvers {

/**
 * @file qsp_solver.hpp
 * @brief Interfaces and implementations for Quantum Signal Processing (QSP)
 *        phase finding and polynomial approximation.
 *
 * Provides:
 * - Parameter struct and result types for QSP phase solving.
 * - CRTP-style interface `QSPSolverInterface` with helpers:
 *   - `find_phases(...)` for extracting phases from a polynomial.
 *   - `approximate(...)` for Chebyshev minimax approximation (Remez) to build
 *     a target polynomial from a function.
 * - NLFT-based solver `NLFTSolver` that constructs phases via Weiss
 *   autocompletion and nonlinear Laurent Fourier Transform inversion.
 */

// QSP parameters
/**
 * @brief Configuration parameters for QSP phase solvers.
 */
template <floating_point Real>
struct QSPParams {
	Real tolerance = Real(1e-12);
	int max_iterations = 1000;
	bool verbose = false;
};

/**
 * @brief Phases produced by a QSP solver and the global phase λ.
 *
 * Field semantics follow the NLFT/GQSP convention used in arXiv:2503.03026:
 * - `theta[k]`: Z-phase sequence
 * - `psi[k]`: X-rotation sequence
 * - `lambda`: initial Z phase
 *
 * When consumed by `qsvt_tools::apply_gqsvt` (which expects `R(θ_x, φ_z, λ)`),
 * the mapping is `(θ_x, φ_z) = (psi, theta)`.
 */
template <floating_point Real>
struct QSPPhases {
	std::vector<Real> theta;
	std::vector<Real> psi;
	Real lambda;
};

/**
 * @brief Error categories for QSP phase solving and preprocessing.
 */
enum class QSPError : uint8_t {
	ConvergenceFailure,
	InvalidPolynomial,
	InvalidPolynomialBasisConversion,
	InvalidPolynomialNonContractive,
	NumericalInstability,
	UnknownError
};

template <typename Real>
using QSPResult = std::expected<QSPPhases<Real>, QSPError>;

/**
 * @brief Export NLFT-derived GQSP phases to the MW/2308 convention.
 *
 * The solver returns phase triples in the convention aligned with the NLFT
 * reconstruction formulas (cf. arXiv:2503.03026). This helper converts that
 * triple into the arXiv:2308.01501 (MW) parameterization:
 * - output.theta := MW theta list
 * - output.psi   := MW phi list
 * - output.lambda := MW lambda
 *
 * Returns nullopt when the input vectors are empty or size-mismatched.
 */
template <floating_point Real>
auto export_mw_gqsp(QSPPhases<Real> const& phases) -> std::optional<QSPPhases<Real>> {
	if (phases.theta.empty() || phases.theta.size() != phases.psi.size()) {
		return std::nullopt;
	}

	auto const n = phases.psi.size() - 1;
	auto const pi = std::numbers::pi_v<Real>;
	auto const alpha =
			-phases.lambda -
			std::accumulate(phases.theta.begin(), phases.theta.end(), Real{0}) -
			static_cast<Real>(n + 1) * pi;

	std::vector<Real> mw_theta = phases.psi;
	std::vector<Real> mw_phi(n + 1, Real{0});
	mw_phi[0] = Real{2} * phases.lambda - pi / Real{2} + alpha;
	for (std::size_t k = 1; k <= n; ++k) {
		mw_phi[k] = Real{2} * phases.theta[k - 1] - pi;
	}

	auto const mw_lambda =
			Real{2} * phases.theta[n] - pi / Real{2} + alpha;
	return QSPPhases<Real>{
			.theta = std::move(mw_theta),
			.psi = std::move(mw_phi),
			.lambda = mw_lambda,
	};
}

namespace details {
/**
 * @brief Map NLFT layer errors to QSP-level errors.
 */
auto promote_error(nlft::NLFTError err) -> QSPError;

}  // namespace details

/**
 * @brief CRTP interface exposing common QSP solver utilities.
 *
 * Deriving solvers implement `find_phases_impl(poly, alpha, params)` and gain
 * a stable public wrapper `find_phases`. The helper `approximate` provides a
 * Chebyshev Remez minimax fit to construct target polynomials from functions.
 *
 * @tparam Scalar Real or complex scalar type associated with the solver.
 */
template <typename Scalar>
class QSPSolverInterface {
	using real_type = real_t<Scalar>;

 public:
	/**
	 * @brief Find QSP phases for a target polynomial.
	 *
	 * Calls the derived class implementation. The optional `alpha` shifts the
	 * global phase and last θ by \f$\alpha/2\f$ to support constrained sequences.
	 */
	template <typename Self, typename Poly>
	auto find_phases(this Self const& self,
	                 Poly const& poly,
	                 real_type alpha = 0.0,
	                 QSPParams<real_type> params = {}) -> QSPResult<real_type> {
		return self.find_phases_impl(poly, alpha, params);
	}

	/**
	 * @brief Chebyshev minimax approximation of a function on [a, b].
	 *
	 * Uses a Remez exchange to produce degree-`degree` Chebyshev coefficients,
	 * returning a `polynomial::Chebyshev<Real>` on success. Requires `fun` to be
	 * invocable with both Real and autodiff dual to enable derivative-based
	 * critical point finding.
	 */
	template <typename Func>
		requires requires(Func fun, double x, autodiff::dual xi) {
			fun(x);
			fun(xi);
		}
	auto approximate(Func fun,
	                 int degree,
	                 real_type a = -1,
	                 real_type b = 1,
	                 QSPParams<real_type> params = {})
			-> std::optional<polynomial::Chebyshev<real_type>> {
		auto rem_config =
				remez::RemezParams<real_type>{.tolerance = params.tolerance,
		                                  .abs_tolerance = params.tolerance,
		                                  .max_iterations = params.max_iterations,
		                                  .verbose = params.verbose};
		return remez::remez_approximation(fun, a, b, degree, rem_config)
		    .and_then([](auto&& res) {
					auto& coeffs = res.coefficients;
					return polynomial::Chebyshev<real_type>{coeffs};
				});
	}
};

/**
 * @brief NLFT-based QSP solver using Weiss completion + inverse NLFT.
 *
 * Pipeline:
 * 1. Convert target polynomial to Laurent basis and normalize support so the
 *    minimum Laurent order is zero (WLOG shift by a monomial factor).
 * 2. Weiss completion to solve for \f$A\f$ given \f$B\f$ with
 * \f$\left\|B\right\|_{\infty} < 1\f$ on the unit disc.
 * 3. Inverse NLFT to recover reflection coefficients \f$\gamma_k\f$.
 * 4. Compute phases from \f$\gamma\f$ via \f$\psi_k = − \frac{1}{2} \atan2(\Re
 * \gamma_k, \Im \gamma_k)\f$ and then
 *    \f$\theta_k = \psi_{k+1} − \psi_k, \phi_k = atan(Im[\gamma_k e^{−2i
 * \psi_k}])\f$. Applies optional
 *    \f$\alpha\f$-phase adjustment to \f$\lambda\f$ and final \f$theta\f$.
 */
template <typename Scalar>
class NLFTSolver : public QSPSolverInterface<Scalar> {
	using real_type = real_t<Scalar>;
	using complex_type = std::complex<real_type>;
	friend QSPSolverInterface<Scalar>;

	/**
	 * @brief Implementation of phase extraction for a target polynomial.
	 *
	 * @param poly   Target polynomial (any supported basis; converts to Laurent).
	 * @param alpha  Optional phase offset applied as \f$\frac{\alpha}{2}\f$ to
	 * \f$\lambda\f$ and last \f$\theta\f$.
	 * @param params Tolerances and iteration caps for Weiss and NLFT steps.
	 * @return On success, `{theta, psi, lambda}`; otherwise a `QSPError`.
	 */
	template <typename Poly>
	auto find_phases_impl(Poly const& poly,
	                      real_type alpha = 0.0,
	                      QSPParams<real_type> params = {}) const
			-> QSPResult<real_type> {
		namespace views = ranges::views;

			auto laurent_poly_res =
					poly.template convert_to<polynomial::Basis::Laurent>();
			if (!laurent_poly_res) {
				return std::unexpected(QSPError::InvalidPolynomialBasisConversion);
			}

			// WLOG normalization from the paper: shift support so min degree is 0.
			// If B(z) has minimum degree m, replace B with z^{-m} B.
			auto poly_b = laurent_poly_res.value();
			if (int const offset = poly_b.offset(); offset != 0) {
				poly_b.shift(-offset);
			}

			weiss::WeissConfig w_conf{.max_iterations = params.max_iterations,
			                          .verbose = params.verbose};
			auto weiss_res = weiss::completion(poly_b, params.tolerance, w_conf);
			if (!weiss_res) {
				switch (weiss_res.error()) {
					case weiss::WeissError::InvalidPolynomial:
						return std::unexpected(QSPError::InvalidPolynomialNonContractive);
					case weiss::WeissError::SupNormFailure:
						return std::unexpected(QSPError::NumericalInstability);
					case weiss::WeissError::NotConverged:
						return std::unexpected(QSPError::ConvergenceFailure);
				}
				return std::unexpected(QSPError::UnknownError);
			}
			auto poly_a = weiss_res.value();

			auto nlifft_res = nlft::inverse_transform(poly_a, poly_b);
			if (!nlifft_res) {
				return std::unexpected(details::promote_error(nlifft_res.error()));
			}
			auto& gamma_seq = nlifft_res.value();
			auto& gamma_vals = gamma_seq.gamma;

		auto compute_phi = [](Scalar const& f) static -> real_type {
			if (std::abs(f) < polynomial::machine_threshold<Scalar>()) {
				return real_type{0};
			} else if (std::abs(std::imag(f)) <
			           polynomial::machine_threshold<Scalar>()) {
				return -std::numbers::pi_v<real_type> / real_type{4};
			} else {
				return -std::atan2(std::real(f), std::imag(f)) / real_type{2};
			}
		};
		auto phi_vals = gamma_vals | views::transform(compute_phi);
		auto phi_ks = views::concat(views::drop(phi_vals, 1),
		                            views::single(compute_phi(0.0)));

		auto lamdba = phi_vals[0];
		std::vector<real_type> theta_vals =
				views::zip_with(
						[](real_type phi1, real_type phi0) { return phi1 - phi0; }, phi_ks,
						phi_vals) |
				ranges::to_vector;
		std::vector<real_type> const psi_vals =
				views::zip_with(
						[](Scalar Fk, real_type phik) -> real_type {
							return std::atan(
									std::imag(Fk * std::exp(complex_type{0, -2} * phik)));
						},
						gamma_vals, phi_vals) |
				ranges::to_vector;

		if (std::abs(alpha) > polynomial::machine_threshold<real_type>()) {
			lamdba += alpha / 2;
			theta_vals.back() += alpha / 2;
		}

		return QSPPhases<real_type>{std::move(theta_vals), std::move(psi_vals),
		                            lamdba};
	}
};
}  // namespace qsp_tools::solvers

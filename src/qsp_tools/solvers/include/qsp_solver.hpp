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
 * @brief Standard QSP angle sequence in the Wx convention.
 */
template <floating_point Real>
struct QSPAngleSequence {
	std::vector<Real> angles;
};

/**
 * @brief Exact single-qubit control sequence for generalized QSP/QSVT.
 *
 * Each matrix is an explicit control unitary on the signal qubit. For the
 * generalized-QSVT export, the final gate already includes the fixed
 * right-multiplication which moves the target polynomial from the upper-right
 * entry of Theorem 3.3 (arXiv:2505.12615) into the upper-left entry used by
 * GQET/GQSVT (arXiv:2312.00723).
 */
template <floating_point Real>
struct GQSPControlSequence {
	using complex_type = std::complex<Real>;
	using gate_type = Eigen::Matrix<complex_type, 2, 2>;

	std::vector<gate_type> gates;
};

/**
 * @brief Shared reflection-solve output for the NLFT pipeline.
 *
 * Stores the Laurent target \f$b(z)\f$, its Weiss completion \f$a(z)\f$, and
 * the inverse-NLFT reflection coefficients \f$\gamma_k\f$.
 */
template <floating_point Real>
struct NLFTReflectionSolution {
	using complex_type = std::complex<Real>;

	polynomial::Laurent<complex_type> a;
	polynomial::Laurent<complex_type> b;
	std::vector<complex_type> gamma;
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

template <typename Real>
using QSPAngleResult = std::expected<QSPAngleSequence<Real>, QSPError>;

template <typename Real>
using GQSPControlResult = std::expected<GQSPControlSequence<Real>, QSPError>;

template <typename Real>
using NLFTReflectionResult = std::expected<NLFTReflectionSolution<Real>, QSPError>;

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
	 * @brief Find legacy runtime-angle generalized-QSP phases for a target polynomial.
	 *
	 * This compatibility export is retained for callers that still want the
	 * repository's historical `(theta, psi, lambda)` generalized-angle triple.
	 * The mathematically preferred generalized path is
	 * `find_gqsp_control_gates(...)`, which exports the exact single-qubit
	 * control matrices obtained directly from the shared reflection solve.
	 *
	 * For a standard target polynomial `p(x)`, the generalized-QSVT/GQET
	 * construction first lifts `p` to the unit-circle GQSP polynomial `P(z)`
	 * formed from the same Chebyshev coefficients (arXiv:2312.00723, Eq. (C4)),
	 * then runs the shared reflection solve and converts that result into the
	 * runtime generalized-angle convention.
	 *
	 * The returned fields preserve the runtime `QSPPhases` semantics:
	 * `theta` is the Z-phase list and `psi` is the X-rotation list, so
	 * `(theta_x, phi_z) = (psi, theta)`.
	 */
	template <typename Self, typename Poly>
	auto find_gqsp_phases(this Self const& self,
	                      Poly const& poly,
	                      real_type alpha = 0.0,
	                      QSPParams<real_type> params = {}) -> QSPResult<real_type> {
		return self.find_gqsp_phases_impl(poly, alpha, params);
	}

	/**
	 * @brief Find native standard-QSP angles for a real definite-parity target.
	 *
	 * This additive API keeps `find_phases` backward compatible for the current
	 * GQSP-facing export while exposing the shared reflection-solve reduction to
	 * standard QSP.
	 */
	template <typename Self, typename Poly>
	auto find_qsp_angles(this Self const& self,
	                     Poly const& poly,
	                     QSPParams<real_type> params = {})
			-> QSPAngleResult<real_type> {
		return self.find_qsp_angles_impl(poly, params);
	}

	/**
	 * @brief Find exact generalized-QSVT control gates for a target polynomial.
	 *
	 * This follows arXiv:2505.12615, Theorem 3.3, then absorbs the fixed
	 * right-multiplication that places the target polynomial in the upper-left
	 * entry required by GQET/GQSVT in arXiv:2312.00723.
	 */
	template <typename Self, typename Poly>
	auto find_gqsp_control_gates(this Self const& self,
	                             Poly const& poly,
	                             QSPParams<real_type> params = {})
			-> GQSPControlResult<real_type> {
		return self.find_gqsp_control_gates_impl(poly, params);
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

	template <typename Poly>
	static auto solve_reflection_from_poly_impl(
			Poly const& poly,
			QSPParams<real_type> params = {}) -> NLFTReflectionResult<real_type> {
		auto laurent_poly_res =
				poly.template convert_to<polynomial::Basis::Laurent>();
		if (!laurent_poly_res) {
			return std::unexpected(QSPError::InvalidPolynomialBasisConversion);
		}
		return solve_reflection_from_laurent_impl(laurent_poly_res.value(), params);
	}

	static auto solve_reflection_from_laurent_impl(
			polynomial::Laurent<complex_type> laurent_target,
			QSPParams<real_type> params = {}) -> NLFTReflectionResult<real_type> {
		// WLOG normalization from the paper: shift support so min degree is 0.
		// If B(z) has minimum degree m, replace B with z^{-m} B.
		if (int const offset = laurent_target.offset(); offset != 0) {
			laurent_target.shift(-offset);
		}

		weiss::WeissConfig w_conf{.max_iterations = params.max_iterations,
		                          .verbose = params.verbose};
		auto weiss_res =
				weiss::completion(laurent_target, params.tolerance, w_conf);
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
		auto completion = weiss_res.value();

		auto nlifft_res = nlft::inverse_transform(completion, laurent_target);
		if (!nlifft_res) {
			return std::unexpected(details::promote_error(nlifft_res.error()));
		}

		auto& reflection_data = nlifft_res.value();
		return NLFTReflectionSolution<real_type>{
				.a = std::move(completion),
				.b = std::move(laurent_target),
				.gamma = std::move(reflection_data.gamma),
		};
	}

	static auto export_legacy_gqsp_from_reflection(
			NLFTReflectionSolution<real_type> const& reflection,
			real_type alpha = real_type{0}) -> QSPResult<real_type> {
		auto compute_phi = [](complex_type const& f) static -> real_type {
			if (std::abs(f) < polynomial::machine_threshold<complex_type>()) {
				return real_type{0};
			}
			if (std::abs(std::imag(f)) <
			    polynomial::machine_threshold<complex_type>()) {
				return -std::numbers::pi_v<real_type> / real_type{4};
			}
			return -std::atan2(std::real(f), std::imag(f)) / real_type{2};
		};

		auto const& gamma_vals = reflection.gamma;
		auto phi_vals = gamma_vals | ranges::views::transform(compute_phi);
		auto phi_ks = ranges::views::concat(
				ranges::views::drop(phi_vals, 1),
				ranges::views::single(compute_phi(complex_type{0.0, 0.0})));

		auto lambda = phi_vals[0];
		std::vector<real_type> theta_vals =
				ranges::views::zip_with(
						[](real_type phi1, real_type phi0) { return phi1 - phi0; },
						phi_ks, phi_vals) |
				ranges::to_vector;
		std::vector<real_type> const psi_vals =
				ranges::views::zip_with(
						[](complex_type Fk, real_type phik) -> real_type {
							return std::atan(std::imag(
									Fk * std::exp(complex_type{0.0, -2.0} * phik)));
						},
						gamma_vals, phi_vals) |
				ranges::to_vector;

		if (std::abs(alpha) > polynomial::machine_threshold<real_type>()) {
			lambda += alpha / real_type{2};
			theta_vals.back() += alpha / real_type{2};
		}

		return QSPPhases<real_type>{std::move(theta_vals), std::move(psi_vals),
		                            lambda};
	}

	template <typename Poly>
	static auto make_qsp_laurent_target(
			Poly const& poly,
			QSPParams<real_type> params = {})
			-> std::expected<polynomial::Laurent<complex_type>, QSPError> {
		auto cheb_res = poly.template convert_to<polynomial::Basis::Chebyshev>();
		if (!cheb_res) {
			return std::unexpected(QSPError::InvalidPolynomialBasisConversion);
		}

		auto cheb_poly = cheb_res.value().trimmed();
		auto const coeff_tol =
				std::max<real_type>(params.tolerance * real_type{100}, real_type{1e-9});

		std::optional<int> parity;
		for (int degree = 0; degree < cheb_poly.size(); ++degree) {
			auto const coeff = cheb_poly.coeffs_dense()(degree);
			if (std::abs(std::imag(coeff)) > coeff_tol) {
				return std::unexpected(QSPError::InvalidPolynomial);
			}
			if (std::abs(coeff) <= coeff_tol) {
				continue;
			}
			int const degree_parity = degree & 1;
			if (!parity) {
				parity = degree_parity;
				continue;
			}
			if (*parity != degree_parity) {
				return std::unexpected(QSPError::InvalidPolynomial);
			}
		}

		int const degree = cheb_poly.size() - 1;
		Eigen::VectorX<complex_type> laurent_coeffs =
				Eigen::VectorX<complex_type>::Zero(degree + 1);
		for (int k = 0; k <= degree; ++k) {
			complex_type const coeff = cheb_poly.coeffs_dense()(k);
			complex_type const half = coeff / complex_type{2};
			int const upper = (degree + k) / 2;
			int const lower = (degree - k) / 2;
			laurent_coeffs(upper) += half;
			laurent_coeffs(lower) += half;
		}

		// The correspondence uses z = e^{2 i theta}, so e^{i n theta} T_k(cos theta)
		// contributes z^{(n+k)/2} and z^{(n-k)/2}, not z^{n+k} / z^{n-k}.
		polynomial::Laurent<complex_type> laurent_target{laurent_coeffs, 0};
		laurent_target = laurent_target.trimmed();
		return laurent_target;
	}

	template <typename Poly>
	static auto make_gqsp_analytic_target(
			Poly const& poly,
			QSPParams<real_type> params = {})
			-> std::expected<polynomial::Monomial<complex_type>, QSPError> {
		(void)params;
		auto cheb_res = poly.template convert_to<polynomial::Basis::Chebyshev>();
		if (!cheb_res) {
			return std::unexpected(QSPError::InvalidPolynomialBasisConversion);
		}

		auto cheb_poly = cheb_res.value().trimmed();
		return polynomial::Monomial<complex_type>{cheb_poly.coeffs_dense(), 0};
	}

	static auto export_qsp_angles_from_reflection(
			NLFTReflectionSolution<real_type> const& reflection,
			QSPParams<real_type> params = {}) -> QSPAngleResult<real_type> {
		auto const coeff_tol =
				std::max<real_type>(params.tolerance * real_type{100}, real_type{1e-9});

		std::vector<real_type> angles;
		angles.reserve(reflection.gamma.size());
		for (auto const& gamma_k : reflection.gamma) {
			if (std::abs(std::imag(gamma_k)) > coeff_tol) {
				return std::unexpected(QSPError::InvalidPolynomial);
			}
			angles.push_back(std::atan(std::real(gamma_k)));
		}
		return QSPAngleSequence<real_type>{std::move(angles)};
	}

	static auto raw_gqsp_gate(real_type psi, real_type phi)
			-> Eigen::Matrix<complex_type, 2, 2> {
		complex_type const imag{real_type{0}, real_type{1}};
		auto const c = std::cos(psi);
		auto const s = std::sin(psi);
		return (Eigen::Matrix<complex_type, 2, 2>{}
		        << c, std::exp(imag * phi) * s,
		            -std::exp(-imag * phi) * s, c)
				.finished();
	}

	static auto export_gqsp_controls_from_reflection(
			NLFTReflectionSolution<real_type> const& reflection)
			-> GQSPControlResult<real_type> {
		using gate_type = typename GQSPControlSequence<real_type>::gate_type;

		std::vector<gate_type> gates;
		gates.reserve(reflection.gamma.size());
		for (auto const& gamma_k : reflection.gamma) {
			gates.push_back(
					raw_gqsp_gate(std::atan(std::abs(gamma_k)), std::arg(gamma_k)));
		}
		if (gates.empty()) {
			return std::unexpected(QSPError::InvalidPolynomial);
		}

		// Theorem 3.3 places the target polynomial in the upper-right entry of the
		// raw GQSP sequence. Multiply the final control from the right by
		// K = [[0, -1], [1, 0]] so the resulting sequence targets the upper-left
		// entry, which is the convention used by GQET/GQSVT.
		gate_type const K =
				(gate_type{} << complex_type{0.0, 0.0}, complex_type{-1.0, 0.0},
				 complex_type{1.0, 0.0}, complex_type{0.0, 0.0})
						.finished();
		gates.back() = (gates.back() * K).eval();

		return GQSPControlSequence<real_type>{std::move(gates)};
	}

	static auto export_native_gqsp_from_reflection(
			NLFTReflectionSolution<real_type> const& reflection,
			real_type alpha = real_type{0}) -> QSPResult<real_type> {
		std::vector<real_type> phi;
		std::vector<real_type> psi;
		phi.reserve(reflection.gamma.size());
		psi.reserve(reflection.gamma.size());

		for (auto const& gamma_k : reflection.gamma) {
			phi.push_back(std::arg(gamma_k));
			psi.push_back(std::atan(std::abs(gamma_k)));
		}

		return QSPPhases<real_type>{
				.theta = std::move(phi),
				.psi = std::move(psi),
				.lambda = alpha,
		};
	}

	static auto export_runtime_gqsp_from_native(
			QSPPhases<real_type> const& native_phases,
			real_type alpha = real_type{0}) -> QSPResult<real_type> {
		if (native_phases.theta.empty() ||
		    native_phases.theta.size() != native_phases.psi.size()) {
			return std::unexpected(QSPError::InvalidPolynomial);
		}

		auto const count = native_phases.theta.size();
		auto const pi = std::numbers::pi_v<real_type>;

		std::vector<real_type> phi_z(count, real_type{0});
		phi_z[0] = native_phases.theta[0] + pi;
		for (std::size_t k = 1; k < count; ++k) {
			phi_z[k] =
					native_phases.theta[k] - native_phases.theta[k - 1] + pi;
		}

		return QSPPhases<real_type>{
				.theta = std::move(phi_z),
				.psi = native_phases.psi,
				.lambda = static_cast<real_type>(count) * pi -
				          native_phases.theta.back() + alpha,
		};
	}

 public:
	/**
	 * @brief Run the shared NLFT reflection solve for a target polynomial.
	 *
	 * Converts the target to Laurent form, applies Weiss completion, and
	 * recovers the reflection coefficients with inverse NLFT.
	 */
	template <typename Poly>
	auto solve_reflection(Poly const& poly,
	                      QSPParams<real_type> params = {}) const
			-> NLFTReflectionResult<real_type> {
		return solve_reflection_from_poly_impl(poly, params);
	}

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
		auto reflection = solve_reflection_from_poly_impl(poly, params);
		if (!reflection) {
			return std::unexpected(reflection.error());
		}
		return export_legacy_gqsp_from_reflection(reflection.value(), alpha);
	}

	template <typename Poly>
	auto find_qsp_angles_impl(Poly const& poly,
	                          QSPParams<real_type> params = {}) const
			-> QSPAngleResult<real_type> {
		auto laurent_target = make_qsp_laurent_target(poly, params);
		if (!laurent_target) {
			return std::unexpected(laurent_target.error());
		}
		auto reflection =
				solve_reflection_from_laurent_impl(laurent_target.value(), params);
		if (!reflection) {
			return std::unexpected(reflection.error());
		}
		return export_qsp_angles_from_reflection(reflection.value(), params);
	}

	template <typename Poly>
	auto find_gqsp_control_gates_impl(Poly const& poly,
	                                  QSPParams<real_type> params = {}) const
			-> GQSPControlResult<real_type> {
		if constexpr (Poly::basis_v == polynomial::Basis::Laurent) {
			auto reflection = solve_reflection_from_poly_impl(poly, params);
			if (!reflection) {
				return std::unexpected(reflection.error());
			}
			return export_gqsp_controls_from_reflection(reflection.value());
		} else {
			auto analytic_target = make_gqsp_analytic_target(poly, params);
			if (!analytic_target) {
				return std::unexpected(analytic_target.error());
			}
			auto reflection =
					solve_reflection_from_poly_impl(analytic_target.value(), params);
			if (!reflection) {
				return std::unexpected(reflection.error());
			}
			return export_gqsp_controls_from_reflection(reflection.value());
		}
	}

	template <typename Poly>
	auto find_gqsp_phases_impl(Poly const& poly,
	                           real_type alpha = 0.0,
	                           QSPParams<real_type> params = {}) const
			-> QSPResult<real_type> {
		if constexpr (Poly::basis_v == polynomial::Basis::Laurent) {
			auto reflection = solve_reflection_from_poly_impl(poly, params);
			if (!reflection) {
				return std::unexpected(reflection.error());
			}
			auto native_phases =
					export_native_gqsp_from_reflection(reflection.value());
			if (!native_phases) {
				return std::unexpected(native_phases.error());
			}
			return export_runtime_gqsp_from_native(native_phases.value(), alpha);
		} else {
			auto analytic_target = make_gqsp_analytic_target(poly, params);
			if (!analytic_target) {
				return std::unexpected(analytic_target.error());
			}
			auto reflection =
					solve_reflection_from_poly_impl(analytic_target.value(), params);
			if (!reflection) {
				return std::unexpected(reflection.error());
			}
			auto native_phases =
					export_native_gqsp_from_reflection(reflection.value());
			if (!native_phases) {
				return std::unexpected(native_phases.error());
			}
			return export_runtime_gqsp_from_native(native_phases.value(), alpha);
		}
	}
};
}  // namespace qsp_tools::solvers

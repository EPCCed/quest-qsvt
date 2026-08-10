//
// Unified QSP phase solvers and utilities.
//
#pragma once

#include "config/eigen.hpp"
#include "qsp_phase_convention.hpp"

#include <cmath>
#include <complex>
#include <expected>
#include <memory>
#include <numbers>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <utility>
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
 * - CRTP-style interface `QSPSolverInterface` with helpers for:
 *   - `find_qsp_angles(...)` in the classic `Wx` convention
 *   - `find_gqsp_control_gates(...)` for exact generalized control matrices
 *   - `approximate(...)` for Chebyshev minimax approximation (Remez)
 * - NLFT-based solver `NLFTSolver` that constructs angles or exact controls
 *   via Weiss autocompletion and nonlinear Laurent Fourier Transform inversion.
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
	InvalidParameters,
	InvalidPolynomial,
	InvalidPolynomialBasisConversion,
	InvalidPolynomialNonContractive,
	NumericalInstability,
	UnknownError
};

template <typename Real>
using QSPAngleResult = std::expected<WxSymmetricPhases<Real>, QSPError>;

template <typename Real>
using GQSPControlResult = std::expected<GQSPControlSequence<Real>, QSPError>;

template <typename Real>
using NLFTReflectionResult =
		std::expected<NLFTReflectionSolution<Real>, QSPError>;

namespace details {
/**
 * @brief Fixed right-multiplying gate that moves the GQSP target to (0,0).
 */
template <floating_point Real>
auto target_upper_left_gate() -> typename GQSPControlSequence<Real>::gate_type {
	using complex_type = typename GQSPControlSequence<Real>::complex_type;
	using gate_type = typename GQSPControlSequence<Real>::gate_type;
	return (gate_type{} << complex_type{Real{0}, Real{0}},
	        complex_type{Real{-1}, Real{0}}, complex_type{Real{1}, Real{0}},
	        complex_type{Real{0}, Real{0}})
	    .finished();
}

/**
 * @brief Map NLFT layer errors to QSP-level errors.
 */
auto promote_error(nlft::NLFTError err) -> QSPError;

}  // namespace details

/**
 * @brief Build exact paper-native generalized control gates from `psi`/`phi`.
 *
 * Constructs the raw single-qubit controls from Eq. (12) of
 * arXiv:2505.12615, then optionally applies the fixed final right-multiplying
 * `K` gate that moves the target entry to the upper-left block used by
 * GQSVT/GQET.
 *
 * Returns nullopt when the input vectors are empty or size-mismatched.
 */
template <floating_point Real>
auto make_gqsp_control_sequence(std::span<Real const> psi,
                                std::span<Real const> phi,
                                bool target_upper_left = true)
		-> std::optional<GQSPControlSequence<Real>> {
	if (psi.empty() || psi.size() != phi.size()) {
		return std::nullopt;
	}

	using complex_type = std::complex<Real>;
	using gate_type = typename GQSPControlSequence<Real>::gate_type;

	std::vector<gate_type> gates;
	gates.reserve(psi.size());

	complex_type const imag{Real{0}, Real{1}};
	for (std::size_t idx = 0; idx < psi.size(); ++idx) {
		auto const c = std::cos(psi[idx]);
		auto const s = std::sin(psi[idx]);
		complex_type const phase = std::exp(imag * phi[idx]);
		gates.push_back(
				(gate_type{} << c, phase * s, -std::conj(phase) * s, c).finished());
	}

	if (target_upper_left) {
		gates.back() =
				(gates.back() * details::target_upper_left_gate<Real>()).eval();
	}

	return GQSPControlSequence<Real>{std::move(gates)};
}

/**
 * @brief CRTP interface exposing common QSP solver utilities.
 *
 * Deriving solvers implement classic-angle and generalized-control exports.
 * The helper `approximate` provides a Chebyshev Remez minimax fit to construct
 * target polynomials from functions.
 *
 * @tparam Scalar Real or complex scalar type associated with the solver.
 */
template <typename Scalar>
class QSPSolverInterface {
	using real_type = real_t<Scalar>;

 public:
	/**
	 * @brief Find native standard-QSP angles for a real definite-parity target.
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
	 * entry required by GQET/GQSVT in arXiv:2312.00723. Laurent inputs are
	 * treated as analytic GQSP targets Q(z): negative powers are rejected rather
	 * than silently applying the inverse-NLFT monomial shift.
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
		return remez::remez_approximation(fun, degree, a, b, rem_config)
		    .and_then(
						[](auto&& res) -> std::optional<polynomial::Chebyshev<real_type>> {
							if (!res.converged || !res.critical_point_search_complete) {
								return std::nullopt;
							}
							return polynomial::Chebyshev<real_type>{res.coefficients};
						});
	}
};

/**
 * @brief NLFT-based QSP solver using Weiss completion + inverse NLFT.
 *
 * Pipeline:
 * 1. Convert target polynomial to Laurent basis. `solve_reflection` applies
 *    the inverse-NLFT WLOG support shift. `find_gqsp_control_gates` preserves
 *    analytic Laurent targets by rejecting negative powers and padding
 *    positive offsets to offset zero.
 * 2. Weiss completion to solve for \f$A\f$ given \f$B\f$ with
 * \f$\left\|B\right\|_{\infty} < 1\f$ on the unit disc.
 * 3. Inverse NLFT to recover reflection coefficients \f$\gamma_k\f$.
 * 4. Export either:
 *    - classic `Wx` angles for real definite-parity targets, or
 *    - exact generalized control gates using \f$\psi_k = \atan(|\gamma_k|)\f$
 *      and \f$\phi_k = \arg(\gamma_k)\f$, followed by the fixed final
 *      right-multiplication that moves the target entry to the upper-left
 *      GQSVT/GQET convention.
 */
template <typename Scalar>
class NLFTSolver : public QSPSolverInterface<Scalar> {
	using real_type = real_t<Scalar>;
	using complex_type = std::complex<real_type>;
	friend QSPSolverInterface<Scalar>;

	struct GQSPAngles {
		std::vector<real_type> psi;
		std::vector<real_type> phi;
	};

	static auto finite(real_type const& value) -> bool {
		using std::isfinite;
		return isfinite(value);
	}

	static auto validate_params(QSPParams<real_type> const& params)
			-> std::expected<void, QSPError> {
		if (!finite(params.tolerance) || params.tolerance <= real_type{0} ||
		    params.max_iterations <= 0) {
			return std::unexpected(QSPError::InvalidParameters);
		}
		return {};
	}

	template <typename Poly>
	static auto has_only_finite_coefficients(Poly const& poly) -> bool {
		return poly.coeffs_dense().allFinite();
	}

	template <typename Poly>
	static auto solve_reflection_from_poly_impl(Poly const& poly,
	                                            QSPParams<real_type> params = {})
			-> NLFTReflectionResult<real_type> {
		if (!has_only_finite_coefficients(poly)) {
			return std::unexpected(QSPError::InvalidPolynomial);
		}
		auto laurent_poly_res =
				poly.template convert_to<polynomial::Basis::Laurent>();
		if (!laurent_poly_res) {
			return std::unexpected(QSPError::InvalidPolynomialBasisConversion);
		}
		if (!has_only_finite_coefficients(laurent_poly_res.value())) {
			return std::unexpected(QSPError::InvalidPolynomial);
		}
		return solve_reflection_from_laurent_impl(laurent_poly_res.value(), params);
	}

	static auto solve_reflection_from_laurent_impl(
			polynomial::Laurent<complex_type> laurent_target,
			QSPParams<real_type> params = {}) -> NLFTReflectionResult<real_type> {
		if (!has_only_finite_coefficients(laurent_target)) {
			return std::unexpected(QSPError::InvalidPolynomial);
		}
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

	template <typename LaurentScalar>
	static auto make_gqsp_laurent_target(
			polynomial::Laurent<LaurentScalar> laurent_target)
			-> std::expected<polynomial::Laurent<complex_type>, QSPError> {
		if (!has_only_finite_coefficients(laurent_target)) {
			return std::unexpected(QSPError::InvalidPolynomial);
		}
		laurent_target = laurent_target.trimmed();
		if (laurent_target.size() == 0) {
			return polynomial::Laurent<complex_type>{
					Eigen::VectorX<complex_type>::Zero(1), 0};
		}
		if (laurent_target.offset() < 0) {
			return std::unexpected(QSPError::InvalidPolynomial);
		}
		auto const target_coeffs =
				laurent_target.coeffs_dense().template cast<complex_type>();
		if (!target_coeffs.allFinite()) {
			return std::unexpected(QSPError::InvalidPolynomial);
		}
		if (laurent_target.offset() == 0) {
			return polynomial::Laurent<complex_type>{target_coeffs, 0};
		}

		Eigen::VectorX<complex_type> coeffs =
				Eigen::VectorX<complex_type>::Zero(static_cast<Eigen::Index>(
						laurent_target.offset() + laurent_target.size()));
		coeffs.segment(static_cast<Eigen::Index>(laurent_target.offset()),
		               static_cast<Eigen::Index>(laurent_target.size())) =
				target_coeffs;
		return polynomial::Laurent<complex_type>{std::move(coeffs), 0};
	}

	template <typename Poly>
	static auto is_zero_target(Poly const& poly, QSPParams<real_type> params = {})
			-> bool {
		return poly.support(params.tolerance).empty();
	}

	static auto make_zero_gqsp_controls() -> GQSPControlResult<real_type> {
		using gate_type = typename GQSPControlSequence<real_type>::gate_type;
		std::vector<gate_type> gates;
		gates.push_back(details::target_upper_left_gate<real_type>());
		return GQSPControlSequence<real_type>{std::move(gates)};
	}

	static auto make_gqsp_angles_from_gamma(std::span<complex_type const> gamma)
			-> GQSPAngles {
		GQSPAngles angles;
		angles.psi.reserve(gamma.size());
		angles.phi.reserve(gamma.size());
		for (auto const& gamma_k : gamma) {
			angles.psi.push_back(std::atan(std::abs(gamma_k)));
			angles.phi.push_back(std::arg(gamma_k));
		}
		return angles;
	}

	template <typename Poly>
	static auto make_qsp_laurent_target(Poly const& poly,
	                                    QSPParams<real_type> params = {})
			-> std::expected<polynomial::Laurent<complex_type>, QSPError> {
		if (!has_only_finite_coefficients(poly)) {
			return std::unexpected(QSPError::InvalidPolynomial);
		}
		auto cheb_res = poly.template convert_to<polynomial::Basis::Chebyshev>();
		if (!cheb_res) {
			return std::unexpected(QSPError::InvalidPolynomialBasisConversion);
		}

		auto cheb_poly = cheb_res.value().trimmed();
		if (!has_only_finite_coefficients(cheb_poly)) {
			return std::unexpected(QSPError::InvalidPolynomial);
		}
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

		// The correspondence uses z = e^{2 i theta}, so e^{i n theta} T_k(cos
		// theta) contributes z^{(n+k)/2} and z^{(n-k)/2}, not z^{n+k} / z^{n-k}.
		polynomial::Laurent<complex_type> laurent_target{laurent_coeffs, 0};
		laurent_target = laurent_target.trimmed();
		return laurent_target;
	}

	template <typename Poly>
	static auto make_gqsp_analytic_target(Poly const& poly,
	                                      QSPParams<real_type> params = {})
			-> std::expected<polynomial::Monomial<complex_type>, QSPError> {
		(void)params;
		if (!has_only_finite_coefficients(poly)) {
			return std::unexpected(QSPError::InvalidPolynomial);
		}
		auto cheb_res = poly.template convert_to<polynomial::Basis::Chebyshev>();
		if (!cheb_res) {
			return std::unexpected(QSPError::InvalidPolynomialBasisConversion);
		}

		auto cheb_poly = cheb_res.value().trimmed();
		if (!has_only_finite_coefficients(cheb_poly)) {
			return std::unexpected(QSPError::InvalidPolynomial);
		}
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
		auto phases = make_pyqsp_wx_symmetric_phases<real_type>(angles);
		if (!phases) {
			return std::unexpected(QSPError::NumericalInstability);
		}
		return *std::move(phases);
	}

	static auto controls_from_reflection(
			NLFTReflectionSolution<real_type> const& reflection)
			-> GQSPControlResult<real_type> {
		auto [psi, phi] = make_gqsp_angles_from_gamma(reflection.gamma);
		auto controls = make_gqsp_control_sequence<real_type>(psi, phi);
		if (!controls) {
			return std::unexpected(QSPError::InvalidPolynomial);
		}
		return *controls;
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
		if (auto valid = validate_params(params); !valid) {
			return std::unexpected(valid.error());
		}
		return solve_reflection_from_poly_impl(poly, params);
	}

	template <typename Poly>
	auto find_qsp_angles_impl(Poly const& poly,
	                          QSPParams<real_type> params = {}) const
			-> QSPAngleResult<real_type> {
		if (auto valid = validate_params(params); !valid) {
			return std::unexpected(valid.error());
		}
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
		if (auto valid = validate_params(params); !valid) {
			return std::unexpected(valid.error());
		}
		if constexpr (Poly::basis_v == polynomial::Basis::Laurent) {
			auto analytic_target = make_gqsp_laurent_target(poly);
			if (!analytic_target) {
				return std::unexpected(analytic_target.error());
			}
			if (is_zero_target(analytic_target.value(), params)) {
				return make_zero_gqsp_controls();
			}
			auto reflection =
					solve_reflection_from_laurent_impl(analytic_target.value(), params);
			if (!reflection) {
				return std::unexpected(reflection.error());
			}
			return controls_from_reflection(reflection.value());
		} else {
			auto analytic_target = make_gqsp_analytic_target(poly, params);
			if (!analytic_target) {
				return std::unexpected(analytic_target.error());
			}
			if (is_zero_target(analytic_target.value(), params)) {
				return make_zero_gqsp_controls();
			}
			auto reflection =
					solve_reflection_from_poly_impl(analytic_target.value(), params);
			if (!reflection) {
				return std::unexpected(reflection.error());
			}
			return controls_from_reflection(reflection.value());
		}
	}
};
}  // namespace qsp_tools::solvers

#pragma once

#include "json_reader.hpp"

#include <cmath>
#include <array>
#include <string_view>
#include <vector>

namespace utils::reader::json::defaults {

/**
 * @brief Identifier for the built-in inverse polynomial derived from
 * arXiv:2507.15537 (kappa=2, degree 15).
 */
inline constexpr std::string_view inverse_2507_15537_kappa2_degree15_id =
		"arxiv-2507.15537-kappa2-degree15-monomial-scaled";

/**
 * @brief Condition number used to derive the polynomial.
 */
inline constexpr double inverse_2507_15537_kappa = 2.0;

/**
 * @brief Polynomial degree.
 */
inline constexpr int inverse_2507_15537_degree = 15;

/**
 * @brief Shared safety scale for both classic QSP and generalized GQSP use.
 *
 * Unscaled coefficients are generated from `compute_opt.py` in the 2507.15537
 * source bundle for `poly(15, a=1/2)`. The value is chosen conservatively so
 * both the classic boundedness condition on `[-1, 1]` and the generalized
 * unit-circle bound `max_{|z|=1} |P(z)| < 1` hold for the paper's
 * `P(z) = \sum_n a_n z^n` lift.
 */
inline constexpr double inverse_2507_15537_safety_scale = 0.21;

/**
 * @brief Unscaled Chebyshev coefficients c_n for the degree-15 inverse fit.
 */
inline constexpr std::array<double, 16>
		inverse_2507_15537_unscaled_chebyshev_coefficients = {
				0.0,
				1.7325636022311666,
				0.0,
				-1.2245381477488153,
				0.0,
				0.7900164103091616,
				0.0,
				-0.4572490434288845,
				0.0,
				0.23154153832065397,
				0.0,
				-0.09848276248497777,
				0.0,
				0.03254213021242594,
				0.0,
				-0.006850974781568155,
		};

/**
 * @brief Scaled Chebyshev coefficients for reference.
 */
[[nodiscard]] inline auto inverse_2507_15537_scaled_chebyshev_coefficients()
		-> std::vector<double> {
	std::vector<double> coeffs;
	coeffs.reserve(inverse_2507_15537_unscaled_chebyshev_coefficients.size());
	for (double const value : inverse_2507_15537_unscaled_chebyshev_coefficients) {
		coeffs.push_back(value * inverse_2507_15537_safety_scale);
	}
	return coeffs;
}

/**
 * @brief Equivalent scaled monomial coefficients used by the NLFT solver path.
 *
 * These are obtained from the scaled Chebyshev polynomial by basis conversion.
 */
inline constexpr std::array<double, 16>
		inverse_2507_15537_scaled_monomial_coefficients = {
				0.0,                 3.412499989023575,
				0.0,                 -23.401875178367867,
				0.0,                 88.4953108247261,
				0.0,                 -202.0552854095719,
				0.0,                 285.6864705082396,
				0.0,                 -244.74093462876797,
				0.0,                 116.38545574522524,
				0.0,                 -23.571737872454655,
	};

/**
 * @brief Scaled monomial coefficients as a dynamic vector.
 */
[[nodiscard]] inline auto inverse_2507_15537_scaled_monomial_coefficients_vec()
		-> std::vector<double> {
	return std::vector<double>(
			inverse_2507_15537_scaled_monomial_coefficients.begin(),
			inverse_2507_15537_scaled_monomial_coefficients.end());
}

/**
 * @brief JSON-reader polynomial payload for the built-in inverse fit.
 */
[[nodiscard]] inline auto inverse_2507_15537_kappa2_degree15()
		-> utils::reader::json::Polynomial {
	utils::reader::json::Polynomial poly{};
	poly.coefficients = inverse_2507_15537_scaled_monomial_coefficients_vec();
	poly.basis = utils::reader::json::Basis::Monomial;
	poly.parameters = {};
	poly.minimum_order = 0;
	return poly;
}

/**
 * @brief Checks whether a payload matches the built-in inverse polynomial.
 */
[[nodiscard]] inline auto is_inverse_2507_15537_kappa2_degree15(
		utils::reader::json::Polynomial const& poly,
		double coefficient_tol = 1e-12) -> bool {
	if (poly.basis != utils::reader::json::Basis::Monomial) {
		return false;
	}
	if (poly.minimum_order != 0) {
		return false;
	}
	if (!poly.parameters.empty()) {
		return false;
	}
	if (poly.coefficients.size() !=
	    inverse_2507_15537_scaled_monomial_coefficients.size()) {
		return false;
	}
	for (std::size_t i = 0; i < poly.coefficients.size(); ++i) {
		if (std::abs(poly.coefficients[i] -
		             inverse_2507_15537_scaled_monomial_coefficients[i]) >
		    coefficient_tol) {
			return false;
		}
	}
	return true;
}

/**
 * @brief Precomputed GQSP phases for the built-in default inverse polynomial.
 *
 * These are used as a robust fallback if on-the-fly NLFT phase extraction
 * fails for the same payload.
 */
[[nodiscard]] inline auto inverse_2507_15537_kappa2_degree15_gqsp()
		-> utils::reader::json::GQSPPhaseAngles {
	utils::reader::json::GQSPPhaseAngles payload{};
	payload.theta = {
			0.0015672238948877121, -0.0078760972878275659,
			0.024708758790551261, -0.059557324558238672,
			0.11894605239738847, -0.20222242379537719, 0.2911130438889189,
			-0.34547734285801274, -0.34547734285801257, 0.2911130438889189,
			-0.20222242379537728, 0.11894605239738859, -0.059557324558238721,
			0.024708758790551285, -0.0078760972878276075, 1.5723635506897844,
	};
	payload.psi = {
			5.4460234930457961e-18, 3.6959145720644971e-18,
			2.5909119032476345e-18, 2.0229473404654214e-18,
			-2.4276932586004849e-17, -6.6837003495381497e-18,
			7.2119202587858838e-17, -1.1166913610986991e-16,
			3.7808772800141055e-18, 3.2770791192029564e-17,
			1.6371845499693037e-17, 2.1707956797782611e-16,
			-2.5265998614930846e-16, 1.0083261573280112e-15,
			2.8363885779383946e-17, 9.96591027708938e-16,
	};
	payload.lambda = -6.873420499808805e-19;
	payload.phi = {};
	return payload;
}

}  // namespace utils::reader::json::defaults

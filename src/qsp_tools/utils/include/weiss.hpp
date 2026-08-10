//
// Created by erich on 30/08/2025.
//
#pragma once

#include "config/eigen.hpp"

#include <concepts>
#include <expected>
#include <ranges>

#include <spdlog/spdlog.h>
#include <Eigen/Eigen>
#include <unsupported/Eigen/FFT>

#include "formatter.hpp"
#include "polynomial.hpp"

namespace qsp_tools::weiss {

/**
 * @file weiss.hpp
 * @brief Weiss (autocompletion) procedure for
 * constructing \f$A(z)\f$ from \f$B(z)\f$.
 *
 * Provides utilities to:
 * - Interpolate a
 * Laurent polynomial from values sampled on a circle via FFT
 *   demodulation
 * (`laurent_interpolation`).
 * - Compute the Weiss completion: given a Laurent
 * polynomial \f$B(z)\f$ with
 *   sufficiently small supremum norm on the unit disc,
 * find \f$A(z)\f$ such that
 *   \f$\left|A(z)\right|^2 + \left|B(z)\right|^2 \approx 1\f$ by iteratively
 * refining an analytic factor.
 *
 * The completion routine is used in NLFT-style
 * constructions to ensure the
 * pair (A, B) satisfies the unitarity constraint
 * on the unit circle.
 */

namespace details {
/**
 * @brief Map a contiguous C++ range to an Eigen vector (internal helper).

 */
template <typename Rng>
	requires(std::ranges::contiguous_range<Rng> &&
           (complex_number<std::ranges::range_value_t<Rng>> ||
            floating_point<std::ranges::range_value_t<Rng>>))
auto convert_to_eigen(Rng const& rng)
		-> Eigen::VectorX<std::ranges::range_value_t<Rng>> {
	using value_type = std::ranges::range_value_t<Rng>;
	using Vec = Eigen::VectorX<value_type>;
	Vec result = Eigen::Map<Vec>(std::to_address(std::ranges::begin(rng)),
	                             std::ranges::size(rng));
	return result;
}

}  // namespace details

template <complex_number Scalar>
/**
 * @brief Recover a Laurent polynomial from samples on \f$\rho·e^{i(\theta_{0} +
 * \frac{2\pi k}{N})}\f$.
 *
 * Interprets `points` as samples \f$y_k = f(\rho·e^{i(\theta_{0} + \frac{2\pi
 * k}{N})})\f$ of a Laurent polynomial f, performs an FFT to obtain Fourier
 * coefficients, rotates them so zero frequency is centered, and demodulates by
 * \f$\rho^k e^{ik\theta_{0}}\f$ to recover Laurent coefficients.
 *
 * @tparam Scalar Complex scalar type.
 * @param points  Vector of N complex samples ordered by increasing k.
 * @param rho     Radius ρ of the sampling circle (default 1).
 * @param theta0  Phase offset θ0 added to each angular sample (default 0).
 * @return Laurent polynomial f with offset −⌊N/2⌋ and N coefficients.
 */
auto laurent_interpolation(Eigen::VectorX<Scalar> const& points,
                           real_t<Scalar> const& rho = 1.0,
                           real_t<Scalar> const& theta0 = 0.0)
		-> polynomial::Laurent<Scalar> {
	using real_type = real_t<Scalar>;
	using complex_type = std::complex<real_type>;
	using Vec = Eigen::VectorX<Scalar>;

	Eigen::Index const N = points.rows();

	// Compute FFT
	Vec Y(N);
	Eigen::FFT<real_type> fft;
	fft.SetFlag(Eigen::FFT<real_type>::Unscaled);

	fft.fwd(Y, points);
	real_type const invN = real_type(1) / real_type(N);
	Y *= invN;

	// Shift the FFT coefficients to center zero frequency
	Eigen::VectorXcd shifted_coeffs = Y;
	auto half_N = static_cast<int>(N) / 2;

	std::rotate(shifted_coeffs.data(), shifted_coeffs.data() + half_N,
	            shifted_coeffs.data() + N);

	// Apply the demodulation (division by rho^k * exp(i*k*theta0))
	Eigen::VectorXcd demodulated_coeffs(N);
	for (auto k = -half_N; k < half_N; ++k) {
		// Calculate the corresponding exponent for demodulation
		complex_type const factor =
				std::pow(rho, k) * std::exp(complex_type(0.0, k * theta0));
		demodulated_coeffs[k + half_N] = shifted_coeffs[k + half_N] / factor;
	}

	return polynomial::Laurent<Scalar>{std::move(demodulated_coeffs), -half_N};
}

/**
 * @brief Error codes for Weiss completion.
 */
enum class WeissError : std::uint8_t {
	InvalidPolynomial,
	SupNormFailure,
	NotConverged
};

template <complex_number Scalar>
using WeissResult = std::expected<polynomial::Laurent<Scalar>, WeissError>;

/**
 * @brief Configuration of the Weiss autocompletion procedure.
 *
 * -
 * max_iterations: Maximum number of non-improving threshold steps allowed
 *
 * before aborting as non-convergent.
 * - verbose: Emit progress logs via
 * spdlog when true.
 */
struct WeissConfig {
	int max_iterations = 10;
	bool verbose = false;
};

namespace details {
template <complex_number Scalar>
/**
 * @brief Internal Weiss completion loop constructing A from B.
 *
 * Algorithm outline:
 * 1. Verify \f$ \left\|B\right\|_{\infty}(z) < 1\f$ on the unit disc using
 * `sup_norm_on_disc`.
 * 2. Set \f$η = 1 − \left\|B\right\|_{\infty}\f$ and choose grid size \f$N \sim
 * 2^{\left\lceil \frac{\text{deg}(B)}{η} \right\rceil−1}\f$.
 * 3. Iterate until the unitarity residual decreases below `tol`:
 *		- Sample B on N-th roots of unity
 *		- Form \f$r = \frac{1}{2} \log(1 − \left|B\right|^2)\f$ on the circle and
 * compute its Schwarz transform \f$g = S[r]\f$
 *		- Exponentiate samples of \f$g\f$ to obtain \f$\exp(g)\f$ and interpolate
 * a Laurent A
 *		- Truncate A to the effective order of B and update the residual
 *			\f[\left\| \left|A\right|^2 + \left|B\right|^2 − 1 \right\|_2;\f]
 *			double \f$N\f$ if not improving
 *
 * @param poly_b Input Laurent polynomial \f$B(z)\f$.
 * @param tol    Convergence tolerance on the residual norm.
 * @param config Logging and iteration cap parameters.
 * @return Completed \f$A(z)\f$ on success, or an appropriate error code.
 */
auto weiss_internal(
		polynomial::Laurent<Scalar> const& poly_b,
		real_t<Scalar> const& tol = polynomial::machine_threshold<Scalar>(),
		WeissConfig const config = {}) -> WeissResult<Scalar> {
	namespace views = ranges::views;

	using real_type = real_t<Scalar>;
	using Vec = Eigen::VectorX<Scalar>;

	auto eff_deg = poly_b.effective_order();

	auto poly_b_sup_norm_res =
			polynomial::sup_norm_on_disc(poly_b, {0.0, 0.0}, 1.0);
	if (!poly_b_sup_norm_res) {
		if (config.verbose) {
			spdlog::error("Weiss: Initial sup norm failed");
		}
		return std::unexpected(WeissError::SupNormFailure);
	}
	auto poly_b_sup_norm = poly_b_sup_norm_res.value();

	auto eta = 1.0 - poly_b_sup_norm.value;

	if (eta <= tol) {
		if (config.verbose) {
			spdlog::error("Weiss: Sup norm on B(z) needs to less an one. {}",
			              poly_b_sup_norm.value);
		}
		return std::unexpected(WeissError::InvalidPolynomial);
	}

	auto val = static_cast<size_t>(
								 std::abs(std::ceil(static_cast<double>(eff_deg) / eta))) +
	           1;
	auto N_poly_a = std::bit_ceil(val) / 2;

	// Loop variables
	real_type threshold = 1.0;
	int attempts = 0;
	polynomial::Laurent<Scalar> poly_a;

	while (threshold > tol) {
		auto b_unity = poly_b.evaluate_at_roots_of_unity(N_poly_a);
		auto b_points =
				b_unity | views::transform([](Scalar const& point) -> Scalar {
					return std::log(Scalar{1.0, 0.0} - (point * std::conj(point))) /
			           Scalar{2.0, 0.0};
				}) |
				ranges::to_vector;
		Vec const b_log_vec = Eigen::Map<Vec>(
				b_points.data(), static_cast<Eigen::Index>(b_points.size()));

		// Interpolation and transform
		auto poly_r = laurent_interpolation(b_log_vec);
		auto poly_g = poly_r.schwarz_transform();

		auto g_unity = poly_g.evaluate_at_roots_of_unity(N_poly_a);
		auto g_points = g_unity |
		                views::transform([](Scalar const& point) -> Scalar {
											return std::exp(point);
										}) |
		                ranges::to_vector;
		Vec const g_vec = Eigen::Map<Vec>(
				g_points.data(), static_cast<Eigen::Index>(g_points.size()));
		poly_a = laurent_interpolation(g_vec);
		poly_a = poly_a.truncate(-eff_deg, 0);

		auto const one = polynomial::Laurent<Scalar>({{1.0, 0.0}}, 0);
		auto new_threshold =
				(poly_a * poly_a.conjugate())
						.and_then([&poly_b](auto const& aa) {
							return (poly_b * poly_b.conjugate())
			            .and_then([&aa](auto const& bb) { return aa + bb; });
						})
						.and_then([&one](auto const& sum) { return sum - one; })
						.transform([](auto const& residual) {
							return std::abs(residual.l2_norm());
						});
		if (!new_threshold) {
			return std::unexpected(WeissError::InvalidPolynomial);
		}
		auto const new_thres = *new_threshold;
		if (config.verbose) {
			spdlog::info("Weiss: N = {}, threshold = {}", N_poly_a, new_thres);
		}

		N_poly_a *= 2;
		if (threshold <= new_thres) {
			attempts++;
			if (attempts >= config.max_iterations) {
				return std::unexpected(WeissError::NotConverged);
			}
		} else {
			threshold = new_thres;
			attempts = 0;
		}
	}

	return WeissResult<Scalar>{poly_a};
}
}  // namespace details

template <complex_number Scalar>
/**
 * @brief Public Weiss completion wrapper: compute A given B.
 *
 * Delegates to the internal routine. Returns `WeissError::InvalidPolynomial`
 * if \f$\left\|B\right\|_{\infty} ≥ 1\f$, `SupNormFailure` if the initial
 * supremum norm computation fails, or `NotConverged` if the threshold fails to
 * decrease within the allowed attempts.
 */
auto completion(
		polynomial::Laurent<Scalar> const& poly_b,
		real_t<Scalar> const& tol = polynomial::machine_threshold<Scalar>(),
		WeissConfig const config = {}) -> WeissResult<Scalar> {
	return WeissResult<Scalar>{details::weiss_internal(poly_b, tol, config)};
}

}  // namespace qsp_tools::weiss

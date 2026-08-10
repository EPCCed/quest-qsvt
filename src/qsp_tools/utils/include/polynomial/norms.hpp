#pragma once

#include "evaluation.hpp"

namespace qsp_tools::polynomial {

// ------------------------------------------------------------------------------------------
// Supremum norm on [a,b] via colleague/companion of P'(x)  (all bases except
// Laurent)
// ------------------------------------------------------------------------------------------

template <typename Scalar>
struct SupNormResult {
	using real_type = real_t<Scalar>;
	real_type value{};     // max |P(x)|
	real_type x_argmax{};  // arg max
};

template <typename Scalar, Basis B>
	requires(B != Basis::Laurent)
auto sup_norm_on_interval(Polynomial<Scalar, B> const& p,
                          real_t<Scalar> a,
                          real_t<Scalar> b,
                          real_t<Scalar> tol_im = real_t<Scalar>(1e-12),
                          real_t<Scalar> tol_bd = machine_threshold<Scalar>())
		-> std::expected<SupNormResult<Scalar>, PolynomialError> {
	using real_type = real_t<Scalar>;
	using complex_type = std::complex<real_type>;
	using RMat = Eigen::MatrixX<real_type>;

	if (!std::isfinite(a) || !std::isfinite(b)) {
		spdlog::error("sup_norm_on_interval: non-finite interval endpoints");
		return std::unexpected(PolynomialError::InvalidArgument);
	}
	if (b < a) {
		std::swap(a, b);
	}

	// Quick exits: empty / constant polynomial
	int const degree = p.max_order(machine_threshold<Scalar>()).value_or(-1);
	if (degree < 0) {
		// Zero polynomial -> norm 0 at endpoints
		real_type Pa = std::abs(p.evaluate(a));
		(void)Pa;  // silence warn; value always zero
		return SupNormResult<Scalar>{real_type(0), a};
	}
	if (degree == 0) {
		// Constant: just |c0|
		real_type v = std::abs(p.evaluate(a));  // same at b
		return SupNormResult<Scalar>{v, a};
	}

	// Endpoints (always candidates)
	auto P_at = [&](real_type x) -> real_type {
		Scalar y = p.evaluate(x);
		return std::abs(y);
	};

	real_type best_val = real_type(-1);
	real_type best_x = a;

	auto consider = [&](real_type x) {
		real_type v = P_at(x);
		if (v > best_val) {
			best_val = v;
			best_x = x;
		}
	};

	consider(a);
	consider(b);

	// Interior extrema of a complex polynomial are roots of
	// d/dx |P(x)|^2, not roots of the generally complex P'(x).
	auto const critical_matrix = [&]() -> std::expected<RMat, PolynomialError> {
		if constexpr (complex_number<Scalar>) {
			return p.template convert_to<Basis::Monomial>()
			    .transform([](auto const& monomial) {
						auto const& coeffs = monomial.coeffs_dense();
						Eigen::VectorX<real_type> squared =
								Eigen::VectorX<real_type>::Zero(2 * coeffs.size() - 1);
						for (int i = 0; i < coeffs.size(); ++i) {
							for (int j = 0; j < coeffs.size(); ++j) {
								squared[i + j] += std::real(coeffs[i] * std::conj(coeffs[j]));
							}
						}
						return Polynomial<real_type, Basis::Monomial>{std::move(squared)};
					})
			    .and_then([](auto const& squared_modulus) {
						return squared_modulus.derivative();
					})
			    .transform([](auto const& derivative) {
						return make_colleague_matrix(derivative);
					});
		} else {
			return p.derivative().transform([](auto const& derivative) {
				return make_colleague_matrix(derivative);
			});
		}
	}();
	if (!critical_matrix) {
		return std::unexpected(critical_matrix.error());
	}
	auto const& C = *critical_matrix;

	if (C.rows() == 0) {
		// No interior criticals; endpoints already considered
		return SupNormResult<Scalar>{best_val, best_x};
	}

	Eigen::EigenSolver<RMat> es(C, /* computeEigenvectors = */ false);
	auto evals = es.eigenvalues();  // complex<R>

	real_type const bd_pad =
			tol_bd *
			std::max<real_type>(real_type(1), std::max(std::abs(a), std::abs(b)));

	// Gather real eigenvalues in [a,b] (with tolerances); clamp inside
	for (int i = 0; i < evals.size(); ++i) {
		complex_type z = evals[i];
		if (std::abs(z.imag()) <= tol_im) {
			real_type x = z.real();
			if (x >= a - bd_pad && x <= b + bd_pad) {
				// Clamp to the interval to be safe
				real_type xc = std::min(std::max(x, a), b);
				consider(xc);
			}
		}
	}

	// Done
	if (!(best_val >= real_type(0))) {
		// Should never happen unless everything NaN
		spdlog::error("sup_norm_on_interval: no valid candidate values found");
		return std::unexpected(PolynomialError::InvalidArgument);
	}
	return SupNormResult<Scalar>{best_val, best_x};
}

// ------------------------------------------------------------------------------------------
// Supremum norm over a complex disc using your golden_search optimizer
// ------------------------------------------------------------------------------------------

template <typename Scalar>
struct DiscSupNormResultGS {
	using Real = real_t<Scalar>;
	Real value{};                 // max |P(z)|
	std::complex<Real> z_argmax;  // argmax point on the circle
	Real theta{};                 // angle ∈ [0, 2π)
};

namespace details {
template <typename Real>
Real wrap_0_2pi(Real th) {
	Real twoPi = Real(2) * std::numbers::pi_v<Real>;
	Real r = std::fmod(th, twoPi);
	if (r < Real(0)) {
		r += twoPi;
	}
	return r;
}

// maximize φ on [L,U] by minimizing -φ via golden_search
template <typename F, typename Real>
auto golden_maximize(F&& phi,
                     Real L,
                     Real U,
                     qsp_tools::golden_search::GoldenConfig<Real> cfg)
		-> std::expected<std::pair<Real, Real>,
                     qsp_tools::golden_search::GoldenSearchError> {
	auto neg_phi = [&](Real t) -> Real { return -phi(t); };
	auto opt =
			qsp_tools::golden_search::golden_section_minimise(neg_phi, L, U, cfg);
	if (!opt) {
		return std::unexpected(opt.error());
	}
	Real th = *opt;
	Real val = phi(th);
	return std::pair{th, val};
}
}  // namespace details

// Main entry (complex Scalar, non-Laurent bases)
template <typename Scalar, Basis B>
	requires(B != Basis::Laurent && complex_number<Scalar>)
auto sup_norm_on_disc(
		Polynomial<Scalar, B> const& p,
		std::complex<real_t<Scalar>> c,
		real_t<Scalar> R,
		int coarse_N = 1024,  // >= 8, preferably power-of-two
		int refine_peaks = 8,
		qsp_tools::golden_search::GoldenConfig<real_t<Scalar>> cfg = {})
		-> std::expected<DiscSupNormResultGS<Scalar>, PolynomialError> {
	using Real = real_t<Scalar>;
	using C = std::complex<Real>;

	if (R < Real(0) || !std::isfinite(R)) {
		spdlog::error("sup_norm_on_disc_golden: invalid radius");
		return std::unexpected(PolynomialError::InvalidArgument);
	}
	if (coarse_N < 8) {
		coarse_N = 8;
	}

	int const degree = p.max_order(machine_threshold<Scalar>()).value_or(-1);
	if (degree < 0) {
		// zero polynomial
		return DiscSupNormResultGS<Scalar>{Real(0), c, Real(0)};
	}
	if (degree == 0 || R == Real(0)) {
		Real v = std::abs(p.evaluate(c));
		return DiscSupNormResultGS<Scalar>{v, c, Real(0)};
	}

	auto z_of = [&](Real th) -> C {
		return c + C(R * std::cos(th), R * std::sin(th));
	};
	auto phi = [&](Real th) -> Real { return std::abs(p.evaluate(z_of(th))); };

	// 1) coarse sampling on [0, 2π)
	Real const twoPi = Real(2) * std::numbers::pi_v<Real>;
	Real const dth = twoPi / Real(coarse_N);
	Eigen::VectorX<Real> vals(coarse_N);

	Real best_val = Real(-std::numeric_limits<double>::infinity());
	Real best_th = Real(0);
	for (int k = 0; k < coarse_N; ++k) {
		Real th = Real(k) * dth;
		Real v = phi(th);
		vals[k] = v;
		if (v > best_val) {
			best_val = v;
			best_th = th;
		}
	}

	// 2) pick local peaks to refine
	struct Peak {
		int idx;
		Real val;
	};
	std::vector<Peak> peaks;
	peaks.reserve(static_cast<size_t>(refine_peaks));
	for (int k = 0; k < coarse_N; ++k) {
		int km = (k - 1 + coarse_N) % coarse_N;
		int kp = (k + 1) % coarse_N;
		if (vals[k] >= vals[km] && vals[k] >= vals[kp]) {
			peaks.push_back({k, vals[k]});
		}
	}
	if (peaks.empty()) {
		for (int k = 0; k < coarse_N; ++k) {
			peaks.push_back({k, vals[k]});
		}
	}
	std::sort(peaks.begin(), peaks.end(),
	          [](auto const& peak_a, auto const& peak_b) {
							return peak_a.val > peak_b.val;
						});
	if (static_cast<int>(peaks.size()) > refine_peaks) {
		peaks.resize(static_cast<size_t>(refine_peaks));
	}

	// 3) refine each peak using your golden_search
	Real glob_best_val = best_val;
	Real glob_best_th = best_th;

	for (auto const& pk : peaks) {
		Real center = Real(pk.idx) * dth;
		Real L = details::wrap_0_2pi(center - dth);
		Real U = details::wrap_0_2pi(center + dth);

		auto refine_split =
				[&](Real val_a, Real val_b) -> std::optional<std::pair<Real, Real>> {
			auto got = details::golden_maximize(phi, val_a, val_b, cfg);
			if (!got) {
				spdlog::warn("golden refine failed ({}); skipping bracket",
				             static_cast<int>(got.error()));
				return std::nullopt;
			}
			return *got;
		};
		auto record_refined_peak =
				[&](std::optional<std::pair<Real, Real>> const& refined) {
					if (refined && refined->second > glob_best_val) {
						glob_best_val = refined->second;
						glob_best_th = refined->first;
					}
				};

		// handle periodic wrap
		if (U < L) {
			auto left = refine_split(Real(0), U);
			auto right = refine_split(L, twoPi);
			if (left && (!right || left->second >= right->second)) {
				record_refined_peak(left);
			} else if (right) {
				record_refined_peak(right);
			}
		} else {
			record_refined_peak(refine_split(L, U));
		}
	}

	C z_star = z_of(details::wrap_0_2pi(glob_best_th));
	return DiscSupNormResultGS<Scalar>{glob_best_val, z_star,
	                                   details::wrap_0_2pi(glob_best_th)};
}

}  // namespace qsp_tools::polynomial

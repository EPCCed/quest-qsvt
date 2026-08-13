#pragma once

#include "norms.hpp"

namespace qsp_tools::polynomial {

namespace details::laurent {
template <typename Scalar>
struct SupNormConfig {
	int initial_M = 257;
	int topK = 8;
	int levels = 3;
	int refine_M = 512;
	bool golden_polish = true;
	real_t<Scalar> golden_tol = machine_threshold<real_t<Scalar>>();
	int stagnation_patience = 2;
	real_t<Scalar> stagnation_rel_improve = real_t<Scalar>(1e-8);
};

template <typename Scalar>
[[nodiscard]] auto checked_cache_capacity(SupNormConfig<Scalar> const& config)
		-> std::expected<std::size_t, PolynomialError> {
	auto const initial = static_cast<std::size_t>(std::max(config.initial_M, 3));
	auto const levels = static_cast<std::size_t>(std::max(config.levels, 0));
	auto const top_k = static_cast<std::size_t>(std::max(config.topK, 1));
	if (levels != 0 && top_k > std::numeric_limits<std::size_t>::max() / levels) {
		return std::unexpected(PolynomialError::ResourceOverflow);
	}
	auto const level_peaks = levels * top_k;
	if (level_peaks > std::numeric_limits<std::size_t>::max() / 4) {
		return std::unexpected(PolynomialError::ResourceOverflow);
	}
	auto const refinement = level_peaks * 4;
	if (initial > std::numeric_limits<std::size_t>::max() - refinement) {
		return std::unexpected(PolynomialError::ResourceOverflow);
	}
	auto const capacity = initial + refinement;
	using Real = real_t<Scalar>;
	if (capacity > std::unordered_map<Real, Real>{}.max_size()) {
		return std::unexpected(PolynomialError::ResourceOverflow);
	}
	return capacity;
}

[[nodiscard]] inline auto bounded_order_samples(std::size_t order,
                                                std::size_t factor,
                                                std::size_t minimum,
                                                std::size_t maximum) -> int {
	auto const scaled = order > maximum / factor ? maximum : order * factor;
	auto const bounded = std::clamp(scaled, minimum, maximum);
	return static_cast<int>(std::bit_ceil(bounded));
}

template <typename Scalar>
auto has_negative_support(Polynomial<Scalar, Basis::Laurent> const& p,
                          real_t<Scalar> tol = machine_threshold<Scalar>())
		-> bool {
	return p.min_order(tol)
	    .transform([](int min_order) { return min_order < 0; })
	    .value_or(false);
}

// ---------------------------------------------------------------------------
// Adaptive, multi-peak "brute" sup search on [a,b] that stays in-domain.
// Directly adapted from your test oracles (with tiny mechanical tweaks).
// ---------------------------------------------------------------------------
template <typename P, typename Real>
static auto adaptive_sup_interval(P const& p,
                                  Real a,
                                  Real b,
                                  SupNormConfig<Real> config = {})
		-> std::expected<std::pair<Real, Real>, PolynomialError> try {
	using std::abs;
	auto const cache_capacity = checked_cache_capacity(config);
	if (!cache_capacity) {
		return std::unexpected(cache_capacity.error());
	}
	if (b < a) {
		std::swap(a, b);
	}
	auto eval_f = [&](Real x) -> Real { return abs(p.evaluate(x)); };

	auto const deg = std::max<std::size_t>(1, p.effective_order_wide());
	auto const topK = std::max(1, config.topK);
	auto const levels = std::max(0, config.levels);
	auto const target_initial = bounded_order_samples(deg, 2, 128, 1024);
	auto const target_refine = bounded_order_samples(deg, 4, 256, 2048);
	auto const initial_M =
			std::max(3, std::max(config.initial_M, target_initial));
	auto const refine_M = std::max(3, std::max(config.refine_M, target_refine));
	auto const stagnation_patience = std::max(1, config.stagnation_patience);
	auto const stagnation_rel = std::max(Real(0), config.stagnation_rel_improve);
	bool const use_cache = deg >= 128;

	std::unordered_map<Real, Real> eval_cache;
	if (use_cache) {
		eval_cache.reserve(*cache_capacity);
	}
	auto eval_cached = [&](Real x) -> Real {
		if (!use_cache) {
			return eval_f(x);
		}
		if (auto const it = eval_cache.find(x); it != eval_cache.end()) {
			return it->second;
		}
		Real const val = eval_f(x);
		eval_cache.emplace(x, val);
		return val;
	};

	struct Window {
		Real L{}, U{}, best_val{-std::numeric_limits<Real>::infinity()}, best_x{};
	};

	auto sample_window = [&](Window w, int N) -> Window {
		N = std::max(N, 3);
		Real best = w.best_val;
		Real arg = w.best_x;
		Real const h = (w.U - w.L) / Real(N - 1);
		for (int i = 0; i < N; ++i) {
			Real x = std::clamp(w.L + h * Real(i), a, b);
			Real v = eval_cached(x);
			if (v > best) {
				best = v;
				arg = x;
			}
		}
		return Window{w.L, w.U, best, arg};
	};

	Window best{a, b};
	best = sample_window(best, initial_M);

	std::vector<Window> cur;
	cur.reserve(static_cast<size_t>(topK));
	cur.push_back(best);
	int stagnant_levels = 0;

	for (int lev = 0; lev < levels; ++lev) {
		Real const prev_best = best.best_val;
		std::vector<Window> next;
		next.reserve(static_cast<size_t>(topK) * 3);
		Real width_now = (b - a) / Real(Real(8) * (lev + 1));
		for (auto const& w : cur) {
			Real half = std::min(width_now, (w.U - w.L) / Real(2));
			auto make_clamped = [&](Real center) -> Window {
				Real L = std::max(a, center - half);
				Real U = std::min(b, center + half);
				if (U <= L) {
					L = std::max(a, center - (half * Real(0.5)));
					U = std::min(b, center + (half * Real(0.5)));
				}
				return Window{L, U};
			};
			next.push_back(make_clamped(w.best_x));
			next.push_back(make_clamped((Real(3) * w.L + w.U) / Real(4)));
			next.push_back(make_clamped((w.L + Real(3) * w.U) / Real(4)));
		}

		for (auto& w : next) {
			w = sample_window(w, refine_M);
		}

		std::ranges::sort(next, [](auto const& A, auto const& B) {
			return A.best_val > B.best_val;
		});

		std::vector<Window> picked;
		for (auto const& w : next) {
			bool overlaps = std::ranges::any_of(
					picked, [&](auto const& q) { return !(w.U <= q.L || q.U <= w.L); });
			if (!overlaps) {
				picked.push_back(w);
			}
			if (static_cast<int>(picked.size()) >= topK) {
				break;
			}
		}
		if (picked.empty()) {
			picked.push_back(best);
		}
		cur.swap(picked);

		if (cur.front().best_val > best.best_val) {
			best = cur.front();
		}
		Real const improve = best.best_val - prev_best;
		Real const scale = std::max(std::abs(prev_best), Real(1));
		if (improve <= scale * stagnation_rel) {
			++stagnant_levels;
		} else {
			stagnant_levels = 0;
		}
		if (stagnant_levels >= stagnation_patience) {
			break;
		}
	}

	if (config.golden_polish) {
		using qsp_tools::golden_search::golden_section_minimise;
		using qsp_tools::golden_search::GoldenConfig;
		Real const sample_step = (b - a) / Real(std::max(refine_M - 1, 1));
		Real const polish_tol = std::max(config.golden_tol, sample_step / Real(8));
		auto neg_phi = [&](Real x) -> Real { return -eval_cached(x); };
		auto cfg = GoldenConfig<Real>{.tolerance = polish_tol,
		                              .max_iterations = 512,
		                              .verbose_output = false};
		if (auto opt = golden_section_minimise(neg_phi, best.L, best.U, cfg)) {
			Real x = *opt, v = eval_cached(x);
			if (v >= best.best_val) {
				best.best_val = v;
				best.best_x = x;
			}
		}
	}

	return std::pair{best.best_val, best.best_x};
} catch (std::bad_alloc const&) {
	return std::unexpected(PolynomialError::AllocationFailure);
} catch (std::length_error const&) {
	return std::unexpected(PolynomialError::ResourceOverflow);
}

// ---------------------------------------------------------------------------
// Adaptive, multi-peak "brute" sup search on a circle |z-c|=R (disc boundary).
// Directly adapted from your test oracles (with tiny mechanical tweaks).
// ---------------------------------------------------------------------------
template <typename P, typename Real>
static auto adaptive_sup_disc(P const& p,
                              std::complex<Real> c,
                              Real R,
                              SupNormConfig<Real> config = {})
		-> std::expected<std::pair<Real, std::complex<Real>>, PolynomialError> try {
	using complex_type = std::complex<Real>;
	using std::abs;
	auto const cache_capacity = checked_cache_capacity(config);
	if (!cache_capacity) {
		return std::unexpected(cache_capacity.error());
	}
	Real const twoPi = Real(2) * std::numbers::pi_v<Real>;
	auto const deg = std::max<std::size_t>(1, p.effective_order_wide());
	auto const topK = std::max(1, config.topK);
	auto const levels = std::max(0, config.levels);
	auto const target_initial = bounded_order_samples(deg, 2, 128, 1024);
	auto const target_refine = bounded_order_samples(deg, 4, 256, 2048);
	auto const initial_M =
			std::max(4, std::max(config.initial_M, target_initial));
	auto const refine_M = std::max(4, std::max(config.refine_M, target_refine));
	auto const stagnation_patience = std::max(1, config.stagnation_patience);
	auto const stagnation_rel = std::max(Real(0), config.stagnation_rel_improve);
	bool const use_cache = deg >= 128;

	auto wrap = [&](Real th) -> Real { return details::wrap_0_2pi(th); };
	auto z_of = [&](Real th) -> complex_type {
		return c + complex_type(R * std::cos(th), R * std::sin(th));
	};
	auto phi_raw = [&](Real th) -> Real { return abs(p.evaluate(z_of(th))); };

	std::unordered_map<Real, Real> phi_cache;
	if (use_cache) {
		phi_cache.reserve(*cache_capacity);
	}
	auto phi = [&](Real th) -> Real {
		Real const t = wrap(th);
		if (!use_cache) {
			return phi_raw(t);
		}
		if (auto const it = phi_cache.find(t); it != phi_cache.end()) {
			return it->second;
		}
		Real const val = phi_raw(t);
		phi_cache.emplace(t, val);
		return val;
	};

	struct Arc {
		Real L{}, U{};
		Real best_val{-std::numeric_limits<Real>::infinity()};
		Real best_th{};
	};

	auto sample_arc = [&](Arc a, int M) -> Arc {
		M = std::max(M, 4);
		auto scan = [&](Real L, Real U, Arc cur) -> Arc {
			Real h = (U - L) / Real(M - 1);
			for (int i = 0; i < M; ++i) {
				Real th = L + h * Real(i);
				Real v = phi(th);
				if (v > cur.best_val) {
					cur.best_val = v;
					cur.best_th = th;
				}
			}
			return cur;
		};
		if (a.U < a.L) {
			Arc left{Real(0), a.U, a.best_val, a.best_th};
			Arc right{a.L, twoPi, a.best_val, a.best_th};
			left = scan(left.L, left.U, left);
			right = scan(right.L, right.U, right);
			return (left.best_val >= right.best_val) ? left : right;
		}
		return scan(a.L, a.U, a);
	};

	Arc best{Real(0), twoPi};
	best = sample_arc(best, initial_M);

	std::vector<Arc> cur;
	cur.reserve(static_cast<size_t>(topK));
	cur.push_back(best);
	int stagnant_levels = 0;

	for (int lev = 0; lev < levels; ++lev) {
		Real const prev_best = best.best_val;
		std::vector<Arc> next;
		next.reserve(static_cast<size_t>(3 * cur.size()));
		Real span = twoPi / Real(Real(6) * (lev + 1));
		auto mk_arc = [&](Real center) -> Arc {
			Real L = wrap(center - span);
			Real U = wrap(center + span);
			return Arc{L, U};
		};
		auto arc_span = [&](Arc const& a) -> Real {
			return a.U >= a.L ? (a.U - a.L) : (a.U + twoPi - a.L);
		};
		auto arc_lerp = [&](Arc const& a, Real t) -> Real {
			return wrap(a.L + t * arc_span(a));
		};
		for (auto const& a : cur) {
			next.push_back(mk_arc(a.best_th));
			next.push_back(mk_arc(arc_lerp(a, Real(1) / Real(4))));
			next.push_back(mk_arc(arc_lerp(a, Real(3) / Real(4))));
		}
		for (auto& a : next) {
			a = sample_arc(a, refine_M);
		}

		std::ranges::sort(next, [](auto const& A, auto const& B) {
			return A.best_val > B.best_val;
		});

		auto arc_overlap = [&](Arc const& x, Arc const& y) -> bool {
			auto to_intervals = [&](Arc const& t) {
				if (t.U >= t.L) {
					return std::array<std::pair<Real, Real>, 2>{
							{{t.L, t.U}, {Real(-1), Real(-1)}}};
				}
				return std::array<std::pair<Real, Real>, 2>{
						{{Real(0), t.U}, {t.L, twoPi}}};
			};
			auto X = to_intervals(x);
			auto Y = to_intervals(y);
			auto ov = [](auto a, auto b) {
				return (a.first >= Real(0) && b.first >= Real(0)) &&
				       !(a.second <= b.first || b.second <= a.first);
			};
			return ov(X[0], Y[0]) || ov(X[0], Y[1]) || ov(X[1], Y[0]) ||
			       ov(X[1], Y[1]);
		};

		std::vector<Arc> picked;
		for (auto const& a : next) {
			bool overlaps = std::ranges::any_of(
					picked, [&](auto const& q) { return arc_overlap(a, q); });
			if (!overlaps) {
				picked.push_back(a);
			}
			if (static_cast<int>(picked.size()) >= topK) {
				break;
			}
		}
		if (picked.empty()) {
			picked.push_back(best);
		}
		cur.swap(picked);

		if (cur.front().best_val > best.best_val) {
			best = cur.front();
		}
		Real const improve = best.best_val - prev_best;
		Real const scale = std::max(std::abs(prev_best), Real(1));
		if (improve <= scale * stagnation_rel) {
			++stagnant_levels;
		} else {
			stagnant_levels = 0;
		}
		if (stagnant_levels >= stagnation_patience) {
			break;
		}
	}

	if (config.golden_polish) {
		using golden_search::golden_section_minimise;
		using golden_search::GoldenConfig;
		auto neg_phi = [&](Real th) -> Real { return -phi(th); };
		Real const angular_step = twoPi / Real(std::max(refine_M, 4));
		Real const polish_tol = std::max(config.golden_tol, angular_step / Real(8));
		auto cfg = GoldenConfig<Real>{.tolerance = polish_tol,
		                              .max_iterations = 256,
		                              .verbose_output = false};
		auto update_best_from_polish = [&](Real L, Real U) {
			if (auto r = golden_section_minimise(neg_phi, L, U, cfg)) {
				Real const th = *r;
				Real const v = phi(th);
				if (v > best.best_val) {
					best.best_val = v;
					best.best_th = th;
				}
			}
		};

		auto polish_arc = [&](Arc a) {
			if (a.U < a.L) {
				update_best_from_polish(Real(0), a.U);
				update_best_from_polish(a.L, twoPi);
			} else {
				update_best_from_polish(a.L, a.U);
			}
		};
		polish_arc(best);
	}

	return std::pair{best.best_val, z_of(best.best_th)};
} catch (std::bad_alloc const&) {
	return std::unexpected(PolynomialError::AllocationFailure);
} catch (std::length_error const&) {
	return std::unexpected(PolynomialError::ResourceOverflow);
}
}  // namespace details::laurent

// ============================================================================
// Laurent on a REAL INTERVAL [a,b]
//   - Real Scalar: derivative + companion (fast/precise as before)
//   - Complex Scalar: adaptive refine + golden polish (this update)
// ============================================================================

template <typename Scalar>
	requires(!complex_number<Scalar>)
auto sup_norm_on_interval(Polynomial<Scalar, Basis::Laurent> const& p,
                          real_t<Scalar> a,
                          real_t<Scalar> b,
                          real_t<Scalar> tol_im = real_t<Scalar>(1e-12),
                          real_t<Scalar> tol_bd = machine_threshold<Scalar>())
		-> std::expected<SupNormResult<Scalar>, PolynomialError> try {
	using R = real_t<Scalar>;
	using MatR = Eigen::MatrixX<R>;
	using Cx = std::complex<R>;
	if (b < a) {
		std::swap(a, b);
	}

	if (a <= R(0) && R(0) <= b &&
	    polynomial::details::laurent::has_negative_support(p)) {
		spdlog::warn(
				"sup_norm_on_interval<Laurent, real>: pole at x=0 in interval → ∞");
		return SupNormResult<Scalar>{std::numeric_limits<R>::infinity(), R(0)};
	}

	auto Pabs = [&](R x) -> R { return std::abs(p.evaluate(x)); };
	R best_val = -std::numeric_limits<R>::infinity(), best_x = a;
	auto consider = [&](R x) {
		R v = Pabs(x);
		if (!(v <= best_val)) {
			best_val = v;
			best_x = x;
		}
	};
	consider(a);
	consider(b);
	if (a < R(0) && R(0) < b &&
	    !polynomial::details::laurent::has_negative_support(p)) {
		consider(R(0));
	}

	auto d_exp = p.derivative();
	if (!d_exp) {
		return std::unexpected(d_exp.error());
	}
	auto d = d_exp.value().trimmed();
	if (d.size() <= 1) {
		return SupNormResult<Scalar>{best_val, best_x};
	}

	// x^{-offset_d} * P'(x) → monomial
	Eigen::VectorX<Scalar> rc = d.coeffs_dense();
	Polynomial<Scalar, Basis::Monomial> Rmono{rc, 0, d.params()};
	Eigen::MatrixX<Scalar> C = make_colleague_matrix(Rmono);
	if (C.size() == 0) {
		return SupNormResult<Scalar>{best_val, best_x};
	}

	MatR Creal = C.real();
	Eigen::EigenSolver<MatR> es(Creal, false);
	auto evals = es.eigenvalues();

	R const bd_pad =
			tol_bd * std::max<R>(R(1), std::max(std::abs(a), std::abs(b)));
	R const zero_pad = bd_pad;
	for (int i = 0; i < evals.size(); ++i) {
		Cx z = evals[i];
		if (std::abs(z.imag()) <= tol_im) {
			R x = z.real();
			if (std::abs(x) <= zero_pad) {
				continue;  // ignore root at 0 from shift
			}
			if (x >= a - bd_pad && x <= b + bd_pad) {
				consider(std::clamp(x, a, b));
			}
		}
	}
	return SupNormResult<Scalar>{best_val, best_x};
} catch (std::bad_alloc const&) {
	return std::unexpected(PolynomialError::AllocationFailure);
} catch (std::length_error const&) {
	return std::unexpected(PolynomialError::ResourceOverflow);
}

template <typename Scalar>
	requires(complex_number<Scalar>)
auto sup_norm_on_interval(
		Polynomial<Scalar, Basis::Laurent> const& p,
		real_t<Scalar> a,
		real_t<Scalar> b,
		details::laurent::SupNormConfig<real_t<Scalar>> config = {})
		-> std::expected<SupNormResult<Scalar>, PolynomialError> try {
	using real_type = real_t<Scalar>;
	if (b < a) {
		std::swap(a, b);
	}

	if (a <= real_type(0) && real_type(0) <= b &&
	    polynomial::details::laurent::has_negative_support(p)) {
		spdlog::warn("sup_norm_on_interval<Laurent, complex>: pole at x=0 → ∞");
		return SupNormResult<Scalar>{std::numeric_limits<real_type>::infinity(),
		                             real_type(0)};
	}

	auto estimate = details::laurent::adaptive_sup_interval(p, a, b, config);
	if (!estimate) {
		return std::unexpected(estimate.error());
	}
	auto [val, xarg] = *estimate;

	return SupNormResult<Scalar>{val, xarg};
} catch (std::bad_alloc const&) {
	return std::unexpected(PolynomialError::AllocationFailure);
} catch (std::length_error const&) {
	return std::unexpected(PolynomialError::ResourceOverflow);
}

// ============================================================================
// Laurent on a COMPLEX DISC D(c,R) — legacy scalar boundary estimate with
// adaptive refinement (and exact ∞ if the disc touches/contains a pole at 0).
// ============================================================================

template <typename Scalar>
	requires(complex_number<Scalar>)
auto sup_norm_on_disc(
		Polynomial<Scalar, Basis::Laurent> const& p,
		std::complex<real_t<Scalar>> c,
		real_t<Scalar> R,
		details::laurent::SupNormConfig<real_t<Scalar>> config = {})
		-> std::expected<DiscSupNormResultGS<Scalar>, PolynomialError> try {
	using Real = real_t<Scalar>;
	using C = std::complex<Real>;

	if (R < Real(0) || !std::isfinite(R)) {
		spdlog::error("sup_norm_on_disc_golden<Laurent>: invalid radius");
		return std::unexpected(PolynomialError::InvalidArgument);
	}

	if (polynomial::details::laurent::has_negative_support(p)) {
		if (std::abs(c) <= R + machine_threshold<Scalar>()) {
			spdlog::warn(
					"sup_norm_on_disc_golden<Laurent>: pole at 0 in/at disc → ∞");
			return DiscSupNormResultGS<Scalar>{std::numeric_limits<Real>::infinity(),
			                                   C(Real(0), Real(0)), Real(0),
			                                   DiscSupNormStatus::Exact};
		}
	}

	// trivial: point-disc or zero/effective-degree missing
	if (R == Real(0)) {
		Real v = std::abs(p.evaluate(c));
		return DiscSupNormResultGS<Scalar>{v, c, Real(0), DiscSupNormStatus::Exact};
	}

	if (p.size() > 2000 && c == C{0} && R == Real(1)) {
		// Keep the winning FFT sample index so the estimate and its witness agree.
		auto const configured_samples = [&]() -> std::size_t {
			auto const initial =
					static_cast<std::size_t>(std::max(config.initial_M, 0));
			auto const levels = static_cast<std::size_t>(std::max(config.levels, 0));
			auto const refine =
					static_cast<std::size_t>(std::max(config.refine_M, 0));
			if (levels != 0 &&
			    refine > std::numeric_limits<std::size_t>::max() / levels) {
				return std::numeric_limits<std::size_t>::max();
			}
			auto const refinement = levels * refine;
			return initial > std::numeric_limits<std::size_t>::max() - refinement
			           ? std::numeric_limits<std::size_t>::max()
			           : initial + refinement;
		}();
		auto const order = p.effective_order_wide();
		auto const frequency_samples =
				order > std::numeric_limits<std::size_t>::max() / 4
						? std::numeric_limits<std::size_t>::max()
						: 4 * order;
		auto const sample_count = std::max(configured_samples, frequency_samples);
		auto values = p.try_evaluate_at_roots_of_unity(sample_count);
		if (!values) {
			return std::unexpected(values.error());
		}

		Real best_value{};
		std::size_t best_index{};
		for (std::size_t index = 0; index < values->size(); ++index) {
			Real const value = std::abs((*values)[index]);
			if (value > best_value) {
				best_value = value;
				best_index = index;
			}
		}

		Real const theta = Real(2) * std::numbers::pi_v<Real> * Real(best_index) /
		                   Real(sample_count);
		C const sampled_root{std::cos(theta), std::sin(theta)};
		return DiscSupNormResultGS<Scalar>{best_value, sampled_root, theta,
		                                   DiscSupNormStatus::Estimated};
	}

	auto estimate = details::laurent::adaptive_sup_disc(p, c, R, config);
	if (!estimate) {
		return std::unexpected(estimate.error());
	}
	auto [val, z_star] = *estimate;

	// recover theta for completeness
	Real th = std::atan2((z_star - c).imag(), (z_star - c).real());
	th = details::wrap_0_2pi(th);
	return DiscSupNormResultGS<Scalar>{val, z_star, th,
	                                   DiscSupNormStatus::Estimated};
} catch (std::bad_alloc const&) {
	return std::unexpected(PolynomialError::AllocationFailure);
} catch (std::length_error const&) {
	return std::unexpected(PolynomialError::ResourceOverflow);
}

}  // namespace qsp_tools::polynomial

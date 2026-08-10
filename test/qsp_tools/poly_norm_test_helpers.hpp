#pragma once

//
// Created by Erich Essmann on 28/08/2025.
//
#include "config/eigen.hpp"

#include <catch2/catch_get_random_seed.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <Eigen/Dense>
#include <numbers>
#include <random>
#include <range/v3/all.hpp>
#include <type_traits>
#include <vector>

#include "golden_search.hpp"
#include "polynomial.hpp"

using namespace qsp_tools;
using namespace qsp_tools::polynomial;
using namespace Catch;

namespace {
// ------------------------------------------------------------------------------------------
// Helpers
// ------------------------------------------------------------------------------------------
template <typename T>
static T urand(std::mt19937& rng, T lo, T hi) {
	std::uniform_real_distribution<T> d(lo, hi);
	return d(rng);
}

// Adaptive, multi-peak "brute" sup search on [a,b] that stays in-domain.
// - Works for any polynomial P supporting p.evaluate(x).
// - strategy: coarse grid -> keep top-K windows -> refine L levels ->
// (optional) golden polish
template <typename P, typename Real>
static auto brute_sup_interval(
		P const& p,
		Real a,
		Real b,
		int initial_N = 2049,       // coarse grid (power of 2 + 1 is nice)
		int topK = 6,               // keep K best windows per level
		int levels = 8,             // refinement levels
		int refine_N = 2048,        // samples per refinement window
		bool golden_polish = true,  // final polish in best window
		Real golden_tol = machine_threshold<Real>()) -> std::pair<Real, Real> {
	using std::abs;
	if (b < a) {
		std::swap(a, b);
	}
	auto eval_f = [&](Real x) -> Real { return abs(p.evaluate(x)); };

	struct Window {
		Real L{}, U{};
		Real best_val{-std::numeric_limits<Real>::infinity()};
		Real best_x{};
	};

	auto sample_window = [&](Window w, int N) -> Window {
		N = std::max(N, 3);
		Real best = w.best_val, arg = w.best_x;
		Real const h = (w.U - w.L) / Real(N - 1);
		for (int i = 0; i < N; ++i) {
			Real x = std::clamp(w.L + h * Real(i), a, b);
			Real v = eval_f(x);
			if (v > best) {
				best = v;
				arg = x;
			}
		}
		return Window{w.L, w.U, best, arg};
	};

	// start with full interval
	Window best{a, b};
	best = sample_window(best, initial_N);

	// keep candidate windows each round
	std::vector<Window> cur;
	cur.reserve(static_cast<size_t>(topK));
	cur.push_back(best);

	for (int lev = 0; lev < levels; ++lev) {
		// Build candidate windows centered at each current best_x, with width
		// shrinking per level.
		std::vector<Window> next;
		next.reserve(static_cast<size_t>(topK) * 3);

		// compute a conservative half-width from the *largest* window and level
		auto width_now = (b - a) / Real(Real(8) * (lev + 1));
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
			// center & slight offsets (to avoid aliasing if arg sits exactly on a
			// grid node)
			next.push_back(make_clamped(w.best_x));
			next.push_back(make_clamped((Real(3) * w.L + w.U) / Real(4)));
			next.push_back(make_clamped((w.L + Real(3) * w.U) / Real(4)));
		}

		// sample all candidate windows
		for (auto& w : next)
			w = sample_window(w, refine_N);

		// select topK distinct windows by best_val (greedy, non-overlapping
		// preference)
		std::ranges::sort(next, [](auto const& A, auto const& B) {
			return A.best_val > B.best_val;
		});
		std::vector<Window> picked;
		for (auto const& w : next) {
			bool overlaps = std::ranges::any_of(
					picked, [&](auto const& q) { return !(w.U <= q.L || q.U <= w.L); });
			if (!overlaps)
				picked.push_back(w);
			if (static_cast<int>(picked.size()) >= topK)
				break;
		}
		if (picked.empty())
			picked.push_back(best);
		cur.swap(picked);

		// track global best
		if (cur.front().best_val > best.best_val)
			best = cur.front();
	}

	// (maximize by minimizing -|P|)
	if (golden_polish) {
		using qsp_tools::golden_search::golden_section_minimise;
		using qsp_tools::golden_search::GoldenConfig;
		auto neg_phi = [&](Real x) -> Real { return -eval_f(x); };
		auto cfg = GoldenConfig<Real>{.tolerance = golden_tol,
		                              .max_iterations = 1000,
		                              .verbose_output = false};
		auto opt = golden_section_minimise(neg_phi, best.L, best.U, cfg);
		if (opt) {
			Real x = *opt;
			Real v = eval_f(x);
			if (v >= best.best_val) {
				best.best_val = v;
				best.best_x = x;
			}
		}
	}

	return {best.best_val, best.best_x};
}

// Adaptive, multi-peak "brute" sup search on a circle |z-c|=R (boundary of the
// disc).
// - Coarse theta grid -> keep top-K arcs -> refine L levels on theta ->
// (optional) golden polish.
template <typename P, typename Real>
static auto brute_sup_disc(P const& p,
                           std::complex<Real> c,
                           Real R,
                           int initial_M = 2049,  // theta samples
                           int topK = 8,
                           int levels = 8,
                           int refine_M = 2048,
                           bool golden_polish = true,
                           Real golden_tol = machine_threshold<Real>())
		-> std::pair<Real, std::complex<Real>> {
	using C = std::complex<Real>;
	using std::abs;
	Real const twoPi = Real(2) * std::numbers::pi_v<Real>;
	auto wrap = [&](Real th) -> Real {
		Real t = std::fmod(th, twoPi);
		return (t < Real(0)) ? (t + twoPi) : t;
	};
	auto z_of = [&](Real th) -> C {
		return c + C(R * std::cos(th), R * std::sin(th));
	};
	auto phi = [&](Real th) -> Real { return abs(p.evaluate(z_of(th))); };

	struct Arc {
		Real L{}, U{};  // angles, L<=U in [0,2π); if wrap occurs, we split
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
		// handle wrap by splitting into [L,2π] U [0,U]
		if (a.U < a.L) {
			Arc left{Real(0), a.U, a.best_val, a.best_th};
			Arc right{a.L, twoPi, a.best_val, a.best_th};
			left = scan(left.L, left.U, left);
			right = scan(right.L, right.U, right);
			return (left.best_val >= right.best_val) ? left : right;
		}
		return scan(a.L, a.U, a);
	};

	// initial full arc
	Arc best{Real(0), twoPi};
	best = sample_arc(best, initial_M);

	std::vector<Arc> cur;
	cur.reserve(static_cast<size_t>(topK));
	cur.push_back(best);

	for (int lev = 0; lev < levels; ++lev) {
		std::vector<Arc> next;
		next.reserve(static_cast<size_t>(3 * cur.size()));
		Real span = twoPi / Real(Real(6) * (lev + 1));  // conservative shrinking

		auto mk_arc = [&](Real center) -> Arc {
			Real L = wrap(center - span);
			Real U = wrap(center + span);
			// normalize to possibly wrapped [L,U]
			return Arc{L, U};
		};

		for (auto const& a : cur) {
			next.push_back(mk_arc(a.best_th));
			next.push_back(mk_arc(wrap((Real(3) * a.L + a.U) / Real(4))));
			next.push_back(mk_arc(wrap((a.L + Real(3) * a.U) / Real(4))));
		}

		for (auto& a : next)
			a = sample_arc(a, refine_M);

		std::ranges::sort(next, [](auto const& A, auto const& B) {
			return A.best_val > B.best_val;
		});

		// pick topK arcs, prefer non-overlapping (measured on circle)
		auto arc_overlap = [&](Arc const& x, Arc const& y) -> bool {
			auto to_intervals = [&](Arc const& t) {
				if (t.U >= t.L)
					return std::array<std::pair<Real, Real>, 2>{
							{{t.L, t.U}, {Real(-1), Real(-1)}}};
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
			if (!overlaps)
				picked.push_back(a);
			if (static_cast<int>(picked.size()) >= topK)
				break;
		}
		if (picked.empty())
			picked.push_back(best);
		cur.swap(picked);

		if (cur.front().best_val > best.best_val)
			best = cur.front();
	}

	// Optional polish with your golden-search on the best arc (split if wrapped)
	if (golden_polish) {
		using qsp_tools::golden_search::golden_section_minimise;
		using qsp_tools::golden_search::GoldenConfig;
		auto neg_phi = [&](Real th) -> Real { return -phi(th); };
		auto cfg = GoldenConfig<Real>{.tolerance = golden_tol,
		                              .max_iterations = 1000,
		                              .verbose_output = false};

		auto polish_arc = [&](Arc a) {
			if (a.U < a.L) {
				if (auto r = golden_section_minimise(neg_phi, Real(0), a.U, cfg)) {
					Real th = *r, v = phi(th);
					if (v > best.best_val) {
						best.best_val = v;
						best.best_th = th;
					}
				}
				if (auto r = golden_section_minimise(neg_phi, a.L, twoPi, cfg)) {
					Real th = *r, v = phi(th);
					if (v > best.best_val) {
						best.best_val = v;
						best.best_th = th;
					}
				}
			} else {
				if (auto r = golden_section_minimise(neg_phi, a.L, a.U, cfg)) {
					Real th = *r, v = phi(th);
					if (v > best.best_val) {
						best.best_val = v;
						best.best_th = th;
					}
				}
			}
		};
		polish_arc(best);
	}

	return {best.best_val, z_of(best.best_th)};
}

// Random polynomial factory (sets sensible basis params)
template <typename Poly, typename RNG>
Poly random_poly(int deg, RNG& rng) {
	using Scalar = typename Poly::scalar_type;
	using Real = real_t<Scalar>;

	auto rand_real = [&](Real lo, Real hi) { return urand<Real>(rng, lo, hi); };

	Eigen::VectorX<Scalar> c(deg + 1);
	if constexpr (std::is_same_v<Scalar, std::complex<double>>) {
		for (int i = 0; i <= deg; ++i) {
			c[i] = Scalar(rand_real(-1.0, 1.0), rand_real(-1.0, 1.0));
		}
	} else {
		for (int i = 0; i <= deg; ++i) {
			c[i] = rand_real(-1.0, 1.0);
		}
	}

	if constexpr (Poly::basis_v == Basis::Hermite) {
		return Poly{std::move(c), 0,
		            BasisParams<Real>::hermite(HermiteConvention::Physicists)};
	} else if constexpr (Poly::basis_v == Basis::Laguerre) {
		return Poly{std::move(c), 0,
		            BasisParams<Real>::laguerre(Real(0.3)).value()};
	} else if constexpr (Poly::basis_v == Basis::Jacobi) {
		return Poly{std::move(c), 0,
		            BasisParams<Real>::jacobi(Real(0.2), Real(0.4)).value()};
	} else {
		return Poly{std::move(c)};
	}
}
}  // namespace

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
		return Poly{std::move(c), 0, {.hermite_kind = 1}};  // physicists
	} else if constexpr (Poly::basis_v == Basis::Laguerre) {
		return Poly{std::move(c), 0, {.laguerre_alpha = Real(0.3)}};
	} else if constexpr (Poly::basis_v == Basis::Jacobi) {
		return Poly{
				std::move(c), 0, {.jacobi_alpha = Real(0.2), .jacobi_beta = Real(0.4)}};
	} else {
		return Poly{std::move(c)};
	}
}
}  // namespace
// ------------------------------------------------------------------------------------------
// Interval sup-norm: monomial sanity checks
// ------------------------------------------------------------------------------------------

TEST_CASE("sup_norm_on_interval (Monomial<double>): simple polynomials",
          "[unit][supnorm][interval]") {
	using P = Monomial<double>;

	SECTION("Constant polynomial") {
		P p({3.25}, 0);
		auto got = sup_norm_on_interval(p, -5.0, 2.0);
		REQUIRE(got.has_value());
		CHECK_THAT(got->value, Matchers::WithinAbs(3.25, 1e-8));
		CHECK_THAT(got->x_argmax, Matchers::WithinAbs(-5.0, 1e-8));
	}

	SECTION("Linear |ax+b| on [a,b] -> max at an endpoint") {
		// p(x) = 2x - 1 on [0, 1] -> max |p| = max(|-1|, |1|) = 1
		P p({-1.0, 2.0});
		auto got = sup_norm_on_interval(p, 0.0, 1.0);
		REQUIRE(got.has_value());
		CHECK_THAT(got->value, Matchers::WithinAbs(1.0, 1e-8));
	}

	SECTION("Quadratic with interior critical point") {
		// p(x)=x^2 - 1 on [-2,2]: |p| achieves max at endpoints (3)
		P p({-1.0, 0.0, 1.0});
		auto got = sup_norm_on_interval(p, -2.0, 2.0);
		REQUIRE(got.has_value());
		CHECK_THAT(got->value, Matchers::WithinAbs(3.0, 1e-8));
	}

	SECTION("Quartic: compare with brute force") {
		// p(x)=x^4 - 3x^3 + 2x -1 on [0,2]
		P p({-1.0, 2.0, 0.0, -3.0, 1.0});
		auto got = sup_norm_on_interval(p, 0.0, 2.0);
		REQUIRE(got.has_value());
		auto ref = brute_sup_interval(p, 0.0, 2.0);
		REQUIRE_THAT(got->value, Matchers::WithinAbs(ref.first, 1e-8));
		// argmax may differ slightly, but |P| should match closely
		CHECK_THAT(std::abs(p.evaluate(got->x_argmax)),
		           Matchers::WithinAbs(ref.first, 1e-8));
	}
}

// ------------------------------------------------------------------------------------------
// Interval sup-norm: other bases (Chebyshev / Hermite / Laguerre / Jacobi)
// ------------------------------------------------------------------------------------------

TEST_CASE("sup_norm_on_interval: Chebyshev/Hermite/Laguerre/Jacobi vs brute",
          "[unit][supnorm][interval][bases]") {
	// Keep degrees modest for conditioning
	SECTION("Chebyshev<double> on [-1,1]") {
		using T = Chebyshev<double>;
		T p({0.5, -1.2, 0.8, -0.3, 0.1});
		auto got = sup_norm_on_interval(p, -1.0, 1.0);
		REQUIRE(got.has_value());
		auto ref = brute_sup_interval(p, -1.0, 1.0);
		CHECK_THAT(got->value, Matchers::WithinAbs(ref.first, 1e-8));
	}

	SECTION("Hermite<double> (physicists) on [-2,2]") {
		using He = Hermite<double>;
		He p({0.3, -0.4, 0.2, 0.1}, 0, {.hermite_kind = 1});
		auto got = sup_norm_on_interval(p, -2.0, 2.0);
		REQUIRE(got.has_value());
		auto ref = brute_sup_interval(p, -2.0, 2.0);
		CHECK_THAT(got->value, Matchers::WithinAbs(ref.first, 1e-8));
	}

	SECTION("Laguerre<double> on [0,4]") {
		using La = Laguerre<double>;
		La p({1.0, -0.75, 0.5, -0.25}, 0, {.laguerre_alpha = 0.25});
		auto got = sup_norm_on_interval(p, 0.0, 4.0);
		REQUIRE(got.has_value());
		auto ref = brute_sup_interval(p, 0.0, 4.0);
		CHECK_THAT(got->value, Matchers::WithinAbs(ref.first, 1e-8));
	}

	SECTION("Jacobi<double> on [0,4]") {
		using Ja = Jacobi<double>;
		Ja p({0.2, 0.1, -0.05, 0.02}, 0, {.jacobi_alpha = 0.1, .jacobi_beta = 0.3});
		auto got = sup_norm_on_interval(p, 0.0, 4.0);
		REQUIRE(got.has_value());
		auto ref = brute_sup_interval(p, 0.0, 4.0);
		CHECK_THAT(got->value, Matchers::WithinAbs(ref.first, 1e-8));
	}
}

// ------------------------------------------------------------------------------------------
// Disc sup-norm (complex): maximum modulus principle on boundary
// ------------------------------------------------------------------------------------------

TEST_CASE(
		"sup_norm_on_disc_golden (Monomial<std::complex<double>>): correctness",
		"[unit][supnorm][disc][golden]") {
	using Pc = Monomial<std::complex<double>>;

	SECTION("Constant polynomial and R=0 edge case") {
		Pc p_const({{2.0, -1.0}});
		auto res1 = sup_norm_on_disc<std::complex<double>, Basis::Monomial>(
				p_const, {0.0, 0.0}, 1.5);
		REQUIRE(res1.has_value());
		auto eval_1 = p_const.evaluate(std::complex{0.0, 0.0});
		CHECK_THAT(res1->value, Matchers::WithinAbs(std::abs(eval_1), 1e-8));
		auto res2 = sup_norm_on_disc<std::complex<double>, Basis::Monomial>(
				p_const, {0.3, -0.2}, 0.0);
		REQUIRE(res2.has_value());
		std::complex<double> px = {0.3, -0.2};
		auto eval_2 = p_const.evaluate(px);
		CHECK_THAT(res2->value, Matchers::WithinAbs(std::abs(eval_2), 1e-8));
	}

	SECTION("Quadratic: compare against dense boundary sampling") {
		// P(z) = 1 + (0.5 - 0.2i) z + (0.1 + 0.3i) z^2
		Pc::Vec c(3);
		c << std::complex<double>(1.0, 0.0), std::complex<double>(0.5, -0.2),
				std::complex<double>(0.1, 0.3);
		Pc p{c};

		std::complex<double> center(0.2, -0.1);
		double R = 1.3;

		// coarse sampling to pick brackets; golden search refines
		auto cfg = qsp_tools::golden_search::GoldenConfig<double>{
				.tolerance = 1e-10, .max_iterations = 400};
		auto got = sup_norm_on_disc<std::complex<double>, Basis::Monomial>(
				p, center, R,
				/*coarse_N=*/1024,
				/*refine_peaks=*/8, cfg);
		REQUIRE(got.has_value());

		auto ref = brute_sup_disc(p, center, R);
		CHECK_THAT(got->value, Matchers::WithinRel(ref.first, 1e-6));
		// Check that the reported point is on the circle (within tolerance)
		double dist = std::abs(got->z_argmax - center);
		CHECK_THAT(dist, Matchers::WithinRel(R, 1e-6));
	}
}

TEST_CASE("sup_norm_on_disc_golden: other bases (Chebyshev complex)",
          "[unit][supnorm][disc][golden][bases]") {
	using Tc = Chebyshev<std::complex<double>>;

	// P(z) = 0.7 + (1.0+0.5i) T1 + (-0.4+0.2i) T2 + (0.1-0.3i) T3
	Tc p({{0.7, 0.0}, {1.0, 0.5}, {-0.4, 0.2}, {0.1, -0.3}});

	std::complex<double> center(-0.3, 0.4);
	double R = 0.9;

	auto cfg = qsp_tools::golden_search::GoldenConfig<double>{
			.tolerance = 1e-10, .max_iterations = 600};
	auto got = sup_norm_on_disc<std::complex<double>, Basis::Chebyshev>(
			p, center, R,
			/*coarse_N=*/1536,
			/*refine_peaks=*/10, cfg);
	REQUIRE(got.has_value());

	auto ref = brute_sup_disc(p, center, R);
	CHECK_THAT(got->value, Matchers::WithinRel(ref.first, 1e-6));
}

TEST_CASE("sup_norm_on_disc_golden: invalid inputs handled",
          "[unit][supnorm][disc][golden][errors]") {
	using Pc = Monomial<std::complex<double>>;
	Pc p({{1.0, 0.0}, {0.3, 0.2}, {-0.1, 0.05}});

	// Negative radius -> error
	auto bad = sup_norm_on_disc<std::complex<double>, Basis::Monomial>(
			p, {0.0, 0.0}, -1.0);
	CHECK_FALSE(bad.has_value());
}

// ------------------------------------------------------------------------------------------
// Cross-check: interval vs brute for random small polynomials (monomial)
// ------------------------------------------------------------------------------------------

// Type list for interval tests (double + complex)
template <class T>
struct TypeTag {
	using type = T;
};

using IntervalTypes = std::tuple<Monomial<double>,
                                 Monomial<std::complex<double>>,
                                 Chebyshev<double>,
                                 Chebyshev<std::complex<double>>,
                                 Hermite<double>,
                                 Hermite<std::complex<double>>,
                                 Laguerre<double>,
                                 Laguerre<std::complex<double>>,
                                 Jacobi<double>,
                                 Jacobi<std::complex<double>>>;

TEMPLATE_LIST_TEST_CASE(
		"sup_norm_on_interval: random polynomials across bases & scalars vs "
		"adaptive brute",
		"[unit][supnorm][interval][random][param][!mayfail]",
		IntervalTypes) {
	using Poly = TestType;
	using Scalar = typename Poly::scalar_type;
	using Real = real_t<Scalar>;

	// RNG
	std::mt19937 rng(getSeed());

	// Degree selection per basis (higher for monomial/chebyshev; modest for
	// others)
	int deg = GENERATE(3, 4, 5, 6, 8, 10, 12, 16);
	if constexpr (Poly::basis_v == Basis::Laguerre ||
	              Poly::basis_v == Basis::Jacobi) {
		deg = GENERATE(3, 4, 5, 6, 7, 8, 10, 12, 16);
	}

	// Build random polynomial
	Poly p = random_poly<Poly>(deg, rng);

	// Interval choice: Laguerre/Jacobi prefer positive domain; others mixed
	Real a = (Poly::basis_v == Basis::Laguerre || Poly::basis_v == Basis::Jacobi)
	             ? Real(0.0)
	             : Real(-1.5);
	Real b = (Poly::basis_v == Basis::Laguerre || Poly::basis_v == Basis::Jacobi)
	             ? Real(4.5)
	             : Real(2.2);

	// Compute via sup_norm_on_interval
	auto got = sup_norm_on_interval(p, a, b);
	REQUIRE(got.has_value());

	// Adaptive brute oracle (careful but finite)
	auto ref = brute_sup_interval(p, a, b,
	                              /*initial_N=*/1025,
	                              /*topK=*/6,
	                              /*levels=*/4,
	                              /*refine_N=*/1025,
	                              /*golden_polish=*/true,
	                              /*golden_tol=*/Real(1e-11));

	// Tolerance: random polys can be gnarly; keep relative slack modest.
	// We also allow a small absolute margin to tolerate near-zeros.
	double rel = 1e-2;  // 2%
	INFO("deg=" << deg << " basis=" << static_cast<int>(Poly::basis_v));
	CHECK_THAT(static_cast<double>(got->value),
	           Matchers::WithinRel(static_cast<double>(ref.first), rel));
}

// ============================ Disc tests =====================================

// Only complex scalars are valid for the disc maximization entry point.
using DiscTypes = std::tuple<Monomial<std::complex<double>>,
                             Chebyshev<std::complex<double>>,
                             Hermite<std::complex<double>>,
                             Laguerre<std::complex<double>>,
                             Jacobi<std::complex<double>>>;

TEMPLATE_LIST_TEST_CASE(
		"sup_norm_on_disc_golden: random complex polynomials across bases vs "
		"adaptive boundary brute",
		"[unit][supnorm][disc][random][param][!mayfail]",
		DiscTypes) {
	using Poly = TestType;
	using Scalar = typename Poly::scalar_type;
	using Real = real_t<Scalar>;
	using C = std::complex<Real>;

	std::mt19937 rng(getSeed());

	int deg = GENERATE(2, 3, 4, 5, 6, 7, 8, 10, 12, 14, 16);
	if constexpr (Poly::basis_v == Basis::Laguerre ||
	              Poly::basis_v == Basis::Jacobi) {
		deg = GENERATE(2, 3, 4, 5, 6, 7, 8, 10, 12, 14, 16);
	}

	Poly p = random_poly<Poly>(deg, rng);

	C center(urand<Real>(rng, Real(-0.6), Real(0.6)),
	         urand<Real>(rng, Real(-0.6), Real(0.6)));
	Real R = urand<Real>(rng, Real(0.2), Real(1.5));

	auto cfg = qsp_tools::golden_search::GoldenConfig<Real>{
			.tolerance = Real(1e-10), .max_iterations = 600, .verbose_output = false};

	auto got = sup_norm_on_disc<Scalar, Poly::basis_v>(p, center, R,
	                                                   /*coarse_N=*/1536,
	                                                   /*refine_peaks=*/10, cfg);
	REQUIRE(got.has_value());

	auto ref = brute_sup_disc(p, center, R,
	                          /*initial_M=*/4096,
	                          /*topK=*/8,
	                          /*levels=*/8,
	                          /*refine_M=*/4096,
	                          /*golden_polish=*/true,
	                          /*golden_tol=*/Real(1e-11));

	// Similar tolerance as interval; sometimes boundary has very sharp spikes.
	double rel = 1e-2;  // 1%
	INFO("deg=" << deg << " basis=" << static_cast<int>(Poly::basis_v));
	CHECK_THAT(static_cast<double>(got->value),
	           Matchers::WithinRel(static_cast<double>(ref.first), rel));

	// Sanity: reported point lies on the circle.
	double dist = std::abs(got->z_argmax - center);
	CHECK_THAT(dist, Matchers::WithinAbs(static_cast<double>(R), 1e-8));
}

// ============================================================================
// Laurent basis: interval & disc sup-norm tests
// ============================================================================

TEST_CASE("sup_norm_on_interval (Laurent<double>): pole at 0 → infinity",
          "[unit][supnorm][interval][laurent][real]") {
	using PL = Laurent<double>;
	// p(x) = 1 + 2 x^{-1}  (offset = -1 → coeffs[-1]=2, coeffs[0]=1)
	Eigen::VectorXd c(2);
	c << 2.0, 1.0;  // exponents: -1, 0
	PL p{c, /*offset=*/-1};

	auto got = sup_norm_on_interval(p, -1.0, 1.0);
	REQUIRE(got.has_value());
	CHECK(std::isinf(static_cast<double>(got->value)));
	CHECK_THAT(got->x_argmax, Catch::Matchers::WithinAbs(0.0, 1e-12));
}

TEST_CASE(
		"sup_norm_on_interval (Laurent<double>): finite interval not touching 0",
		"[unit][supnorm][interval][laurent][real]") {
	using PL = Laurent<double>;
	// p(x) with exponents k = -2..2 (offset=-2)
	// p(x) = 1.0 * x^{-2} + (-0.5) * x^{-1} + 0.0 + 2.0 * x + (-1.0) * x^2
	Eigen::VectorXd c(5);
	c << 1.0, -0.5, 0.0, 2.0, -1.0;  // k = -2,-1,0,1,2
	PL p{c, /*offset=*/-2};

	double a = 0.5, b = 2.0;  // 0 not in [a,b] → bounded
	auto got = sup_norm_on_interval(p, a, b);
	REQUIRE(got.has_value());

	auto ref = brute_sup_interval(p, a, b,
	                              /*initial_N=*/2049,
	                              /*topK=*/6,
	                              /*levels=*/6,
	                              /*refine_N=*/2049,
	                              /*golden_polish=*/true,
	                              /*golden_tol=*/1e-12);
	CHECK_THAT(got->value, Catch::Matchers::WithinRel(ref.first, 1e-6));
	CHECK_THAT(std::abs(p.evaluate(got->x_argmax)),
	           Catch::Matchers::WithinRel(ref.first, 1e-6));
}

TEST_CASE(
		"sup_norm_on_interval (Laurent<double>): Laurent with nonnegative support "
		"(poly-like)",
		"[unit][supnorm][interval][laurent][real]") {
	using PL = Laurent<double>;
	// offset=0, behaves like a regular polynomial in Laurent storage.
	// p(x) = -1 + 2x + 0x^2 - 3x^3 + x^4 on [0,2]
	Eigen::VectorXd c(5);
	c << -1.0, 2.0, 0.0, -3.0, 1.0;
	PL p{c, /*offset=*/0};

	auto got = sup_norm_on_interval(p, 0.0, 2.0);
	REQUIRE(got.has_value());
	auto ref = brute_sup_interval(p, 0.0, 2.0);
	CHECK_THAT(got->value, Catch::Matchers::WithinAbs(ref.first, 1e-8));
}

// ------------------- complex interval (adaptive refinement path)
// -------------------

TEST_CASE(
		"sup_norm_on_interval (Laurent<std::complex<double>>): finite vs brute",
		"[unit][supnorm][interval][laurent][complex]") {
	using PLC = Laurent<std::complex<double>>;
	using C = std::complex<double>;

	// exponents k = -2..2 (offset=-2), complex coefficients
	Eigen::VectorXcd c(5);
	c << C(0.5, -0.2), C(-0.8, 0.1), C(0.3, 0.0), C(1.1, -0.4), C(-0.2, 0.6);
	PLC p{c, /*offset=*/-2};

	double a = 0.4, b = 1.7;  // avoid 0
	auto got = sup_norm_on_interval(p, a, b,
	                                {.initial_M = 1537,
	                                 .topK = 6,
	                                 .levels = 6,
	                                 .refine_M = 1537,
	                                 .golden_polish = true,
	                                 .golden_tol = 1e-11});
	REQUIRE(got.has_value());

	auto ref = brute_sup_interval(p, a, b,
	                              /*initial_N=*/2049,
	                              /*topK=*/8,
	                              /*levels=*/6,
	                              /*refine_N=*/2049,
	                              /*golden_polish=*/true,
	                              /*golden_tol=*/1e-11);

	CHECK_THAT(static_cast<double>(got->value),
	           Catch::Matchers::WithinRel(static_cast<double>(ref.first),
	                                      1e-2));  // 1–2% slack
}

TEST_CASE(
		"sup_norm_on_interval (Laurent<std::complex<double>>): pole at 0 → "
		"infinity",
		"[unit][supnorm][interval][laurent][complex]") {
	using PLC = Laurent<std::complex<double>>;
	using C = std::complex<double>;
	// p(z) = 1 + (0.7-0.3i) z^{-1}
	Eigen::VectorXcd c(2);
	c << C(0.7, -0.3), C(1.0, 0.0);  // k=-1,0
	PLC p{c, /*offset=*/-1};

	auto got = sup_norm_on_interval(p, -0.5, 0.5);
	REQUIRE(got.has_value());
	CHECK(std::isinf(static_cast<double>(got->value)));
	CHECK_THAT(got->x_argmax, Catch::Matchers::WithinAbs(0.0, 1e-12));
}

// ---------------------------- disc (complex only) ----------------------------

TEST_CASE(
		"sup_norm_on_disc_golden (Laurent<std::complex<double>>): finite disc not "
		"containing 0",
		"[unit][supnorm][disc][laurent][complex]") {
	using PLC = Laurent<std::complex<double>>;
	using C = std::complex<double>;

	// exponents k = -2..3  (offset=-2)
	Eigen::VectorXcd c(6);
	c << C(0.4, -0.1), C(-0.6, 0.2), C(0.8, 0.0), C(0.2, -0.3), C(-0.1, 0.25),
			C(0.05, -0.05);
	PLC p{c, /*offset=*/-2};

	C center(0.8, -0.5);
	double R = 0.2;  // |center| > R → disc does NOT contain 0
	auto got = sup_norm_on_disc(p, center, R,
	                            {.initial_M = 2048,
	                             .topK = 8,
	                             .levels = 8,
	                             .refine_M = 2048,
	                             .golden_polish = true,
	                             .golden_tol = 1e-11});
	REQUIRE(got.has_value());

	auto ref = brute_sup_disc(p, center, R,
	                          /*initial_M=*/4096,
	                          /*topK=*/8,
	                          /*levels=*/8,
	                          /*refine_M=*/4096,
	                          /*golden_polish=*/true,
	                          /*golden_tol=*/1e-11);

	CHECK_THAT(static_cast<double>(got->value),
	           Catch::Matchers::WithinRel(static_cast<double>(ref.first), 1e-2));
	// point should be on the circle
	CHECK_THAT(std::abs(got->z_argmax - center),
	           Catch::Matchers::WithinAbs(R, 1e-8));
}

TEST_CASE(
		"sup_norm_on_disc_golden (Laurent<std::complex<double>>): disc contains 0 "
		"→ infinity",
		"[unit][supnorm][disc][laurent][complex]") {
	using PLC = Laurent<std::complex<double>>;
	using C = std::complex<double>;

	// p(z) = 1 + 0.9 z^{-2} + (0.3-0.2i) z (offset=-2, length=4 gives
	// k=-2,-1,0,1)
	Eigen::VectorXcd c(4);
	c << C(0.9, 0.0), C(0.0, 0.0), C(1.0, 0.0), C(0.3, -0.2);
	PLC p{c, /*offset=*/-2};

	C center(0.05, -0.03);
	double R = 0.2;  // |center| < R → disc contains 0
	auto got = sup_norm_on_disc(p, center, R,
	                            {.initial_M = 1024,
	                             .topK = 6,
	                             .levels = 6,
	                             .refine_M = 2048,
	                             .golden_polish = true,
	                             .golden_tol = 1e-11});
	REQUIRE(got.has_value());
	CHECK(std::isinf(static_cast<double>(got->value)));
	// We also expect the reported z* to be 0 (as per implementation contract)
	CHECK_THAT(got->z_argmax.real(), Catch::Matchers::WithinAbs(0.0, 1e-12));
	CHECK_THAT(got->z_argmax.imag(), Catch::Matchers::WithinAbs(0.0, 1e-12));
}

#include <Eigen/Dense>

#include <catch2/catch_get_random_seed.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>

#include <cmath>
#include <complex>
#include <random>
#include <tuple>

import quest.test.qsp.poly_norm;

using namespace qsp_tools;
using namespace qsp_tools::polynomial;
using namespace Catch;
using namespace test::qsp::poly_norm;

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

#include "poly_norm_test_helpers.hpp"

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
		CHECK(res1->status == DiscSupNormStatus::Exact);

		Pc p_point({{1.0, 0.0}, {0.5, -0.2}});
		auto res2 = sup_norm_on_disc<std::complex<double>, Basis::Monomial>(
				p_point, {0.3, -0.2}, 0.0);
		REQUIRE(res2.has_value());
		std::complex<double> px = {0.3, -0.2};
		auto eval_2 = p_point.evaluate(px);
		CHECK_THAT(res2->value, Matchers::WithinAbs(std::abs(eval_2), 1e-8));
		CHECK(res2->status == DiscSupNormStatus::Exact);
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
		CHECK(got->status == DiscSupNormStatus::Estimated);
		// Check that the reported point is on the circle (within tolerance)
		double dist = std::abs(got->z_argmax - center);
		CHECK_THAT(dist, Matchers::WithinRel(R, 1e-6));
	}
}

TEST_CASE("Legacy scalar disc-norm aggregates default to estimated status",
          "[unit][supnorm][disc][status]") {
	using Result = DiscSupNormResultGS<std::complex<double>>;
	static_assert(std::is_aggregate_v<Result>);

	Result const result{1.0, {1.0, 0.0}, 0.0};
	CHECK(result.status == DiscSupNormStatus::Estimated);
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

TEST_CASE("sup_norm_on_disc propagates golden refinement failures",
          "[unit][supnorm][disc][golden][refinement-errors]") {
	using Pc = Monomial<std::complex<double>>;
	Pc const p{{{1.0, 0.0}, {0.3, 0.2}, {-0.1, 0.05}}};

	SECTION("Malformed optimizer configuration") {
		auto const result = sup_norm_on_disc<std::complex<double>, Basis::Monomial>(
				p, {0.0, 0.0}, 1.0,
				/*coarse_N=*/32,
				/*refine_peaks=*/2, {.tolerance = 0.0, .max_iterations = 100});

		REQUIRE_FALSE(result.has_value());
		REQUIRE(result.error() == PolynomialError::InvalidArgument);
	}

	SECTION("Iteration exhaustion") {
		auto const result = sup_norm_on_disc<std::complex<double>, Basis::Monomial>(
				p, {0.0, 0.0}, 1.0,
				/*coarse_N=*/32,
				/*refine_peaks=*/2, {.tolerance = 1e-12, .max_iterations = 0});

		REQUIRE_FALSE(result.has_value());
		REQUIRE(result.error() == PolynomialError::InvalidArgument);
	}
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

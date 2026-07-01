#include <Eigen/Dense>

#include <catch2/catch_get_random_seed.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>

#include <complex>
#include <random>
#include <tuple>

import quest.test.qsp.poly_norm;

using namespace qsp_tools;
using namespace qsp_tools::polynomial;
using namespace Catch;
using namespace test::qsp::poly_norm;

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

#include "poly_norm_test_helpers.hpp"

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
		"Laurent legacy norm boundaries propagate exponent and resource errors",
		"[unit][supnorm][laurent][resource]") {
	using Error = PolynomialError;
	using RealLaurent = Laurent<double>;
	using ComplexLaurent = Laurent<std::complex<double>>;
	using Complex = std::complex<double>;

	auto extreme = RealLaurent::create({1.0}, std::numeric_limits<int>::min());
	REQUIRE(extreme.has_value());
	auto const interval = sup_norm_on_interval(*extreme, 1.0, 2.0);
	REQUIRE_FALSE(interval.has_value());
	CHECK(interval.error() == Error::ExponentRangeOverflow);

	auto high_order = ComplexLaurent::create({Complex{1.0, 0.0}}, 128);
	REQUIRE(high_order.has_value());
	qsp_tools::polynomial::details::laurent::SupNormConfig<double> const
			overflowing{.initial_M = 3,
	                .topK = std::numeric_limits<int>::max(),
	                .levels = std::numeric_limits<int>::max(),
	                .refine_M = 3,
	                .golden_polish = false};
	auto const complex_interval =
			sup_norm_on_interval(*high_order, 0.5, 1.0, overflowing);
	REQUIRE_FALSE(complex_interval.has_value());
	CHECK(complex_interval.error() == Error::ResourceOverflow);
	auto const disc =
			sup_norm_on_disc(*high_order, Complex{2.0, 0.0}, 0.25, overflowing);
	REQUIRE_FALSE(disc.has_value());
	CHECK(disc.error() == Error::ResourceOverflow);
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
	CHECK(got->status == DiscSupNormStatus::Estimated);
	// point should be on the circle
	CHECK_THAT(std::abs(got->z_argmax - center),
	           Catch::Matchers::WithinAbs(R, 1e-8));
}

TEST_CASE(
		"sup_norm_on_disc (Laurent<std::complex<double>>): high-degree sampled "
		"path returns its maximizing root",
		"[unit][supnorm][disc][laurent][complex][sampled]") {
	using PLC = Laurent<std::complex<double>>;
	using C = std::complex<double>;

	constexpr int high_order = 2000;
	constexpr std::size_t sample_count = 4 * high_order;
	constexpr std::size_t maximizing_index = 123;
	double const expected_theta = 2.0 * std::numbers::pi *
	                              static_cast<double>(maximizing_index) /
	                              static_cast<double>(sample_count);
	C const expected_root{std::cos(expected_theta), std::sin(expected_theta)};

	Eigen::VectorXcd coefficients = Eigen::VectorXcd::Zero(high_order + 1);
	coefficients[0] = C{1.0, 0.0};
	coefficients[1] = std::polar(1.0, -expected_theta);
	coefficients[high_order] =
			std::polar(0.25, -static_cast<double>(high_order) * expected_theta);
	PLC const p{std::move(coefficients), /*offset=*/0};

	auto const got = sup_norm_on_disc(p, C{}, 1.0);
	REQUIRE(got.has_value());
	CHECK_THAT(got->value, Catch::Matchers::WithinAbs(2.25, 1e-10));
	CHECK(got->status == DiscSupNormStatus::Estimated);
	CHECK_THAT(got->theta, Catch::Matchers::WithinAbs(expected_theta, 1e-12));
	CHECK_THAT(got->z_argmax.real(),
	           Catch::Matchers::WithinAbs(expected_root.real(), 1e-12));
	CHECK_THAT(got->z_argmax.imag(),
	           Catch::Matchers::WithinAbs(expected_root.imag(), 1e-12));
	CHECK_THAT(std::abs(p.evaluate(got->z_argmax)),
	           Catch::Matchers::WithinAbs(got->value, 1e-10));
}

TEST_CASE(
		"sup_norm_on_disc (Laurent<std::complex<double>>): the FFT shortcut is "
		"restricted to the exact unit disc",
		"[unit][supnorm][disc][laurent][complex][sampled]") {
	using PLC = Laurent<std::complex<double>>;
	using C = std::complex<double>;

	constexpr int high_order = 2000;
	double const radius = 1.0 - 5e-15;
	Eigen::VectorXcd coefficients = Eigen::VectorXcd::Zero(high_order + 1);
	coefficients[high_order] = C{1.0, 0.0};
	PLC const p{std::move(coefficients), /*offset=*/0};

	auto const got = sup_norm_on_disc(p, C{}, radius,
	                                  {.initial_M = 4,
	                                   .topK = 1,
	                                   .levels = 0,
	                                   .refine_M = 4,
	                                   .golden_polish = false});
	REQUIRE(got.has_value());
	CHECK_THAT(std::abs(got->z_argmax),
	           Catch::Matchers::WithinAbs(radius, 2e-16));
	CHECK_THAT(got->value,
	           Catch::Matchers::WithinRel(std::pow(radius, high_order), 1e-12));
	CHECK_THAT(std::abs(p.evaluate(got->z_argmax)),
	           Catch::Matchers::WithinRel(got->value, 1e-12));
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
	CHECK(got->status == DiscSupNormStatus::Exact);
	// We also expect the reported z* to be 0 (as per implementation contract)
	CHECK_THAT(got->z_argmax.real(), Catch::Matchers::WithinAbs(0.0, 1e-12));
	CHECK_THAT(got->z_argmax.imag(), Catch::Matchers::WithinAbs(0.0, 1e-12));
}

//
// Created by Erich Essmann on 20/08/2025.
//
#include "config/eigen.hpp"

#include <catch2/benchmark/catch_benchmark.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>

#include <Eigen/Dense>

#include <fmt/format.h>
#include <boost/multiprecision/cpp_bin_float.hpp>
#include <array>
#include <cmath>
#include <complex>
#include <limits>
#include <map>
#include <numbers>
#include <random>
#include <ranges>
#include <range/v3/range/conversion.hpp>
#include <range/v3/view/transform.hpp>
#include <type_traits>

#include "dct.hpp"
#include "formatter.hpp"
#include "polynomial.hpp"

using namespace qsp_tools;
using namespace Catch;
using namespace Catch::Matchers;

namespace {
// ------------------------------------------------------------------------------------------
// Helpers
// ------------------------------------------------------------------------------------------
template <typename T>
auto rand_real(std::mt19937& rng, T lo = T(-1), T hi = T(1)) -> T {
	std::uniform_real_distribution<T> dist(lo, hi);
	return dist(rng);
}

template <typename Scalar>
auto naive_monomial_convolution(polynomial::Monomial<double> const& p,
                                polynomial::Monomial<double> const& q)
		-> polynomial::Monomial<Scalar> {
	int n = p.size(), m = q.size();
	Eigen::VectorX<Scalar> c = Eigen::VectorX<double>::Zero(n + m - 1);
	for (int i = 0; i < n; ++i) {
		for (int j = 0; j < m; ++j) {
			c[i + j] += p.coeffs_dense()[i] * q.coeffs_dense()[j];
		}
	}
	polynomial::Monomial<Scalar> out(std::move(c));
	return out;
}

template <typename Scalar>
auto cheb_identity_product(polynomial::Chebyshev<Scalar> const& a,
                           polynomial::Chebyshev<Scalar> const& b)
		-> polynomial::Chebyshev<Scalar> {
	int na = a.size(), nb = b.size();
	Eigen::VectorX<Scalar> c = Eigen::VectorX<Scalar>::Zero(na + nb - 1);
	for (int i = 0; i < na; ++i)
		for (int j = 0; j < nb; ++j) {
			auto prod = a.coeffs_dense()[i] * b.coeffs_dense()[j];
			c[i + j] += Scalar(0.5) * prod;
			c[std::abs(i - j)] += Scalar(0.5) * prod;
		}
	return polynomial::Chebyshev<Scalar>(std::move(c));
}

template <typename Poly>
auto slow_eval_roots(Poly const& p, std::size_t n)
		-> std::vector<std::complex<real_t<typename Poly::scalar_type>>> {
	using Scalar = typename Poly::scalar_type;
	using real_type = real_t<Scalar>;
	using complex_type = std::complex<real_type>;

	if (n == 0) [[unlikely]] {
		spdlog::error("roots of unity: n must be positive, n -> {}", n);
		return {};
	}

	// Optimize for small cases
	if (n == 1) [[unlikely]] {
		return {complex_type{p.evaluate(real_type{1})}};
	}

	if (n == 2) [[unlikely]] {
		return {
				complex_type{p.evaluate(real_type{1})},  // ω₀ = 1
				complex_type{p.evaluate(real_type{-1})}  // ω₁ = -1
		};
	}

	return polynomial::generate_roots_of_unity<real_type>(n) |
	       ranges::views::transform([&p](complex_type root) {
					 return complex_type{p.evaluate(root)};
				 }) |
	       ranges::to_vector;
}

template <std::ranges::sized_range ActualRange,
          std::ranges::sized_range ExpectedRange,
          typename Tolerance>
void require_range_close(ActualRange const& actual,
                         ExpectedRange const& expected,
                         Tolerance const& tolerance) {
	using std::abs;

	REQUIRE(std::ranges::size(actual) == std::ranges::size(expected));
	REQUIRE_THAT(actual,
	             Matchers::RangeEquals(
									 expected, [&tolerance](auto const& lhs, auto const& rhs) {
										 return abs(lhs - rhs) <= tolerance;
									 }));
}
}  // namespace
// ------------------------------------------------------------------------------------------
// Tests
// ------------------------------------------------------------------------------------------

TEST_CASE("Monomial: addition, subtraction, scalar multiply",
          "[unit][polynomial]") {
	using P = polynomial::Monomial<double>;
	P p({1.0, 2.0, 3.0});  // 1 + 2x + 3x^2
	P q({-1.0, 1.0});      // -1 + x

	auto s = (p + q).value();
	REQUIRE(s.size() == 3);
	require_range_close(
			std::vector(s.coeffs_dense().begin(), s.coeffs_dense().end()),
			std::vector<double>{0.0, 3.0, 3.0}, 1e-12);

	auto d = (p - q).value();
	require_range_close(
			std::vector(d.coeffs_dense().begin(), d.coeffs_dense().end()),
			std::vector<double>{2.0, 1.0, 3.0}, 1e-12);

	auto t = 2.0 * p;
	require_range_close(
			std::vector(t.coeffs_dense().begin(), t.coeffs_dense().end()),
			std::vector<double>{2.0, 4.0, 6.0}, 1e-12);
}

TEST_CASE("Monomial: addition, subtraction, scalar multiply - Boost",
          "[unit][polynomial][boost]") {
	namespace bn = boost::multiprecision;
	using P = polynomial::Monomial<bn::cpp_bin_float_100>;
	auto const tol = bn::cpp_bin_float_100("1e-30");
	P p({1.0, 2.0, 3.0});  // 1 + 2x + 3x^2
	P q({-1.0, 1.0});      // -1 + x

	auto s = (p + q).value();
	REQUIRE(s.size() == 3);
	require_range_close(
			std::vector(s.coeffs_dense().begin(), s.coeffs_dense().end()),
			std::vector<bn::cpp_bin_float_100>{0.0, 3.0, 3.0}, tol);

	auto d = (p - q).value();
	require_range_close(
			std::vector(d.coeffs_dense().begin(), d.coeffs_dense().end()),
			std::vector<bn::cpp_bin_float_100>{2.0, 1.0, 3.0}, tol);

	auto t = 2.0 * p;
	require_range_close(
			std::vector(t.coeffs_dense().begin(), t.coeffs_dense().end()),
			std::vector<bn::cpp_bin_float_100>{2.0, 4.0, 6.0}, tol);
}

TEST_CASE("Monomial: FFT product equals naive convolution",
          "[unit][polynomial]") {
	using P = polynomial::Monomial<double>;
	std::mt19937 rng(123);
	for (int trial = 0; trial < 10; ++trial) {
		int const n = 5 + (trial % 5);
		int const m = 4 + ((trial + 2) % 5);
		Eigen::VectorXd a(n), b(m);
		for (int i = 0; i < n; ++i)
			a[i] = rand_real<double>(rng, -1.0, 1.0);
		for (int j = 0; j < m; ++j)
			b[j] = rand_real<double>(rng, -1.0, 1.0);
		P p(a), q(b);
		auto pq_fft = (p * q).value();
		auto pq_ref = naive_monomial_convolution<double>(p, q);
		require_range_close(
				std::vector(pq_fft.coeffs_dense().begin(), pq_fft.coeffs_dense().end()),
				std::vector(pq_ref.coeffs_dense().begin(), pq_ref.coeffs_dense().end()),
				1e-10);
	}
}

TEST_CASE(
		"Laurent: coeffs map view, offset range, derivative/integral index shift",
		"[unit][polynomial]") {
	using PL = polynomial::Laurent<double>;
	PL L({1.0, 0.0, 2.0, -1.0}, -2);  // x^{-2} + 2 x^0 - x^1
	auto [emin, emax] = L.allocated_range();
	REQUIRE(emin == -2);
	REQUIRE(emax == 1);

	auto mp = L.coeffs();  // map view
	REQUIRE(mp.size() == 4);
	REQUIRE_THAT(mp.at(-2), Matchers::WithinRel(1.0));
	REQUIRE_THAT(mp.at(-1), Matchers::WithinRel(0.0));
	REQUIRE_THAT(mp.at(0), Matchers::WithinRel(2.0));
	REQUIRE_THAT(mp.at(1), Matchers::WithinRel(-1.0));

	auto d = L.derivative().value();
	auto [dmin, dmax] = d.allocated_range();
	REQUIRE(dmin == -3);  // offset - 1
	REQUIRE(dmax == 0);
	// check one sample: d/dx x^{-2} = -2 x^{-3}
	REQUIRE_THAT(d.at(-3), Matchers::WithinRel(-2.0));

	// integral should fail if a_{-1} != 0
	polynomial::Laurent<double> Lbad({0.0, 3.0}, -2);  // 3 x^{-1}
	auto i_bad = Lbad.integral();
	REQUIRE_FALSE(i_bad);

	// integral ok otherwise
	auto i_ok = L.integral();
	REQUIRE(i_ok);
	REQUIRE(i_ok->offset() == -1);
}

// TEST_CASE("Laurent: schwarz_transform involutive") {
//   using PLC = polynomial::Laurent<std::complex<double>>;
//   PLC L({{1.0, 1.0}, {0.0, 0.0}, {-1.0, 2.0}}, -1);
//   auto S1 = L.schwarz_transform();
//   auto S2 = S1.schwarz_transform();
//   spdlog::debug("s1: {}", S1);
//   spdlog::debug("s2: {}", S2);
//
//   // should return to original coefficients and offset
//   REQUIRE(S2.offset() == L.offset());
//   REQUIRE(S2.size() == L.size());
//   for (int i = 0; i < L.size(); ++i) {
// 	REQUIRE_THAT(S2.coeffs_dense()[i].real(),
// 				 Matchers::WithinRel(L.coeffs_dense()[i].real()));
// 	REQUIRE_THAT(S2.coeffs_dense()[i].imag(),
// 				 Matchers::WithinRel(L.coeffs_dense()[i].imag()));
//   }
// }

TEST_CASE("Support, min/max order, symmetry (regular & Laurent)",
          "[unit][polynomial]") {
	using P = polynomial::Monomial<double>;
	P p({1.0, 1.0, 1e-16, 2.0});  // tiny ~0
	auto S = p.support(1e-12);
	REQUIRE(S.size() == 3);
	REQUIRE(S[0] == 0);
	REQUIRE(S[1] == 1);
	REQUIRE(S[2] == 3);
	REQUIRE(p.min_order().value_or(-1) == 0);
	REQUIRE(p.max_order().value_or(-1) == 3);
	REQUIRE_FALSE(p.is_symmetric());

	using PL = polynomial::Laurent<std::complex<double>>;
	PL L({{1.0, 0.0}, {0.0, 0.0}, {1.0, 0.0}},
	     -1);  // a_{-1}=1, a_0=0, a_1=1 -> symmetric (a_k == conj a_-k)
	REQUIRE(L.is_symmetric());
}

TEST_CASE("fmt pretty printer chooses variable by scalar type",
          "[unit][polynomial]") {
	using PM = polynomial::Monomial<double>;
	using PC = polynomial::Monomial<std::complex<double>>;
	PM pr({1.0, 2.0});  // 1 + 2 x
	PC pc({{1.0, 0.0}, {0.5, 0.5}});
	auto s1 = fmt::format("{}", pr);
	auto s2 = fmt::format("{}", pc);
	spdlog::debug("{}", pr);
	spdlog::debug("{}", pc);
	REQUIRE_THAT(s1, Catch::Matchers::ContainsSubstring("x"));
	REQUIRE_THAT(s2, Catch::Matchers::ContainsSubstring("z"));
}

TEST_CASE("Chebyshev: DCT-based multiply equals pointwise product on [-1,1]",
          "[unit][polynomial]") {
	using T = polynomial::Chebyshev<double>;
	// p = 1 + 2 T1 + 3 T2, q = 2 - T1 + 0.5 T3
	T p({1.0, 2.0, 3.0});
	T q({2.0, -1.0, 0.0, 0.5});
	auto prod = (p * q).value();  // uses orthonormal DCT path

	// Validate by values on dense Chebyshev nodes
	int const M = 50;
	for (int i = 0; i < M; ++i) {
		double x = std::cos((i + 0.5) * std::numbers::pi / M);
		double lhs = prod.evaluate(x);
		double rhs = p.evaluate(x) * q.evaluate(x);
		REQUIRE_THAT(lhs, Matchers::WithinAbs(rhs, 1e-10));
	}

	// Also compare to identity-based product for complex path equivalence
	auto prod_id = cheb_identity_product(p, q);
	// Value-compare on grid; coefficients differ by normalization if transforms
	// differed
	for (int i = 0; i < M; ++i) {
		double x = std::cos((i + 0.5) * std::numbers::pi / M);
		REQUIRE_THAT(prod.evaluate(x),
		             Matchers::WithinAbs(prod_id.evaluate(x), 1e-10));
	}
}

TEST_CASE("Chebyshev <-> Monomial roundtrip") {
	using M = polynomial::Monomial<double>;
	M m({1.0, -2.0, 0.5, 0.75});  // degree 3
	auto t = m.convert_to<polynomial::Basis::Chebyshev>().value();
	auto m2 = t.convert_to<polynomial::Basis::Monomial>().value();
	// Roundtrip should recover coefficients (subject to numerical tolerance)
	require_range_close(
			std::vector(m.coeffs_dense().begin(), m.coeffs_dense().end()),
			std::vector(m2.coeffs_dense().begin(), m2.coeffs_dense().end()), 1e-10);
}

TEST_CASE("Hermite (probabilists) linearization: He1*He1 == He2 + He0",
          "[unit][polynomial]") {
	using He = polynomial::Hermite<double>;
	auto const params = polynomial::BasisParams<double>::hermite(
			polynomial::HermiteConvention::Probabilists);
	He p({0.0, 1.0}, 0, params);  // He_1
	He q({0.0, 1.0}, 0, params);  // He_1
	auto prod = (p * q).value();
	REQUIRE(prod.size() >= 3);
	require_range_close(
			std::vector(prod.coeffs_dense().begin(), prod.coeffs_dense().end()),
			std::vector<double>{1.0, 0.0, 1.0}, 1e-12);
}

TEST_CASE("Hermite (physicists) linearization: H1*H1 == H2 + 2*H0",
          "[unit][polynomial]") {
	using He = polynomial::Hermite<double>;
	Eigen::VectorXd c(2);
	c << 0.0, 1.0;  // basis coefficients
	auto const params = polynomial::BasisParams<double>::hermite(
			polynomial::HermiteConvention::Physicists);
	He p(c, 0, params);
	He q(c, 0, params);
	auto prod = (p * q).value();
	REQUIRE(prod.size() >= 3);
	require_range_close(
			std::vector(prod.coeffs_dense().begin(), prod.coeffs_dense().end()),
			std::vector<double>{2.0, 0.0, 1.0}, 1e-12);
}

TEST_CASE("Derivative & integral (Monomial)", "[unit][polynomial]") {
	using P = polynomial::Monomial<double>;
	P p({1.0, -2.0, 3.0});             // 1 - 2x + 3x^2
	auto dp = p.derivative().value();  // -2 + 6x
	REQUIRE(dp.size() == 2);
	require_range_close(
			std::vector(dp.coeffs_dense().begin(), dp.coeffs_dense().end()),
			std::vector<double>{-2.0, 6.0}, 1e-12);

	auto ip = p.integral().value();  // C + 1x - x^2 + x^3
	REQUIRE(ip.size() == 4);
	auto test_coeff = ip.coeffs_dense().tail(3);
	require_range_close(std::vector(test_coeff.begin(), test_coeff.end()),
	                    std::vector<double>{1.0, -1.0, 1.0}, 1e-12);
}

TEST_CASE("Compose p(q(x)) vs direct evaluation", "[unit][polynomial]") {
	using P = polynomial::Monomial<double>;
	P p({1.0, 2.0, 3.0, -1.0});  // 1 + 2x + 3x^2 - x^3
	P q({0.5, -1.0});            // 0.5 - x
	auto comp = p.compose(q).value();
	for (int i = 0; i < 20; ++i) {
		double x = -1.0 + 0.1 * i;
		double lhs = comp.evaluate(x);
		double rhs = p.evaluate(q.evaluate(x));
		REQUIRE_THAT(lhs, Matchers::WithinAbs(rhs, 1e-10));
	}
}

TEST_CASE("Basis conversions: Monomial <-> Hermite/Laguerre/Jacobi via values",
          "[unit][polynomial]") {
	// keep degrees small for numerical stability
	using M = polynomial::Monomial<double>;
	using He = polynomial::Hermite<double>;
	using La = polynomial::Laguerre<double>;
	using Ja = polynomial::Jacobi<double>;

	M m({0.25, -0.5, 1.0, -0.25});  // cubic
	He he = m.convert_to<polynomial::Basis::Hermite>().value();
	La la = m.convert_to<polynomial::Basis::Laguerre>().value();
	Ja ja = m.convert_to<polynomial::Basis::Jacobi>().value();

	// Round-trip back to monomial
	M m_he = he.convert_to<polynomial::Basis::Monomial>().value();
	M m_la = la.convert_to<polynomial::Basis::Monomial>().value();
	M m_ja = ja.convert_to<polynomial::Basis::Monomial>().value();

	// Compare values on a grid rather than raw coefficients
	for (int i = 0; i < 21; ++i) {
		double x = -0.9 + 0.09 * i;
		REQUIRE_THAT(m.evaluate(x), Matchers::WithinAbs(m_he.evaluate(x), 1e-10));
		// Laguerre domain is [0, ∞); clamp to positive x
		double xp = 0.1 + 0.2 * i;
		REQUIRE_THAT(m.evaluate(xp), Matchers::WithinAbs(m_la.evaluate(xp), 5e-10));

		REQUIRE_THAT(m.evaluate(xp), Matchers::WithinAbs(m_ja.evaluate(xp), 1e-10));
	}
}

TEST_CASE("Chebyshev multiply (complex) falls back to identity rule",
          "[unit][polynomial]") {
	using Tc = polynomial::Chebyshev<std::complex<double>>;
	Tc p({{1.0, 0.0}, {2.0, 1.0}, {0.5, -0.25}});
	Tc q({{0.5, 0.25}, {-1.0, 0.0}});
	auto prod =
			(p * q).value();  // complex triggers identity-based multiply in header
	auto ref = cheb_identity_product(p, q);
	// Value-compare on grid
	for (int i = 0; i < 32; ++i) {
		double x = std::cos((i + 0.5) * std::numbers::pi / 32.0);
		auto pv = p.evaluate(x);
		auto qv = q.evaluate(x);
		auto rv = ref.evaluate(x);
		auto tv = prod.evaluate(x);
		REQUIRE(std::abs((pv * qv - rv)) < 1e-10);
		REQUIRE(std::abs((tv - rv)) < 1e-10);
	}
}

TEST_CASE("trim: Laurent with leading/trailing zeros and negative offset",
          "[unit][polynomial]") {
	using P = polynomial::Laurent<double>;
	// Simulate monomial carrying a negative offset (allowed in your class)
	Eigen::VectorXd c(6);
	c << 0.0, 0.0, 1.0, 2.0, 0.0, 1e-14;  // last is tiny
	P p(c, -3);                           // exponents: -3,-2,-1,0,1,2

	// Before trim
	auto r0 = p.allocated_range();
	REQUIRE(r0.first == -3);
	REQUIRE(r0.second == 2);

	// In-place trim with tol=1e-12
	p.trim(1e-12);

	// Now leading two zeros removed -> offset increases by 2
	auto r1 = p.allocated_range();
	REQUIRE(r1.first == -1);
	REQUIRE(r1.second == 0);  // trailing 0 and tiny 1e-14 removed

	// Coeffs should be [1, 2] for exponents -1, 0
	REQUIRE_THAT(p.at(-1), WithinRel(1.0));
	REQUIRE_THAT(p.at(0), WithinRel(2.0));
}

TEST_CASE("trim: Laurent grows/shrinks and preserves semantics via offset",
          "[unit][polynomial]") {
	using L = polynomial::Laurent<std::complex<double>>;
	// c for exponents -2,-1,0,1,2
	Eigen::VectorXcd c(5);
	c << std::complex<double>{0.0, 0.0}, std::complex<double>{0.0, 0.0},
			std::complex<double>(1.0, 0.0), std::complex<double>{0.0, 0.0},
			std::complex<double>(1e-15, 0.0);
	L z(c, /*offset=*/-2);
	REQUIRE(z.allocated_range().first == -2);
	REQUIRE(z.allocated_range().second == 2);

	// Trim
	z.trim(1e-12);
	auto [emin, emax] = z.allocated_range();
	REQUIRE(emin == 0);  // two leading zeros removed -> offset shifted by +2
	REQUIRE(emax == 0);  // trailing tiny removed as well
	REQUIRE_THAT(z.at(0).real(), WithinRel(1.0));
}

TEST_CASE(
		"trim: Chebyshev/Hermite/Laguerre/Jacobi keep offset=0 but reduce size",
		"[unit][polynomial]") {
	using T = polynomial::Chebyshev<double>;
	T t({0.0, 0.0, 1.0, 0.0, 1e-14});  // degrees 0..4
	t.trim(1e-12);
	auto [emin, emax] = t.allocated_range();
	REQUIRE(emin == 0);
	REQUIRE(emax == 2);  // trimmed to degrees 0..2
	REQUIRE_THAT(t.at(2), WithinRel(1.0));
}

TEST_CASE("trim: zero polynomial normalizes to empty, offset=0",
          "[unit][polynomial]") {
	using P = polynomial::Monomial<double>;
	P p({0.0, 0.0, 0.0}, /*offset=*/-5);
	p.trim(1e-12);
	REQUIRE(p.size() == 0);
	auto [emin, emax] = p.allocated_range();
	REQUIRE(emin == 0);
	REQUIRE(emax == -1);  // your convention for empty
}

TEST_CASE("trim: preserves evaluation (Monomial)", "[unit][polynomial]") {
	using P = polynomial::Monomial<double>;
	// 1 + 2x + 3x^2 with padding
	P p({1.0, 2.0, 3.0, 0.0, 1e-14});  // offset=0
	P q = p.trimmed(1e-12);
	for (int i = -5; i <= 5; ++i) {
		double x = 0.3 * i;
		REQUIRE_THAT(p.evaluate(x), WithinAbs(q.evaluate(x), 1e-12));
	}
}

TEST_CASE("Roots of unity evaluation - basic functionality",
          "[polynomial][roots_of_unity]") {
	using P = polynomial::Monomial<double>;

	SECTION("Constant polynomial") {
		P constant({5.0});
		auto values = constant.evaluate_at_roots_of_unity(4);

		REQUIRE(values.size() == 4);
		for (auto const& val : values) {
			REQUIRE_THAT(val.real(), WithinAbs(5.0, 1e-14));
			REQUIRE_THAT(val.imag(), WithinAbs(0.0, 1e-14));
		}
	}

	SECTION("Linear polynomial P(x) = 2x + 1") {
		P linear({1.0, 2.0});
		auto values = linear.evaluate_at_roots_of_unity(4);

		REQUIRE(values.size() == 4);

		// Check specific values
		// ω₀ = 1:   P(1) = 3
		// ω₁ = i:   P(i) = 2i + 1 = 1 + 2i
		// ω₂ = -1:  P(-1) = -2 + 1 = -1
		// ω₃ = -i:  P(-i) = -2i + 1 = 1 - 2i

		REQUIRE_THAT(values[0].real(), WithinAbs(3.0, 1e-14));
		REQUIRE_THAT(values[0].imag(), WithinAbs(0.0, 1e-14));

		REQUIRE_THAT(values[1].real(), WithinAbs(1.0, 1e-14));
		REQUIRE_THAT(values[1].imag(), WithinAbs(2.0, 1e-14));

		REQUIRE_THAT(values[2].real(), WithinAbs(-1.0, 1e-14));
		REQUIRE_THAT(values[2].imag(), WithinAbs(0.0, 1e-14));

		REQUIRE_THAT(values[3].real(), WithinAbs(1.0, 1e-14));
		REQUIRE_THAT(values[3].imag(), WithinAbs(-2.0, 1e-14));
	}

	SECTION("Quadratic polynomial P(x) = x² - 1") {
		P quadratic({-1.0, 0.0, 1.0});
		auto values = quadratic.evaluate_at_roots_of_unity(8);

		REQUIRE(values.size() == 8);

		// For 8th roots of unity: ω_k = e^(2πik/8) = e^(πik/4)
		// P(ω_k) = ω_k² - 1
		for (std::uint32_t k = 0; k < 8; ++k) {
			double const angle = 2.0 * std::numbers::pi * k / 8.0;
			std::complex<double> const omega_k{std::cos(angle), std::sin(angle)};
			auto const expected = omega_k * omega_k - 1.0;

			REQUIRE_THAT(values[k].real(), WithinAbs(expected.real(), 1e-13));
			REQUIRE_THAT(values[k].imag(), WithinAbs(expected.imag(), 1e-13));
		}
	}
}

TEST_CASE("Monomial real vs slow eval, various n and degrees",
          "[roots_of_unity][monomial]") {
	using Real = double;
	std::mt19937_64 rng(12345);
	std::uniform_real_distribution<Real> U(-2.0, 2.0);

	for (int deg : {0, 1, 2, 7, 17, 31}) {
		polynomial::Monomial<Real> p(Eigen::VectorXd::Zero(deg + 1));
		for (int i = 0; i <= deg; ++i)
			p.coeffs_dense()[i] = U(rng);

		for (std::size_t n : {3U, 4U, 5U, 8U, 9U, 16U, 31U}) {
			auto fast = p.evaluate_at_roots_of_unity(n);
			auto slow = slow_eval_roots(p, n);
			REQUIRE(fast.size() == slow.size());
			for (std::size_t k = 0; k < n; ++k) {
				REQUIRE_THAT(fast[k].real(), WithinAbs(slow[k].real(), 1e-12));
				REQUIRE_THAT(fast[k].imag(), WithinAbs(slow[k].imag(), 1e-12));
			}
		}
	}
}

TEST_CASE("Monomial complex coefficients",
          "[roots_of_unity][monomial][complex]") {
	using Real = double;
	using C = std::complex<Real>;
	polynomial::Monomial<C> p(Eigen::VectorX<C>(4));
	p.coeffs_dense() << C(1, 2), C(-0.5, 3), C(0.25, -1), C(2.0, 0.75);

	for (std::size_t const n : {4U, 7U, 10U}) {
		auto fast = p.evaluate_at_roots_of_unity(n);
		auto slow = slow_eval_roots(p, n);
		for (std::size_t k = 0; k < n; ++k) {
			REQUIRE_THAT(fast[k].real(), WithinAbs(slow[k].real(), 1e-12));
			REQUIRE_THAT(fast[k].imag(), WithinAbs(slow[k].imag(), 1e-12));
		}
	}
}

TEST_CASE("Laurent (negative and positive exponents)",
          "[roots_of_unity][laurent]") {
	using Real = double;
	using C = std::complex<Real>;
	// a(z) = 1.5 z^{-2} - i z^{-1} + 3 + 0.7 z + 2 z^3
	Eigen::VectorX<C> coeffs(6);
	coeffs << C(1.5, 0), C(0, -1), C(3, 0), C(0.7, 0), C(0, 0), C(2, 0);
	// exponents: -2..+3  -> offset=-2
	polynomial::Laurent<C> p(coeffs, -2);

	for (std::size_t const n : {5U, 8U, 12U}) {
		auto fast = p.evaluate_at_roots_of_unity(n);
		auto slow = slow_eval_roots(p, n);
		for (std::size_t k = 0; k < n; ++k) {
			REQUIRE_THAT(fast[k].real(), WithinAbs(slow[k].real(), 1e-12));
			REQUIRE_THAT(fast[k].imag(), WithinAbs(slow[k].imag(), 1e-12));
		}
	}
}

TEST_CASE("Folding case L > n (degree much larger than grid)",
          "[roots_of_unity][folding]") {
	using Real = double;
	polynomial::Monomial<Real> p(
			Eigen::VectorXd::LinSpaced(50, 1.0, 2.0));  // degrees 0..49
	// check several small n (forces real folding)
	for (std::size_t const n : {6U, 7U, 9U}) {
		auto fast = p.evaluate_at_roots_of_unity(n);
		auto slow = slow_eval_roots(p, n);
		for (std::size_t k = 0; k < n; ++k) {
			REQUIRE_THAT(fast[k].real(), WithinAbs(slow[k].real(), 1e-10));
			REQUIRE_THAT(fast[k].imag(), WithinAbs(slow[k].imag(), 1e-10));
		}
	}
}

TEST_CASE("Laurent minimum exponent is constant on a dividing roots grid",
          "[polynomial][roots_of_unity][fft-offset]") {
	using Scalar = std::complex<double>;
	constexpr std::size_t grid = 32768;
	polynomial::Laurent<Scalar> const p({Scalar{1, 0}},
	                                    std::numeric_limits<int>::min());
	auto const values = p.evaluate_at_roots_of_unity(grid);
	REQUIRE(values.size() == grid);
	// INT_MIN is divisible by this grid, so every exact sample equals one.
	double maximum_error{};
	for (auto const& value : values) {
		REQUIRE(std::isfinite(std::abs(value)));
		maximum_error = std::max(maximum_error, std::abs(value - Scalar{1, 0}));
	}
	CHECK(maximum_error <= 1e-12);
}

TEST_CASE("Laurent roots wrap signed offsets without accumulated phase error",
          "[polynomial][roots_of_unity][fft-offset]") {
	using Scalar = std::complex<double>;
	using Reference = std::complex<long double>;
	constexpr int grid = 32768;
	struct ShiftCase {
		int offset;
		int reference_first_power;
	};
	std::array const cases{ShiftCase{0, 0},
	                       ShiftCase{grid - 1, -1},
	                       ShiftCase{-grid - 1, -1},
	                       ShiftCase{2 * grid + 1, 1},
	                       ShiftCase{-2 * grid + 1, 1},
	                       ShiftCase{std::numeric_limits<int>::min() + 1, 1},
	                       ShiftCase{std::numeric_limits<int>::max() - 2, -3}};
	std::array const coefficients{Scalar{0.4, 0.7}, Scalar{-0.2, 0.1},
	                              Scalar{1, 0}};
	for (auto const& example : cases) {
		CAPTURE(example.offset);
		polynomial::Laurent<Scalar> const p(
				{coefficients[0], coefficients[1], coefficients[2]}, example.offset);
		auto const values = p.try_evaluate_at_roots_of_unity(grid);
		REQUIRE(values.has_value());
		REQUIRE(values->size() == static_cast<std::size_t>(grid));
		long double maximum_error{};
		for (std::size_t index = 0; index < values->size(); ++index) {
			// Equivalent small powers keep this direct reference's angles bounded.
			auto const angle = 2 * std::numbers::pi_v<long double> *
			                   static_cast<long double>(index) / grid;
			Reference expected{};
			for (std::size_t term = 0; term < coefficients.size(); ++term) {
				auto const power =
						example.reference_first_power + static_cast<int>(term);
				expected +=
						Reference{coefficients[term].real(), coefficients[term].imag()} *
						std::polar(1.L, angle * power);
			}
			auto const error =
					std::abs(Reference{(*values)[index].real(), (*values)[index].imag()} -
					         expected);
			REQUIRE(std::isfinite(error));
			maximum_error = std::max(maximum_error, error);
		}
		CHECK(maximum_error <= 1e-12L);
	}
}

TEST_CASE("Roots of unity - different polynomial bases",
          "[polynomial][roots_of_unity][bases]") {
	SECTION("Chebyshev polynomial T₂(x) = 2x² - 1") {
		using C = polynomial::Chebyshev<double>;
		C cheb({-1.0, 0.0, 2.0});  // T₂(x) = 2x² - 1

		auto values = cheb.evaluate_at_roots_of_unity(6);
		REQUIRE(values.size() == 6);

		// Verify by direct evaluation
		for (std::uint32_t k = 0; k < 6; ++k) {
			double const angle = 2.0 * std::numbers::pi * k / 6.0;
			std::complex<double> const omega_k{std::cos(angle), std::sin(angle)};
			std::complex<double> const expected = cheb.evaluate(omega_k);

			REQUIRE_THAT(values[k].real(), WithinAbs(expected.real(), 1e-13));
			REQUIRE_THAT(values[k].imag(), WithinAbs(expected.imag(), 1e-13));
		}
	}

	SECTION("Hermite polynomial (physicists)") {
		using H = polynomial::Hermite<double>;
		auto const params = polynomial::BasisParams<double>::hermite(
				polynomial::HermiteConvention::Physicists);
		H hermite({1.0, 0.0, 2.0}, 0, params);  // H₂(x) = 4x² - 2

		auto values = hermite.evaluate_at_roots_of_unity(4);
		REQUIRE(values.size() == 4);

		// Cross-check with direct evaluation
		for (std::uint32_t k = 0; k < 4; ++k) {
			double const angle = 2.0 * std::numbers::pi * k / 4.0;
			std::complex<double> const omega_k{std::cos(angle), std::sin(angle)};
			std::complex<double> const direct = hermite.evaluate(omega_k);

			REQUIRE_THAT(values[k].real(), WithinAbs(direct.real(), 1e-12));
			REQUIRE_THAT(values[k].imag(), WithinAbs(direct.imag(), 1e-12));
		}
	}
}

TEST_CASE("operator[] read returns 0 outside support",
          "[unit][polynomial][accessor]") {
	using P = polynomial::Monomial<double>;
	P p({1.0, 2.0});  // 1 + 2 x
	REQUIRE_THAT(p[-3], WithinRel(0.0));
	REQUIRE_THAT(p[10], WithinRel(0.0));

	using L = polynomial::Laurent<double>;
	L z({0.0, 1.0, 0.0}, -1);  // x^{-1} + x^{+1}
	REQUIRE_THAT(z[-2], WithinRel(0.0));
	REQUIRE_THAT(z[0], WithinRel(1.0));
	REQUIRE_THAT(z[1], WithinRel((0.0)));  // stored zero
}

TEST_CASE("operator[] write grows upward and sets (non-Laurent, nonnegative e)",
          "[unit][polynomial][accessor]") {
	using P = polynomial::Monomial<double>;
	P p({1.0});   // degree 0
	p[5] = 3.14;  // auto-expands to store x^5
	REQUIRE_THAT(p[5], WithinRel((3.14)));
	auto [emin, emax] = p.allocated_range();
	REQUIRE(emin == 0);
	REQUIRE(emax == 5);
}

TEST_CASE("operator[] write negative on non-Laurent warns and no-ops",
          "[unit][polynomial][accessor]") {
	using P = polynomial::Monomial<double>;
	P p({1.0, 2.0});                      // 1 + 2x
	auto before = p;                      // copy
	p[-1] = 7.0;                          // should warn + no-op
	REQUIRE_THAT(p[-1], WithinRel(0.0));  // still out-of-range read returns 0
	REQUIRE_THAT(p[0], WithinRel((before[0])));
	REQUIRE_THAT(p[1], WithinRel((before[1])));
	REQUIRE(p.allocated_range().first == 0);
}

TEST_CASE("operator[] write negative on Laurent grows left",
          "[unit][polynomial][accessor]") {
	using L = polynomial::Laurent<double>;
	L z({1.0}, 0);  // a_0 = 1
	z[-3] = 2.5;    // should prepend zeros and adjust offset
	REQUIRE_THAT(z[-3], WithinRel(2.5));
	auto [emin, emax] = z.allocated_range();
	REQUIRE(emin == -3);
	REQUIRE(emax >= 0);
}

TEST_CASE("operator[] read/write symmetry with operator()",
          "[unit][polynomial][accessor]") {
	using L = polynomial::Laurent<double>;
	L z({0.0, 1.0}, -1);  // x^{-1} + x^0*1
	z[-2] = 4.0;
	REQUIRE_THAT(z[-2], WithinRel(4.0));
	z[3] = -1.0;
	REQUIRE_THAT(z[3], WithinRel(-1.0));
}

TEST_CASE("Edge cases and error handling",
          "[polynomial][roots_of_unity][edge_cases]") {
	using P = polynomial::Monomial<double>;

	SECTION("Zero polynomial") {
		P zero;  // Empty coefficient vector
		auto values = zero.evaluate_at_roots_of_unity(3);

		REQUIRE(values.size() == 3);
		for (auto const& val : values) {
			REQUIRE_THAT(val.real(), WithinAbs(0.0, 1e-15));
			REQUIRE_THAT(val.imag(), WithinAbs(0.0, 1e-15));
		}
	}

	SECTION("n = 1 (trivial case)") {
		P linear({2.0, 3.0});  // P(x) = 3x + 2
		auto values = linear.evaluate_at_roots_of_unity(1);

		REQUIRE(values.size() == 1);
		REQUIRE_THAT(values[0].real(), WithinAbs(5.0, 1e-15));  // P(1) = 5
	}

	SECTION("Invalid n = 0 throws exception") {
		P poly({1.0});
		REQUIRE(poly.evaluate_at_roots_of_unity(0).empty());
	}
}

TEST_CASE("Performance benchmarks",
          "[polynomial][roots_of_unity][!benchmark]") {
	using P = polynomial::Monomial<double>;
	using namespace std::chrono;

	// High-degree polynomial for stress testing
	Eigen::VectorXd coeffs = Eigen::VectorXd::Random(256);
	P poly(coeffs);

	BENCHMARK("Direct evaluation n=512") {
		return poly.evaluate_at_roots_of_unity(512);
	};

	BENCHMARK("With roots output n=256") {
		return poly.roots_of_unity_with_values(256);
	};
}

#include <complex>
#include <format>
#include <map>
#include <optional>
#include <print>
#include <random>
#include <stdexcept>
#include <tuple>
#include <vector>

#include <spdlog/spdlog.h>
#include <catch2/benchmark/catch_benchmark_all.hpp>
#include <catch2/catch_get_random_seed.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>
#include <Eigen/Eigen>

#include "formatter.hpp"
#include "nlft.hpp"
#include "polynomial.hpp"
#include "weiss.hpp"

using namespace qsp_tools;
using namespace qsp_tools::polynomial;
using namespace qsp_tools::nlft;
using namespace Catch;

namespace {

// Random polynomial factory (sets sensible basis params)
template <typename Poly, typename RNG>
auto random_poly(int deg, double eta, RNG& rng) -> Poly {
	using Scalar = typename Poly::scalar_type;
	using Real = real_t<Scalar>;

	auto urand = []<typename T>(RNG& gen, T lo, T hi) -> T {
		std::uniform_real_distribution<T> d(lo, hi);
		return d(gen);
	};

	auto rand_real = [&](Real lo, Real hi) { return urand(rng, lo, hi); };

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
	Poly poly;

	if constexpr (Poly::basis_v == Basis::Hermite) {
		poly = Poly{std::move(c), 0, {.hermite_kind = 1}};  // physicists
	} else if constexpr (Poly::basis_v == Basis::Laguerre) {
		poly = Poly{std::move(c), 0, {.laguerre_alpha = Real(0.3)}};
	} else if constexpr (Poly::basis_v == Basis::Jacobi) {
		poly = Poly{
				std::move(c), 0, {.jacobi_alpha = Real(0.2), .jacobi_beta = Real(0.4)}};
	} else {
		poly = Poly{std::move(c)};
	}
	auto norm_exp = sup_norm_on_disc(poly, {0.0, 0.0}, 1.0);
	if (!norm_exp) {
		return {};
	}
	auto norm = norm_exp.value();

	if (norm.value > eta) {
		return Scalar{(1.0 - eta) / norm.value, 0.0} * poly;
	}
	return poly;
}

// Helper to compute relative error
template <typename Derived>
double compute_L_infinity_error(Eigen::MatrixBase<Derived> const& original,
                                Eigen::MatrixBase<Derived> const& recovered) {
	double orig_norm = original.template lpNorm<Eigen::Infinity>();
	if (orig_norm < 1e-14) {
		// For near-zero vectors, use absolute error
		return (original - recovered).template lpNorm<Eigen::Infinity>();
	}
	return (original - recovered).template lpNorm<Eigen::Infinity>() / orig_norm;
}

}  // namespace

TEST_CASE("Inverse NLFFT: n=1 base case", "[unit][nlft]") {
	using S = std::complex<double>;
	Laurent<S> a_star(Eigen::VectorX<S>::Constant(1, S(1.0, 0.0)), 0, {});
	S g = S(0.3, -0.2);
	double s = std::sqrt(1.0 + std::norm(g));
	Laurent<S> b(Eigen::VectorX<S>::Constant(1, g / S(s)), 0, {});
	a_star = Laurent<S>(Eigen::VectorX<S>::Constant(1, S(1.0 / s, 0.0)), 0, {});

	auto res = nlft::details::inverse_transform_impl(a_star, b);
	REQUIRE(res.has_value());
	REQUIRE(res->gamma.size() == 1);
	// Expected gamma0 = b0/a0
	S expected = b.coeffs_dense()[0] / a_star.coeffs_dense()[0];
	REQUIRE_THAT(std::abs(res->gamma[0] - expected),
	             Matchers::WithinAbs(0.0, 1e-12));
	// Check normalization |xi|^2 + |eta|^2 = 1
	auto xi0 = res->xi.coeffs_dense()[0];
	auto eta0 = res->eta.coeffs_dense()[0];
	REQUIRE_THAT(std::abs(std::norm(xi0) + std::norm(eta0) - 1.0),
	             Matchers::WithinAbs(0.0, 1e-12));
}

TEST_CASE("Round Trip - Known example", "[unit],[nlft]") {
	using S = std::complex<double>;

	std::vector<S> gamma{S{1.0, 0.0}, S{2.0, 0.0}, S{3.0, 0.0}};
	auto nltf_res = nlft::forward_transform(gamma);
	REQUIRE(nltf_res.has_value());

	auto [a_star, b] = nltf_res.value();
	auto weiss_res = weiss::completion(b);
	REQUIRE(weiss_res.has_value());

	auto a = weiss_res.value();
	spdlog::info("a(z): {}", a);
	spdlog::info("b(z): {}", b);

	auto new_nlft_res = nlft::inverse_transform(a, b);
	REQUIRE(new_nlft_res.has_value());

	auto new_gamma = new_nlft_res.value().gamma;
	std::vector<S> expected_gamma{{0.11963298118022456, -3.5285770051036977e-19},
	                              {-0.49999999999999994, 1.5359148010665682e-18},
	                              {0.3588989435406738 - 1.3514290402791214e-18}};
	for (size_t i = 0; i < new_gamma.size(); ++i) {
		REQUIRE_THAT(new_gamma[i].real(),
		             Matchers::WithinAbs(expected_gamma[i].real(), 1e-12));
		REQUIRE_THAT(new_gamma[i].imag(),
		             Matchers::WithinAbs(expected_gamma[i].imag(), 1e-12));
	}
	REQUIRE(new_gamma.size() == gamma.size());

	auto new_poly_res = forward_transform(new_gamma);
	REQUIRE(new_poly_res.has_value());
	auto [new_a, new_b] = new_poly_res.value();
	spdlog::info("a': {}", new_a);
	spdlog::info("b': {}", new_b);

	auto poly_error =
			compute_L_infinity_error(b.coeffs_dense(), new_b.coeffs_dense());
	REQUIRE_THAT(poly_error, Matchers::WithinAbs(0.0, 1e-12));
}

TEST_CASE("Inverse NLFFT: roundtrip", "[unit][nlft][!mayfail]") {
	using S = std::complex<double>;
	using Poly = Laurent<S>;

	int const order = GENERATE(2, 3, 4, 5, 6, 7, 8, 16, 32, 64);
	std::mt19937_64 rng(getSeed());

	for (auto trail = 0; trail < 8; ++trail) {
		Poly b = random_poly<Poly>(order, 0.25, rng);
		auto weiss_res = weiss::completion(b);
		REQUIRE(weiss_res.has_value());

		Poly a = weiss_res.value();
		auto nlift_res = nlft::inverse_transform(a, b);
		REQUIRE(nlift_res.has_value());

		auto& gamma = nlift_res.value().gamma;
		REQUIRE(gamma.size() == static_cast<size_t>(order) + 1U);

		auto nlfft_res = nlft::forward_transform(gamma);
		REQUIRE(nlfft_res.has_value());
		auto [a_star, b_star] = nlfft_res.value();
		auto error =
				compute_L_infinity_error(b.coeffs_dense(), b_star.coeffs_dense());
		REQUIRE(b.offset() == b_star.offset());
		REQUIRE_THAT(error, Matchers::WithinAbs(0.0, 1e-12));
	}
}

TEST_CASE("Inverse NLFFT: very big", "[.][unit][nlft][big]") {
	using S = std::complex<double>;
	using Poly = Laurent<S>;

	int const order = 4000000;
	std::mt19937 rng(getSeed());

	Poly b = random_poly<Poly>(order, 0.50, rng);
	auto weiss_res = weiss::completion(b, 1e-10);
	REQUIRE(weiss_res.has_value());

	Poly a = weiss_res.value();
	auto nlift_res = nlft::inverse_transform(a, b);
	REQUIRE(nlift_res.has_value());

	auto& gamma = nlift_res.value().gamma;
	REQUIRE(gamma.size() == order + 1);

	auto nlfft_res = nlft::forward_transform(gamma);
	REQUIRE(nlfft_res.has_value());
	auto [a_star, b_star] = nlfft_res.value();
	auto error =
			compute_L_infinity_error(b.coeffs_dense(), b_star.coeffs_dense());
	REQUIRE(b.offset() == b_star.offset());
	REQUIRE_THAT(error, Matchers::WithinAbs(0.0, 5e-10));
	spdlog::info("Error: {}", error);
}

TEST_CASE("Weiss + inverse NLFFT recover gamma", "[unit][nlft][weiss]") {
	using S = std::complex<double>;
	std::mt19937_64 rng(777);
	std::uniform_real_distribution<double> U(-0.18, 0.18);
	size_t n = 10;
	std::vector<S> gamma(n);
	for (size_t i = 0; i < n; ++i) {
		gamma[i] = S(U(rng), U(rng));
	}

	auto [a_star_true, b] = forward_transform<S>(gamma).value();
	auto a_star_est = weiss::completion(b);
	REQUIRE(a_star_est.has_value());

	auto inv = inverse_transform<S>(*a_star_est, b);
	REQUIRE(inv.has_value());

	double err = 0.0;
	for (size_t i = 0; i < n; ++i)
		err = std::max(err, std::abs(inv->gamma[i] - gamma[i]));
	REQUIRE(err < 2e-5);
}

namespace {
// Aliases — same as your test
using S = std::complex<double>;
using Poly = Laurent<S>;
}  // namespace

// Build the targets map once (magic-static ensures single construction,
// thread-safe since C++11)
static std::map<int, Poly>& targets() {
	static std::map<int, Poly> cache = [] {
		std::map<int, Poly> m;
		std::mt19937 rng(getSeed());  // your seeded RNG, so this is deterministic
		std::vector<int> const orders = {
				5,    10,    20,    50,    100,    200,    500,    1000,    2000,
				5000, 10000, 20000, 50000, 100000, 200000, 500000, 1000000,
		};

		for (int order : orders) {
			spdlog::error("Generating Benchmark polymonial for order: {}", order);
			m.emplace(order, random_poly<Poly>(order, 0.5, rng));
		}
		return m;
	}();
	return cache;
}

// If inverse_transform is pure/non-mutating, const binding is ideal.
// If it mutates a/b, see note below.
#define POLY_BENCH(_count)                                                     \
	BENCHMARK_ADVANCED("Order: " #_count)(Catch::Benchmark::Chronometer meter) { \
		auto const& entry = targets().at(_count);                                  \
		double tol = (_count < 10000 ? 1e-12 : 1e-10);                             \
		auto const& b = entry;                                                     \
		auto weiss_res = weiss::completion(b, tol);                                \
		REQUIRE(weiss_res.has_value());                                            \
		auto const& a = weiss_res.value();                                         \
		meter.measure([&] { return nlft::inverse_transform(a, b); });              \
	}

TEST_CASE("Benchmark: Inverse Transformation", "[!benchmark][nlft][bench]") {
	POLY_BENCH(5);
	POLY_BENCH(10);
	POLY_BENCH(20);
	POLY_BENCH(50);
	POLY_BENCH(100);
	POLY_BENCH(200);
	POLY_BENCH(500);
	POLY_BENCH(1000);
	POLY_BENCH(2000);
	POLY_BENCH(5000);
	POLY_BENCH(10000);
	POLY_BENCH(20000);
	POLY_BENCH(50000);
	POLY_BENCH(100000);
	POLY_BENCH(200000);
	POLY_BENCH(500000);
	POLY_BENCH(1000000);
}
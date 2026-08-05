#include <cmath>
#include <complex>
#include <initializer_list>
#include <map>
#include <numeric>
#include <optional>
#include <random>
#include <ranges>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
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
#include "nlft_bench_models.hpp"
#include "polynomial.hpp"
#include "random_poly_helpers.hpp"
#include "weiss.hpp"

using namespace qsp_tools;
using namespace qsp_tools::polynomial;
using namespace qsp_tools::nlft;
using namespace Catch;

namespace {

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

template <typename Poly>
auto enforce_contractivity_by_l1(Poly const& poly, double target_sup = 0.5)
		-> Poly {
	using scalar_type = typename Poly::scalar_type;
	using real_type = qsp_tools::real_t<scalar_type>;
	auto const& coeffs = poly.coeffs_dense();
	real_type const l1 =
			std::accumulate(coeffs.begin(), coeffs.end(), real_type{0},
	                    [](real_type acc, scalar_type const& coeff) {
												return acc + std::abs(coeff);
											});

	if (l1 <= real_type{0} || l1 <= static_cast<real_type>(target_sup)) {
		return poly;
	}
	auto const scale = static_cast<real_type>(target_sup) / l1;
	return scalar_type{scale, real_type{0}} * poly;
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

TEST_CASE("Inverse NLFFT: roundtrip", "[unit][nlft]") {
	using S = std::complex<double>;
	using Poly = Laurent<S>;

	int const order = GENERATE(2, 3, 4, 5, 6, 7, 8, 16, 32, 64);
	std::mt19937_64 rng(getSeed());

	for ([[maybe_unused]] auto trial : std::views::iota(0, 8)) {
		Poly b = enforce_contractivity_by_l1(
				test::qsp::random_poly<Poly>(order, 0.25, rng), 0.5);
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

	Poly b = test::qsp::random_poly<Poly>(order, 0.50, rng);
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
	std::ranges::generate(gamma, [&] { return S(U(rng), U(rng)); });

	auto [a_star_true, b] = forward_transform<S>(gamma).value();
	auto a_star_est = weiss::completion(b);
	REQUIRE(a_star_est.has_value());

	auto inv = inverse_transform<S>(*a_star_est, b);
	REQUIRE(inv.has_value());

	double err = 0.0;
	for (auto const i : std::views::iota(size_t{0}, n)) {
		err = std::max(err, std::abs(inv->gamma[i] - gamma[i]));
	}
	REQUIRE(err < 2e-5);
}

namespace {
// Aliases — same as your test
using S = std::complex<double>;
using Poly = Laurent<S>;

struct SolverTarget {
	int degree = 0;
	test::nlft_bench::poly_variant poly;
};

template <typename PolyType>
auto scale_to_eta(PolyType const& poly, double eta = 0.5) -> PolyType {
	auto norm_res = polynomial::sup_norm_on_disc(poly, {0.0, 0.0}, 1.0);
	if (!norm_res || norm_res->value <= 0.0 || norm_res->value <= eta) {
		return poly;
	}
	return S{(1.0 - eta) / norm_res->value, 0.0} * poly;
}

auto make_industrial_inverse() -> polynomial::Monomial<S> {
	Eigen::VectorX<S> coeffs(16);
	coeffs << S{0.0, 0.0}, S{5.687499981705958, 0.0}, S{0.0, 0.0},
			S{-39.00312529727978, 0.0}, S{0.0, 0.0}, S{147.49218470787685, 0.0},
			S{0.0, 0.0}, S{-336.75880901595315, 0.0}, S{0.0, 0.0},
			S{476.1441175137327, 0.0}, S{0.0, 0.0}, S{-407.9015577146133, 0.0},
			S{0.0, 0.0}, S{193.9757595753754, 0.0}, S{0.0, 0.0},
			S{-39.286229787424425, 0.0};
	return scale_to_eta(polynomial::Monomial<S>{std::move(coeffs)}, 0.5);
}

auto make_filter_chebyshev(int degree) -> polynomial::Chebyshev<S> {
	Eigen::VectorX<S> coeffs(degree + 1);
	for (int k = 0; k <= degree; ++k) {
		double const sign = (k % 2 == 0 ? 1.0 : -1.0);
		double const val = 0.15 * std::exp(-0.02 * static_cast<double>(k));
		coeffs[k] = S{sign * val, 0.0};
	}
	return scale_to_eta(polynomial::Chebyshev<S>{std::move(coeffs)}, 0.5);
}

auto make_heat_chebyshev(int degree) -> polynomial::Chebyshev<S> {
	Eigen::VectorX<S> coeffs(degree + 1);
	for (int k = 0; k <= degree; ++k) {
		double const val = 0.2 * std::exp(-0.05 * static_cast<double>(k));
		coeffs[k] = S{val, 0.0};
	}
	return scale_to_eta(polynomial::Chebyshev<S>{std::move(coeffs)}, 0.5);
}

auto solver_targets() -> std::map<std::string, SolverTarget>& {
	static std::map<std::string, SolverTarget> cache = [] {
		std::map<std::string, SolverTarget> out;
		std::mt19937_64 rng(424242ULL);

		auto monomial =
				test::qsp::random_poly<polynomial::Monomial<S>>(200, 0.5, rng);
		out.emplace("random_basis_monomial_d200",
		            SolverTarget{.degree = 200, .poly = monomial});

		auto chebyshev =
				test::qsp::random_poly<polynomial::Chebyshev<S>>(200, 0.5, rng);
		auto chebyshev_m = chebyshev.convert_to<polynomial::Basis::Monomial>();
		if (!chebyshev_m) {
			throw std::runtime_error("chebyshev->monomial conversion failed");
		}
		out.emplace("random_basis_chebyshev_d200",
		            SolverTarget{.degree = 200, .poly = chebyshev_m.value()});

		auto hermite =
				test::qsp::random_poly<polynomial::Hermite<S>>(200, 0.5, rng);
		auto hermite_m = hermite.convert_to<polynomial::Basis::Monomial>();
		if (!hermite_m) {
			throw std::runtime_error("hermite->monomial conversion failed");
		}
		out.emplace("random_basis_hermite_d200",
		            SolverTarget{.degree = 200, .poly = hermite_m.value()});

		auto laguerre =
				test::qsp::random_poly<polynomial::Laguerre<S>>(200, 0.5, rng);
		auto laguerre_m = laguerre.convert_to<polynomial::Basis::Monomial>();
		if (!laguerre_m) {
			throw std::runtime_error("laguerre->monomial conversion failed");
		}
		out.emplace("random_basis_laguerre_d200",
		            SolverTarget{.degree = 200, .poly = laguerre_m.value()});

		auto jacobi = test::qsp::random_poly<polynomial::Jacobi<S>>(200, 0.5, rng);
		auto jacobi_m = jacobi.convert_to<polynomial::Basis::Monomial>();
		if (!jacobi_m) {
			throw std::runtime_error("jacobi->monomial conversion failed");
		}
		out.emplace("random_basis_jacobi_d200",
		            SolverTarget{.degree = 200, .poly = jacobi_m.value()});

		auto laurent =
				test::qsp::random_poly<polynomial::Laurent<S>>(200, 0.5, rng);
		out.emplace("random_basis_laurent_d200",
		            SolverTarget{.degree = 200, .poly = laurent});

		auto industrial_inverse = make_industrial_inverse();
		out.emplace("industrial_inverse_default_kappa2_degree15",
		            SolverTarget{.degree = 15, .poly = industrial_inverse});

		auto industrial_filter = make_filter_chebyshev(127);
		auto industrial_filter_m =
				industrial_filter.convert_to<polynomial::Basis::Monomial>();
		if (!industrial_filter_m) {
			throw std::runtime_error(
					"industrial filter chebyshev->monomial conversion failed");
		}
		out.emplace(
				"industrial_filter_chebyshev_d127",
				SolverTarget{.degree = 127, .poly = industrial_filter_m.value()});

		auto industrial_heat = make_heat_chebyshev(127);
		auto industrial_heat_m =
				industrial_heat.convert_to<polynomial::Basis::Monomial>();
		if (!industrial_heat_m) {
			throw std::runtime_error(
					"industrial heat chebyshev->monomial conversion failed");
		}
		out.emplace("industrial_heat_chebyshev_d127",
		            SolverTarget{.degree = 127, .poly = industrial_heat_m.value()});

		return out;
	}();
	return cache;
}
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

		for (int const order : orders) {
			spdlog::debug("Generating benchmark polynomial for order {}", order);
			m.emplace(order, test::qsp::random_poly<Poly>(order, 0.5, rng));
		}
		return m;
	}();
	return cache;
}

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

#define SOLVER_BENCH(_title, _key)                                       \
	BENCHMARK_ADVANCED(_title)(Catch::Benchmark::Chronometer meter) {      \
		auto const& target = solver_targets().at(_key);                      \
		meter.measure([&] {                                                  \
			auto result =                                                      \
					test::nlft_bench::run_solver_once(target.poly, target.degree); \
			REQUIRE(result.has_value());                                       \
			return result.value();                                             \
		});                                                                  \
	}

TEST_CASE("Benchmark: Inverse Transformation (quick)",
          "[!benchmark][nlft][bench][parity][quick]") {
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
}

TEST_CASE("Benchmark: Inverse Transformation (full)",
          "[.][!benchmark][nlft][bench][parity][full]") {
	POLY_BENCH(50000);
	POLY_BENCH(100000);
	POLY_BENCH(200000);
	POLY_BENCH(500000);
	POLY_BENCH(1000000);
}

TEST_CASE("Benchmark: NLFT solver random basis families",
          "[!benchmark][nlft][bench][solver][basis][quick]") {
	SOLVER_BENCH("random_basis_monomial_d200", "random_basis_monomial_d200");
	SOLVER_BENCH("random_basis_chebyshev_d200", "random_basis_chebyshev_d200");
	SOLVER_BENCH("random_basis_hermite_d200", "random_basis_hermite_d200");
	SOLVER_BENCH("random_basis_laguerre_d200", "random_basis_laguerre_d200");
	SOLVER_BENCH("random_basis_jacobi_d200", "random_basis_jacobi_d200");
	SOLVER_BENCH("random_basis_laurent_d200", "random_basis_laurent_d200");
}

TEST_CASE("Benchmark: NLFT solver industrial families",
          "[!benchmark][nlft][bench][solver][industrial][quick]") {
	SOLVER_BENCH("industrial_inverse_default_kappa2_degree15",
	             "industrial_inverse_default_kappa2_degree15");
	SOLVER_BENCH("industrial_filter_chebyshev_d127",
	             "industrial_filter_chebyshev_d127");
	SOLVER_BENCH("industrial_heat_chebyshev_d127",
	             "industrial_heat_chebyshev_d127");
}

//
// Created by erich on 30/08/2025.
//

#include "config/eigen.hpp"

#include <catch2/benchmark/catch_benchmark.hpp>
#include <catch2/catch_get_random_seed.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>

#include <Eigen/Dense>
#include <format>
#include <print>
#include <random>

#include "polynomial.hpp"
#include "weiss.hpp"

using namespace qsp_tools;
using namespace Catch;

namespace {
template <typename T>
auto urand(std::mt19937& rng, T lo, T hi) -> T {
	std::uniform_real_distribution<T> d(lo, hi);
	return d(rng);
}

// Random polynomial factory (sets sensible basis params)
template <typename RNG>
auto random_poly(int deg, double eta, RNG& rng)
		-> polynomial::Laurent<std::complex<double>> {
	using Scalar = std::complex<double>;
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
	auto poly = polynomial::Laurent(std::move(c));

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
}  // namespace
TEST_CASE("Laurent Polynomial Computation Test", "[unit][weiss][laurent]") {
	using La = polynomial::Laurent<std::complex<double>>;

	Eigen::Index N = 8;
	La orig(
			{{1.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}, {1.0, 0.0}},
			-2);

	// Evaluate at the N-th roots of unity (points on the unit circle)
	auto points = orig.evaluate_at_roots_of_unity(static_cast<std::uint32_t>(N));
	Eigen::VectorXcd const point_vec = Eigen::Map<Eigen::VectorXcd>(
			points.data(), static_cast<Eigen::Index>(points.size()));

	// Compute the Laurent polynomial using laurent_from_circle
	auto poly = weiss::laurent_interpolation(point_vec);
	poly.trim();

	std::vector<double> const orig_coeffs =
			orig.coeffs_dense() |
			ranges::views::transform([](auto val) { return std::abs(val); }) |
			ranges::to_vector;
	std::vector<double> const poly_coeffs =
			poly.coeffs_dense() |
			ranges::views::transform([](auto val) { return std::abs(val); }) |
			ranges::to_vector;

	REQUIRE_THAT(orig_coeffs, Matchers::Approx(poly_coeffs).margin(1e-6));
}

TEST_CASE("Weiss transform: random polynomial", "[unit][weiss][!mayfail]") {
	std::mt19937 rnd(getSeed());

	int const order = GENERATE(2, 3, 4, 5, 6, 7, 8, 16);

	for (int trail = 0; trail < 8; ++trail) {
		auto b = random_poly(order, 0.25, rnd);
		auto a = weiss::completion(b);
		REQUIRE(a.has_value());
		REQUIRE(a->size() == order + 1);

		auto const& poly_a = a.value();

		auto exp =
				((poly_a * poly_a.conjugate()).value() + (b * b.conjugate()).value() -
		     polynomial::Laurent<std::complex<double>>({{1.0, 0.0}}));
		auto exp_norm = std::abs(exp.l2_norm());
		CHECK_THAT(exp_norm, Catch::Matchers::WithinAbs(0.0, 1e-10));
	}
}

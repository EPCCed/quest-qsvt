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
#include <range/v3/range/conversion.hpp>
#include <range/v3/view/transform.hpp>

#include <random>

import qsp;
import quest.test.support;
import quest.test.qsp.random_poly;

using namespace qsp_tools;
using namespace Catch;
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

	REQUIRE_THAT(test::support::range_abs_diffs(orig_coeffs, poly_coeffs),
	             Matchers::AllMatch(Matchers::WithinAbs(0.0, 1e-6)));
}

TEST_CASE("Weiss transform: random polynomial", "[unit][weiss][!mayfail]") {
	std::mt19937 rnd(getSeed());

	int const order = GENERATE(2, 3, 4, 5, 6, 7, 8, 16);

	for (int trail = 0; trail < 8; ++trail) {
		using Poly = polynomial::Laurent<std::complex<double>>;
		auto b = test::qsp::random_poly<Poly>(order, 0.25, rnd);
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

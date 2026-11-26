#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include "native_dispatch.hpp"

namespace bench = test::approximation_bench;

TEST_CASE("Barycentric exchange stores the degree-one cosine minimax polynomial",
          "[approximation][barycentric][barycentric_first]") {
	auto input = bench::Request{};
	input.method = "barycentric_remez";
	input.target = "cosine";
	input.parity = "unrestricted";
	input.physical_domain = {-1, 1};
	input.fitting_set = {{-1, 1}};
	input.degree = 1;
	input.normalization = 2;
	input.strict_slack = 0.0625;
	input.output_scale = 0.46875;
	auto result = bench::construct(input, bench::Sequenced{});
	INFO("failure stage: " << (result.failure ? result.failure->stage : "none"));
	INFO("failure code: " << (result.failure ? result.failure->code : "none"));
	INFO("termination: " << result.optimizer_termination.value_or("absent"));
	REQUIRE_FALSE(result.failure);
	REQUIRE(result.coefficients.size() == 2);
	// On [-1,1], cos(x) ranges monotonically from cos(1) to 1 on
	// either half. Its unique degree-one minimax polynomial is the
	// constant midpoint; the extrema are -1, 0, 1 with alternating error.
	CHECK(std::abs(result.coefficients[0] -
	               0.234375 * (1.0 + std::cos(1.0))) < 1e-14);
	CHECK(std::abs(result.coefficients[1]) < 1e-14);
	CHECK(result.optimizer_termination == "numerical_convergence");
	CHECK_FALSE(result.fitting_uniform_upper_bound);
	CHECK_FALSE(result.minimax_optimality_gap);
	REQUIRE(result.target_point_evaluations);
	CHECK(*result.target_point_evaluations > 0);
}

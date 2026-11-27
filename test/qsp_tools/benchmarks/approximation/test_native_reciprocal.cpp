#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include "native_dispatch.hpp"

TEST_CASE("Explicit reciprocal preserves the physical inverse and odd degree",
          "[approximation][reciprocal][explicit]") {
	auto request = test::approximation_bench::Request{};
	request.method = "sunderhauf_reciprocal";
	request.target = "inverse";
	request.degree = 1;
	request.parity = "odd";
	request.strict_slack = 0.0625;
	request.normalization = 2;
	request.output_scale = 0.46875;
	request.target_parameters.gap = 0.5;
	request.fitting_set = {{-1, -0.5}, {0.5, 1}};
	SECTION("unit physical radius") {}
	SECTION("physical dilation changes the inverse amplitude") {
		request.physical_domain = {-2, 2};
		request.target_parameters.map_radius = 2;
		request.target_parameters.gap = 1;
		request.fitting_set = {{-2, -1}, {1, 2}};
	}
	auto made = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	REQUIRE_FALSE(made.failure);
	REQUIRE(made.coefficients.size() == 2);
	CHECK(made.coefficients[0] == 0);
	// Theorem 1 at n=1, a=1/2 gives 2y; physical x=radius*y
	// requires dividing the approximation by radius to represent 1/x.
	CHECK_THAT(made.coefficients[1], Catch::Matchers::WithinAbs(
			0.9375 / request.target_parameters.map_radius, 1e-15));
	CHECK_FALSE(made.fitting_uniform_upper_bound);
	CHECK_FALSE(made.minimax_optimality_gap);
	CHECK(made.elapsed_ns.has_value());
}

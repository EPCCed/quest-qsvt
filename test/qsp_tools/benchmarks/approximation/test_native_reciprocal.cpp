#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <glaze/glaze.hpp>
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

TEST_CASE("Windowed inverse retains the full product and its requested scale",
          "[approximation][reciprocal][window]") {
	constexpr auto source = R"({
		"method":"windowed_inverse", "target":"inverse", "degree":7,
		"parity":"odd", "normalization":4, "strict_slack":0.0625,
		"output_scale":0.234375, "physical_domain":[-1,1],
		"fitting_set":[[-1,-0.5],[0.5,1]],
		"target_parameters":{"gap":0.5},
		"constructor_parameters":{"window_degree":4,"smoothing":2}
	})";
	auto request = test::approximation_bench::Request{};
	REQUIRE_FALSE(glz::read<glz::opts{.error_on_unknown_keys=false}>(request,source));
	auto made = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	REQUIRE_FALSE(made.failure);
	// Independent Mathematica 60-digit public formulas: g_2(y)=2y-y^3,
	// high-pass complement of Low--Chuang finite erf at half-width3/8.
	constexpr auto raw = std::array{0.0,
			1.055004725095737714492850162102875868,0.0,
			-0.027937474128998320620175789540753309,0.0,
			-0.071915755935477545606444136833175308,0.0,
			0.006924494483302382906478750022266122};
	REQUIRE(made.coefficients.size()==raw.size());
	for (std::size_t j=0; j<raw.size(); ++j) {
		if (j%2==0) CHECK(made.coefficients[j]==0);
		else CHECK_THAT(made.coefficients[j],Catch::Matchers::WithinAbs(
				request.output_scale*raw[j],3e-15));
	}
	CHECK_FALSE(made.fitting_uniform_upper_bound);
	CHECK_FALSE(made.minimax_optimality_gap);
}

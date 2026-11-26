#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <glaze/glaze.hpp>
#include "native_construction.hpp"

TEST_CASE("Analytic isolated filter preserves its hard-peak objective with strict slack",
          "[approximation][analytic_filter][lin_tong]") {
	// Independent exact oracle: R_1(y; 1/8) = 1/65 - (64/65) T_2(y).
	// Strict normalization changes the requested unit peak to amplitude 15/16.
	// Unknown fields are tolerated only here so the pre-extension implementation
	// reaches the existing constructor seam and fails on unsupported behavior.
	constexpr auto source = R"({
		"method":"lin_tong_isolated", "target":"isolated_filter",
		"degree":2, "parity":"even", "output_scale":0.9375,
		"normalization":1, "strict_slack":0.0625,
		"physical_domain":[-1,1],
		"fitting_set":[[-1,-0.125],[0,0],[0.125,1]],
		"target_parameters":{"map_center":0,"map_radius":1,
		                     "center":0,"gap":0.125}
	})";
	auto request = test::approximation_bench::Request{};
	auto parsed = glz::read<glz::opts{.error_on_unknown_keys = false}>(request, source);
	REQUIRE_FALSE(parsed);
	auto made = test::approximation_bench::construction(
			request, hpx::execution::sequenced_executor{});
	REQUIRE_FALSE(made.failure);
	REQUIRE(made.coefficients.size() == 3);
	CHECK_THAT(made.coefficients[0], Catch::Matchers::WithinAbs(3.0 / 208.0, 1e-16));
	CHECK(made.coefficients[1] == 0.0);
	CHECK_THAT(made.coefficients[2], Catch::Matchers::WithinAbs(-12.0 / 13.0, 2e-15));
	CHECK_THAT(made.coefficients[0] - made.coefficients[2],
	           Catch::Matchers::WithinAbs(15.0 / 16.0, 2e-15));
	CHECK(made.elapsed_ns.has_value());
}

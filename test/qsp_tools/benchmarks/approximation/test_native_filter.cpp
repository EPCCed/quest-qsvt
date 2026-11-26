#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <glaze/glaze.hpp>
#include "native_dispatch.hpp"

TEST_CASE(
		"Analytic isolated filter preserves its hard-peak objective with strict "
		"slack",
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
	auto parsed =
			glz::read<glz::opts{.error_on_unknown_keys = false}>(request, source);
	REQUIRE_FALSE(parsed);
	auto made = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	REQUIRE_FALSE(made.failure);
	REQUIRE(made.coefficients.size() == 3);
	CHECK_THAT(made.coefficients[0],
	           Catch::Matchers::WithinAbs(3.0 / 208.0, 1e-16));
	CHECK(made.coefficients[1] == 0.0);
	CHECK_THAT(made.coefficients[2],
	           Catch::Matchers::WithinAbs(-12.0 / 13.0, 2e-15));
	CHECK_THAT(made.coefficients[0] - made.coefficients[2],
	           Catch::Matchers::WithinAbs(15.0 / 16.0, 2e-15));
	CHECK(made.elapsed_ns.has_value());
}

TEST_CASE(
		"Gaussian-damped sign coefficients match an independent high-precision "
		"reference",
		"[approximation][analytic_filter][rule_sign]") {
	auto request = test::approximation_bench::Request{};
	request.method = "rule_gaussian_sign";
	request.target = "sign";
	request.degree = 7;
	request.parity = "odd";
	request.strict_slack = 0.0625;
	request.output_scale = 0.9375;
	request.target_parameters.transition_width = 0.5;
	request.constructor_parameters.smoothing = 2;
	request.fitting_set = {{-1, -0.25}, {0.25, 1}};
	auto made = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	REQUIRE_FALSE(made.failure);
	// Mathematica 15.0.1, 80 decimal digits, Rule Eq. (22), N=7, a=0, k=2.
	constexpr auto raw = std::array{0.0, 1.196097860414894697637460947571445,
	                                0.0, -0.241823341452771802535433624033889,
	                                0.0, 0.053377101429513944215168777216330,
	                                0.0, -0.008507172278733163663641999214927};
	REQUIRE(made.coefficients.size() == raw.size());
	for (std::size_t j = 0; j < raw.size(); ++j) {
		if (j % 2 == 0)
			CHECK(made.coefficients[j] == 0);
		else
			CHECK_THAT(made.coefficients[j],
			           Catch::Matchers::WithinAbs(0.9375 * raw[j], 2e-15));
	}
	CHECK_FALSE(made.fitting_uniform_upper_bound);
	CHECK_FALSE(made.minimax_optimality_gap);
}

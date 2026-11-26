#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <glaze/glaze.hpp>
#include "native_dispatch.hpp"

TEST_CASE("Constrained minimax constructors preserve the bounded inverse problem",
          "[approximation][constrained][inverse]") {
	// Independent exact oracle, Mathematica minimax-checks.wlt:
	// min ||p-1/(2y)|| on [-1,-1/2] U [1/2,1], p=c*T1,
	// subject to |p|<=3/4 on [-1,1], has c=3/4 and error 5/8.
	// Unknown fields are tolerated only for this pre-extension runtime RED.
	constexpr auto source = R"({
		"method":"constrained_lp", "target":"inverse",
		"degree":1, "parity":"odd", "output_scale":0.5,
		"normalization":1, "strict_slack":0.5,
		"physical_domain":[-1,1],
		"fitting_set":[[-1,-0.5],[0.5,1]],
		"constructor_parameters":{"global_bound":0.75,
		  "sampling_nodes":5,"separation_nodes":129,
		  "optimizer_tolerance":1e-10,"max_optimizer_iterations":4096}
	})";
	auto request = test::approximation_bench::Request{};
	auto parsed =
			glz::read<glz::opts{.error_on_unknown_keys = false}>(request, source);
	REQUIRE_FALSE(parsed);
	SECTION("LP constraint generation") { request.method = "constrained_lp"; }
	SECTION("independent active-set exchange") {
		request.method = "constrained_exchange";
	}
	auto made = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	INFO("failure stage: " << (made.failure ? made.failure->stage : "none"));
	INFO("failure code: " << (made.failure ? made.failure->code : "none"));
	INFO("optimizer termination: " << made.optimizer_termination.value_or("none"));
	REQUIRE_FALSE(made.failure);
	REQUIRE(made.coefficients.size() == 2);
	CHECK(made.coefficients[0] == 0);
	CHECK_THAT(made.coefficients[1], Catch::Matchers::WithinAbs(0.75, 2e-10));
	CHECK_THAT(std::abs(0.5 * made.coefficients[1] - 1.0),
	           Catch::Matchers::WithinAbs(0.625, 2e-10));
	CHECK(made.elapsed_ns.has_value());
	CHECK_FALSE(made.fitting_uniform_upper_bound);
	CHECK_FALSE(made.minimax_optimality_gap);
}

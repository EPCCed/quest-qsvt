#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include "native_dispatch.hpp"

namespace bench = test::approximation_bench;
namespace {
auto hamiltonian_request() -> bench::Request {
	auto input = bench::Request{};
	input.method = "jacobi_anger_kapteyn";
	input.target = "hamiltonian_cosine";
	input.parity = "even";
	input.route = "phases";
	input.normalization = 2;
	input.strict_slack = 0.0625;
	input.output_scale = 0.46875;
	input.constructor_parameters.degree_mode = "tolerance";
	input.constructor_parameters.approximation_tolerance = 1e-6;
	input.constructor_parameters.max_degree = 256;
	input.max_iterations = 300;
	return input;
}
}  // namespace

TEST_CASE(
		"Hamiltonian tail search distinguishes retained degree from first omitted "
		"order",
		"[approximation][hamiltonian][tail]") {
	auto input = hamiltonian_request();
	input.target_parameters.effective_time = 64;
	auto const result = bench::construct(input, bench::Sequenced{});
	REQUIRE_FALSE(result.failure);
	REQUIRE(result.first_omitted_order);
	// Independent Mathematica 80-digit enumeration, unscaled tail epsilon=1e-6.
	CHECK(*result.first_omitted_order == 90);
	CHECK(result.coefficients.size() == 90);
	REQUIRE(result.numerical_tail_log_estimate);
	CHECK_THAT(bench::parse_scalar(*result.numerical_tail_log_estimate),
	           Catch::Matchers::WithinAbs(-14.09201065020092020465, 2e-12));
	CHECK_FALSE(result.fitting_uniform_upper_bound);
}

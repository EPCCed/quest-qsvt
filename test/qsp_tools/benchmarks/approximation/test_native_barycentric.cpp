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

TEST_CASE("Barycentric exchange improves a zero-level sine seed to minimax",
          "[approximation][barycentric][barycentric_exchange]") {
	auto input = bench::Request{};
	input.method = "barycentric_remez";
	input.target = "sine";
	input.parity = "unrestricted";
	input.physical_domain = {-1, 1};
	input.fitting_set = {{-1, 1}};
	input.degree = 1;
	input.normalization = 2;
	input.strict_slack = 0.0625;
	input.output_scale = 0.46875;
	input.constructor_parameters.initial_references = {-1, 0, 1};
	input.constructor_parameters.max_optimizer_iterations = 64;
	auto result = bench::construct(input, bench::Sequenced{});
	INFO("failure stage: " << (result.failure ? result.failure->stage : "none"));
	INFO("failure code: " << (result.failure ? result.failure->code : "none"));
	INFO("termination: " << result.optimizer_termination.value_or("absent"));
	REQUIRE_FALSE(result.failure);
	REQUIRE(result.coefficients.size() == 2);
	CHECK(std::abs(result.coefficients[0]) < 1e-10);
	// Independent 70-digit equioscillation solution in the Wolfram test:
	// cos(a)=c, sin(a)-a*c=c-sin(1), with 0<a<1.
	CHECK(std::abs(result.coefficients[1] -
	               0.46875 * 0.88060405438812856099111530564484889) < 1e-10);
	CHECK(result.optimizer_termination == "numerical_convergence");
	REQUIRE(result.barycentric);
	CHECK(result.barycentric->iterations > 1);
	REQUIRE(result.barycentric->sampled_fitting_error);
	CHECK(std::abs(bench::parse_scalar(*result.barycentric->sampled_fitting_error) -
	               0.46875 * 0.03913306958023205433861298401454989) < 1e-7);
	CHECK_FALSE(result.fitting_uniform_upper_bound);
	CHECK_FALSE(result.minimax_optimality_gap);
}

TEST_CASE("Barycentric construction reports bounded reference and search failures",
          "[approximation][barycentric][barycentric_boundaries]") {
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
	auto expected = std::string{};
	auto no_target_calls = false;
	SECTION("distinct exact references coalesce in binary64") {
		input.degree = 2;
		input.constructor_parameters.initial_references = {-1, 0.5, 0.5 + std::ldexp(1.0, -60), 1};
		expected = "invalid_references";
		no_target_calls = true;
	}
	SECTION("scaled weights underflow despite distinct binary64 references") {
		input.degree = 3;
		input.constructor_parameters.initial_references = {-1, 0, 1e-200, 2e-200, 1};
		expected = "unrepresentable_weights";
	}
	SECTION("relative evaluator cancellation exceeds its declared cap") {
		input.degree = 2;
		input.constructor_parameters.initial_references = {-1, 0, 1e-40, 1};
		expected = "ill_conditioned_evaluation";
	}
	SECTION("an incomplete extrema grid is rejected before target evaluation") {
		input.constructor_parameters.sampling_nodes = 2;
		expected = "incomplete_extrema_search";
		no_target_calls = true;
	}
	SECTION("parity constraints are outside the declared approximation space") {
		input.parity = "even";
		expected = "unsupported_request";
		no_target_calls = true;
	}
	SECTION("disconnected fitting sets are unsupported") {
		input.fitting_set = {{-1, -0.5}, {0.5, 1}};
		expected = "unsupported_request";
		no_target_calls = true;
	}
	auto result = bench::construct(input, bench::Sequenced{});
	INFO("failure stage: " << (result.failure ? result.failure->stage : "none"));
	INFO("failure code: " << (result.failure ? result.failure->code : "none"));
	INFO("termination: " << result.optimizer_termination.value_or("absent"));
	REQUIRE(result.failure);
	CHECK(result.failure->stage == "approximation");
	CHECK(result.failure->code == expected);
	CHECK(result.coefficients.empty());
	CHECK_FALSE(result.fitting_uniform_upper_bound);
	CHECK_FALSE(result.minimax_optimality_gap);
	if (no_target_calls) CHECK(result.target_point_evaluations == 0);
}

TEST_CASE("Barycentric iteration exhaustion retains only a complete requested candidate",
          "[approximation][barycentric][barycentric_boundaries]") {
	auto input = bench::Request{};
	input.method = "barycentric_remez";
	input.target = "sine";
	input.parity = "unrestricted";
	input.physical_domain = {-1, 1};
	input.fitting_set = {{-1, 1}};
	input.degree = 1;
	input.normalization = 2;
	input.strict_slack = 0.0625;
	input.output_scale = 0.46875;
	input.constructor_parameters.initial_references = {-1, 0, 1};
	input.constructor_parameters.max_optimizer_iterations = 1;
	input.constructor_parameters.retain_candidate_on_failure = true;
	auto result = bench::construct(input, bench::Sequenced{});
	INFO("failure stage: " << (result.failure ? result.failure->stage : "none"));
	INFO("failure code: " << (result.failure ? result.failure->code : "none"));
	INFO("termination: " << result.optimizer_termination.value_or("absent"));
	REQUIRE(result.failure);
	CHECK(result.failure->code == "nonconvergence");
	CHECK(result.optimizer_termination == "iteration_limit");
	REQUIRE(result.coefficients.size() == 2);
	CHECK(std::abs(result.coefficients[0]) < 1e-14);
	CHECK(std::abs(result.coefficients[1] - input.output_scale * std::sin(1.0)) < 1e-14);
	REQUIRE(result.barycentric);
	CHECK(result.barycentric->iterations == 1);
	CHECK(result.barycentric->sampled_fitting_error.has_value());
	CHECK(result.barycentric->sampled_conversion_error.has_value());
	CHECK_FALSE(result.fitting_uniform_upper_bound);
	CHECK_FALSE(result.minimax_optimality_gap);
	REQUIRE(result.failure->exhausted);
	CHECK(result.failure->exhausted->unit == "iterations");
	CHECK(result.failure->exhausted->available == 1);
	CHECK(result.failure->exhausted->requested == 2);
}

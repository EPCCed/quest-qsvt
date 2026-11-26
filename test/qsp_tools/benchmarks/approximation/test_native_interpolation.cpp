#include "native_dispatch.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cmath>

TEST_CASE(
		"Extrema interpolation constructs a normalized even cosine from point "
		"samples",
		"[approximation][interpolation]") {
	using namespace test::approximation_bench;
	auto request = Request{};
	request.method = "interpolation_extrema_fft";
	request.target = "cosine";
	request.parity = "even";
	request.degree = 8;
	request.normalization = 2;
	request.strict_slack = 0.25;
	auto result = construct(request, Sequenced{});
	REQUIRE_FALSE(result.failure);
	REQUIRE(result.coefficients.size() == 9);
	REQUIRE(result.target_point_evaluations);
	CHECK(*result.target_point_evaluations == 9);
	CHECK_FALSE(result.fitting_uniform_upper_bound);
	CHECK_FALSE(result.minimax_optimality_gap);
	for (std::size_t index = 1; index < result.coefficients.size(); index += 2)
		CHECK(result.coefficients[index] == 0);
	// Independent Bessel expansion c0=3 J0(1)/8 and c2=-3 J2(1)/4.
	CHECK(std::abs(result.coefficients[0] - 0.2869491324592375) < 1e-10);
	CHECK(std::abs(result.coefficients[2] + 0.0861776136989254) < 1e-10);
}

TEST_CASE("Fixed interpolation admits work and bytes before point evaluations",
          "[approximation][interpolation]") {
	using namespace test::approximation_bench;
	auto request = Request{};
	request.method = "interpolation_roots_fft";
	request.target = "cosine";
	request.parity = "even";
	request.degree = 8;
	auto baseline = construct(request, Sequenced{});
	REQUIRE_FALSE(baseline.failure);
	REQUIRE(baseline.charged_work);
	REQUIRE(baseline.peak_workspace_bytes);
	request.max_work = *baseline.charged_work;
	request.max_workspace_bytes = *baseline.peak_workspace_bytes;
	auto exact = construct(request, Sequenced{});
	REQUIRE_FALSE(exact.failure);
	CHECK(exact.coefficients == baseline.coefficients);
	SECTION("one fewer work unit") {
		--request.max_work;
	}
	SECTION("one fewer modeled byte") {
		--request.max_workspace_bytes;
	}
	auto limited = construct(request, Sequenced{});
	REQUIRE(limited.failure);
	CHECK(limited.failure->code == "resource_limit");
	REQUIRE(limited.failure->exhausted);
	CHECK(limited.failure->exhausted->requested ==
	      limited.failure->exhausted->available + 1U);
	CHECK(limited.target_evaluations == 0);
	CHECK(limited.coefficients.empty());
}

TEST_CASE("Interpolation callable clocks are restricted to separate profiling",
          "[approximation][interpolation_profile]") {
	using namespace test::approximation_bench;
	auto request = Request{};
	request.method = "interpolation_extrema_fft";
	request.target = "cosine_sum64";
	request.parity = "even";
	request.degree = 16;
	request.normalization = 4;
	auto timing = construct(request, Sequenced{});
	REQUIRE_FALSE(timing.failure);
	REQUIRE(timing.interpolation);
	CHECK_FALSE(timing.interpolation->target_evaluation_ns);
	CHECK_FALSE(timing.interpolation->transform_ns);
	request.mode = "rss_case";
	auto rss = construct(request, Sequenced{});
	REQUIRE_FALSE(rss.failure);
	REQUIRE(rss.interpolation);
	CHECK_FALSE(rss.interpolation->target_evaluation_ns);
	CHECK_FALSE(rss.interpolation->transform_ns);
	request.mode = "profile";
	auto profile = construct(request, Sequenced{});
	REQUIRE_FALSE(profile.failure);
	REQUIRE(profile.interpolation);
	REQUIRE(profile.interpolation->target_evaluation_ns);
	REQUIRE(profile.interpolation->transform_ns);
	CHECK(*profile.interpolation->target_evaluation_ns >= 0);
	CHECK(*profile.interpolation->transform_ns >= 0);
	CHECK(timing.coefficients == rss.coefficients);
	CHECK(timing.coefficients == profile.coefficients);
}

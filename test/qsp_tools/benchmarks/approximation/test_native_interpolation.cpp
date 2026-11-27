#include "native_dispatch.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cfenv>
#include <cmath>

TEST_CASE(
		"Native interpolation preserves canonical normalization under directed rounding",
		"[approximation][interpolation_normalization]") {
	using namespace test::approximation_bench;
	struct Restore final {
		int mode{std::fegetround()};
		~Restore() { static_cast<void>(std::fesetround(mode)); }
	} restore;
	REQUIRE(restore.mode != -1);
	auto request = Request{};
	request.method = "interpolation_extrema_fft";
	SECTION("extrema") {}
	SECTION("roots") { request.method = "interpolation_roots_fft"; }
	request.target = "cosine";
	request.parity = "even";
	request.degree = 0;
	request.normalization = 3;
	request.strict_slack = 0x1.5555555555555p-1;
	request.output_scale = 0x1.c71c71c71c71dp-4;
	request.constructor_parameters.approximation_tolerance = 0.2;
	request.constructor_parameters.max_degree = 0;
	request.constructor_parameters.sampling_nodes = 3;
	REQUIRE(std::fesetround(FE_UPWARD) == 0);
	CHECK_NOTHROW(metadata(request));
	for (auto const mode : {"fixed", "tolerance"}) {
		CAPTURE(mode, request.method);
		request.constructor_parameters.degree_mode = mode;
		auto result = construct(request, Sequenced{});
		REQUIRE_FALSE(result.failure);
		REQUIRE(result.coefficients.size() == 1);
		// Both degree-zero grids sample cos(0)=1 exactly, so this checks
		// request scaling independently of any transform approximation.
		CHECK(result.coefficients[0] == request.output_scale);
		CHECK(std::fegetround() == FE_UPWARD);
	}
}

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

TEST_CASE(
		"Native interpolation distinguishes completed fixed degree from sampled "
		"tolerance acceptance",
		"[approximation][interpolation]") {
	using namespace test::approximation_bench;
	auto request = Request{};
	request.method = "interpolation_extrema_fft";
	SECTION("extrema") {}
	SECTION("roots") {
		request.method = "interpolation_roots_fft";
	}
	request.target = "cosine";
	request.parity = "even";
	request.degree = 4;
	request.normalization = 4;
	request.constructor_parameters.approximation_tolerance = 1e-8;
	request.constructor_parameters.sampling_nodes = 17;
	request.constructor_parameters.degree_schedule = "doubling";
	request.constructor_parameters.max_degree = 16;
	auto fixed = construct(request, Sequenced{});
	REQUIRE_FALSE(fixed.failure);
	REQUIRE(fixed.interpolation);
	CHECK(fixed.coefficients.size() == 5);
	CHECK_FALSE(fixed.interpolation->sampled_error_estimate);
	request.constructor_parameters.degree_mode = "tolerance";
	auto searched = construct(request, Sequenced{});
	REQUIRE_FALSE(searched.failure);
	REQUIRE(searched.interpolation);
	REQUIRE(searched.interpolation->sampled_error_estimate);
	CHECK(parse_scalar(*searched.interpolation->sampled_error_estimate) <= 1e-8);
	CHECK(searched.coefficients.size() == 9);
	CHECK(searched.interpolation->target_calls ==
	      (request.method == "interpolation_extrema_fft" ? 9U : 13U));
	CHECK(searched.interpolation->validation_calls == 34);
	CHECK(searched.target_point_evaluations ==
	      searched.interpolation->target_calls + 34U);
	CHECK_FALSE(searched.fitting_uniform_upper_bound);
	request.constructor_parameters.max_degree = 4;
	auto exhausted = construct(request, Sequenced{});
	REQUIRE(exhausted.failure);
	REQUIRE(exhausted.failure->exhausted);
	CHECK(exhausted.failure->exhausted->unit == "degree");
	CHECK(exhausted.failure->exhausted->requested == 8);
	CHECK(exhausted.coefficients.empty());
}

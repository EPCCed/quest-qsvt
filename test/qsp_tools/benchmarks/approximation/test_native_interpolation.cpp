#include "native_dispatch.hpp"

#include <catch2/catch_test_macros.hpp>
#include <cmath>

TEST_CASE("Extrema interpolation constructs a normalized even cosine from point samples",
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

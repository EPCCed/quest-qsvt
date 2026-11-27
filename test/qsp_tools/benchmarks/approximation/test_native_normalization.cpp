#include <catch2/catch_test_macros.hpp>
#include <cfenv>
#include <stdexcept>
#include "native_dispatch.hpp"

TEST_CASE(
		"Native metadata rejects a scale inconsistent with constructor "
		"normalization",
		"[approximation][normalization_contract]") {
	auto request = test::approximation_bench::Request{};
	request.normalization = 2;
	request.strict_slack = 0.0625;
	request.output_scale = 0.9375;
	REQUIRE_THROWS_AS(test::approximation_bench::metadata(request),
	                  std::invalid_argument);
	request.output_scale = 0.46875;
	auto row = test::approximation_bench::metadata(request);
	CHECK(row.output_scale_native ==
	      test::approximation_bench::scalar_text(0.46875));
}

TEST_CASE(
		"Native normalization and construction preserve a directed caller mode",
		"[approximation][normalization_rounding]") {
	struct Restore final {
		int mode{std::fegetround()};
		~Restore() { static_cast<void>(std::fesetround(mode)); }
	} restore;
	REQUIRE(restore.mode != -1);
	REQUIRE(std::fesetround(FE_TONEAREST) == 0);
	auto request = test::approximation_bench::Request{};
	request.method = "lin_tong_isolated";
	request.target = "isolated_filter";
	request.degree = 2;
	request.parity = "even";
	request.normalization = 3;
	request.strict_slack = 0x1.5555555555555p-1;
	request.output_scale = 0x1.c71c71c71c71dp-4;
	request.target_parameters.gap = 0.125;
	request.fitting_set = {{-1, -0.125}, {0, 0}, {0.125, 1}};
	auto reference = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	REQUIRE_FALSE(reference.failure);
	REQUIRE(std::fesetround(FE_UPWARD) == 0);
	CHECK_NOTHROW(test::approximation_bench::metadata(request));
	CHECK(std::fegetround() == FE_UPWARD);
	auto directed = test::approximation_bench::construct(
			request, test::approximation_bench::Sequenced{});
	REQUIRE_FALSE(directed.failure);
	CHECK(directed.coefficients == reference.coefficients);
	CHECK(std::fegetround() == FE_UPWARD);
}

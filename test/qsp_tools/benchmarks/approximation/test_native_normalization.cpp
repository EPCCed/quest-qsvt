#include <catch2/catch_test_macros.hpp>
#include <stdexcept>
#include "native_contract.hpp"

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

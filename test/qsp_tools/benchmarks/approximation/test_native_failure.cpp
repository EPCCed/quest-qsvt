#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <glaze/glaze.hpp>
#include "native_construction.hpp"

namespace bench = test::approximation_bench;
namespace {
auto request() -> bench::Request {
	auto value = bench::Request{};
	value.method = "certified_remez";
	value.target = "cosine";
	value.parity = "unrestricted";
	value.physical_domain = {-1, 1};
	value.fitting_set = {{-1, 1}};
	value.normalization = 2;
	value.strict_slack = 0.0625;
	value.output_scale = 0.46875;
	return value;
}

TEST_CASE("Jacobi-Anger fixed construction stores independently checked cosine coefficients",
          "[approximation][hamiltonian][fixed]") {
	auto input = request();
	input.method = "jacobi_anger_fixed";
	input.parity = "even";
	input.degree = 4;
	auto result = bench::construction(input, bench::Sequenced{});
	REQUIRE_FALSE(result.failure);
	REQUIRE(result.coefficients.size() == 5);
	// Mathematica 15.0.1, 40 digits, BesselJ[n,1]; constant is not doubled.
	auto const expected = std::array{0.76519768655796655145, 0.0,
	                                 -0.22980696986380096094, 0.0,
	                                 0.00495327792821991009};
	for (std::size_t n = 0; n < expected.size(); ++n) {
		CAPTURE(n);
		CHECK_THAT(result.coefficients[n], Catch::Matchers::WithinAbs(
		           input.output_scale * expected[n], 2e-16));
	}
}
}  // namespace

TEST_CASE("Approximation child retains result-storage byte exhaustion",
          "[approximation][failure]") {
	auto input = request();
	input.degree = 6;
	input.max_workspace_bytes = 1;
	auto result = bench::construction(input, bench::Sequenced{});
	REQUIRE(result.failure);
	CHECK(result.failure->code == "resource_limit");
	CHECK(result.target_evaluations == 0);
	REQUIRE(result.failure->exhausted);
	CHECK(result.failure->exhausted->unit == "bytes");
	CHECK(result.failure->exhausted->available == 1);
	CHECK(result.failure->exhausted->requested > 1);
}

TEST_CASE("Approximation child serializes a nested Remez resource failure",
          "[approximation][failure]") {
	auto input = request();
	input.degree = 64;
	input.max_workspace_bytes = 4096;
	auto result = bench::construction(input, bench::Sequenced{});
	REQUIRE(result.failure);
	CHECK(result.failure->code == "construction_failure");
	CHECK(result.target_evaluations == 0);
	auto serialized = glz::write_json(*result.failure);
	REQUIRE(serialized);
	CHECK(serialized->find("\"remez_cause\":\"resource_limit\"") !=
	      std::string::npos);
}

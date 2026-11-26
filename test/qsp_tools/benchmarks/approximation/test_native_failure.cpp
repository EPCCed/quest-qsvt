#include <catch2/catch_test_macros.hpp>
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

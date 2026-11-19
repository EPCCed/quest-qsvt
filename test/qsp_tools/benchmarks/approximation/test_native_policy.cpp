#include <catch2/catch_test_macros.hpp>
#include "native_synthesis.hpp"

TEST_CASE("Approximation child preserves the declared per-stage resource caps",
          "[approximation][policy]") {
	auto request = test::approximation_bench::Request{};
	request.max_work = 12345;
	request.max_workspace_bytes = 34567;
	auto const options = test::approximation_bench::policy(request);
	CHECK(options.preparation.max_work == request.max_work);
	CHECK(options.norm.max_work == request.max_work);
	CHECK(options.completion.max_work == request.max_work);
	CHECK(options.nlft.max_work == request.max_work);
	CHECK(options.lowering.max_work == request.max_work);
	CHECK(options.nlft.max_resident_bytes == request.max_workspace_bytes);
	CHECK(options.lowering.max_workspace_bytes == request.max_workspace_bytes);
}

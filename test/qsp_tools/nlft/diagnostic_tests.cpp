#include <expected>
#include <new>
#include <stdexcept>

#include <catch2/catch_test_macros.hpp>

#include "nlft.hpp"

namespace nlft = qsp_tools::nlft;

TEST_CASE("NLFT preserves the first typed recursion failure",
          "[unit][nlft][resource][propagation]") {
	using Result = std::expected<int, nlft::Error>;

	auto const resource = Result{std::unexpected(nlft::Error::ResourceLimit)};
	auto const invalid = Result{std::unexpected(nlft::Error::InvalidInput)};
	auto const success = Result{1};

	auto const left_resource = nlft::details::first_failure(resource, invalid);
	REQUIRE(left_resource);
	CHECK(*left_resource == nlft::Error::ResourceLimit);

	auto const right_resource = nlft::details::first_failure(success, resource);
	REQUIRE(right_resource);
	CHECK(*right_resource == nlft::Error::ResourceLimit);

	auto const deterministic_left =
			nlft::details::first_failure(invalid, resource);
	REQUIRE(deterministic_left);
	CHECK(*deterministic_left == nlft::Error::InvalidInput);
}

TEST_CASE("NLFT public resource boundary maps allocation exceptions",
          "[unit][nlft][resource][allocation]") {
	using Result = std::expected<int, nlft::Error>;

	auto const bad_alloc_result = nlft::details::translate_resource_exceptions(
			[]() -> Result { throw std::bad_alloc{}; });
	REQUIRE_FALSE(bad_alloc_result);
	CHECK(bad_alloc_result.error() == nlft::Error::ResourceLimit);

	auto const length_error_result = nlft::details::translate_resource_exceptions(
			[]() -> Result { throw std::length_error{"injected length error"}; });
	REQUIRE_FALSE(length_error_result);
	CHECK(length_error_result.error() == nlft::Error::ResourceLimit);
}

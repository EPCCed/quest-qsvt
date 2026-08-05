#include <intervals.hpp>

#include <catch2/catch_test_macros.hpp>

#include <string_view>

TEST_CASE("intervals aggregate header exposes a smoke-test API",
          "[intervals]") {
	STATIC_REQUIRE(noexcept(quest_qsvt::intervals::version()));
	STATIC_REQUIRE(quest_qsvt::intervals::version() == std::string_view{"0.1.0"});
}

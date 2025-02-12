#include <catch2/catch_test_macros.hpp>
#include "rapidcheck.h"
#include "rapidcheck/catch.h"

constexpr auto factorial(int n) -> int {
  return n == 0 ? 1 : n * factorial(n - 1);
}

TEST_CASE("Factorials are computed", "[factorial]") {
  REQUIRE(factorial(0) == 1);
  REQUIRE(factorial(1) == 1);
  REQUIRE(factorial(2) == 2);
  REQUIRE(factorial(3) == 6);
  REQUIRE(factorial(10) == 3628800);
}

TEST_CASE("Property based testing", "[math][prop]") {
  rc::prop("My property description", [](int a, int b) {
	// rapidcheck will produce the `a` and `b`
	return (a + b) == (b + a);  // return true for passed test, false for
								// failed test
  });
}


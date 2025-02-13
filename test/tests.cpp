#include <catch2/catch_test_macros.hpp>

import qsp_tools;
import qsvt_tools;

constexpr auto factorial(int n) -> int {
  return n == 0 ? 1 : n * factorial(n - 1);
}

TEST_CASE("Factorials are computed", "[factorial]") {
  qsp_tools::say_hello();
  qsvt_tools::version();
  REQUIRE(factorial(0) == 1);
  REQUIRE(factorial(1) == 1);
  REQUIRE(factorial(2) == 2);
  REQUIRE(factorial(3) == 6);
  REQUIRE(factorial(10) == 3628800);
}
#pragma once
#include "native_dispatch.hpp"
namespace test::approximation_bench {
[[nodiscard]] auto construct_reciprocal(Request const&, Sequenced const&)
		-> Construction;
[[nodiscard]] auto construct_reciprocal(Request const&, Scheduled const&)
		-> Construction;
}  // namespace test::approximation_bench

#pragma once
#include "native_dispatch.hpp"
namespace test::approximation_bench {
[[nodiscard]] auto construct_barycentric(Request const&, Sequenced const&) -> Construction;
[[nodiscard]] auto construct_barycentric(Request const&, Scheduled const&) -> Construction;
}

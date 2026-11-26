#pragma once
#include "native_dispatch.hpp"
namespace test::approximation_bench {
[[nodiscard]] auto construct_hamiltonian(Request const&, Sequenced const&)
    -> Construction;
[[nodiscard]] auto construct_hamiltonian(Request const&, Scheduled const&)
    -> Construction;
}  // namespace test::approximation_bench

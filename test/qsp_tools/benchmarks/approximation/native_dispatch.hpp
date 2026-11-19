#pragma once
#include "../../nlft_bench_executor.hpp"
#include "native_contract.hpp"
namespace test::approximation_bench {
using Sequenced = nlft_bench::ExecutorOwner::SequencedExecutor;
using Scheduled = nlft_bench::ExecutorOwner::ScheduledExecutor;
[[nodiscard]] auto construct(Request const&, Sequenced const&) -> Construction;
[[nodiscard]] auto construct(Request const&, Scheduled const&) -> Construction;
[[nodiscard]] auto run_phase(Request const&, Sequenced const&) -> Row;
[[nodiscard]] auto run_phase(Request const&, Scheduled const&) -> Row;
[[nodiscard]] auto run_control(Request const&, Sequenced const&) -> Row;
[[nodiscard]] auto run_control(Request const&, Scheduled const&) -> Row;
[[nodiscard]] auto profile_phase(Request const&, Sequenced const&) -> Row;
[[nodiscard]] auto profile_phase(Request const&, Scheduled const&) -> Row;
[[nodiscard]] auto profile_control(Request const&, Sequenced const&) -> Row;
[[nodiscard]] auto profile_control(Request const&, Scheduled const&) -> Row;
}  // namespace test::approximation_bench

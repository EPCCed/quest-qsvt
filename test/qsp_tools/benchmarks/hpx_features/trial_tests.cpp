#include "trial.hpp"

#include <catch2/catch_test_macros.hpp>
#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>

#include <array>
#include <complex>
#include <cfenv>
#include <limits>
#include <algorithm>

namespace trial = hpx_feature_trial;
namespace {
class Runtime final {
 public:
	explicit Runtime(std::size_t workers = 2) {
		auto params = hpx::init_params{};
		params.mode = hpx::runtime_mode::local;
		params.cfg = {"hpx.os_threads=" + std::to_string(workers), "hpx.scheduler=local-priority-fifo",
		              "hpx.use_process_mask!=1"};
		REQUIRE(owner_.start(0, nullptr, params));
	}
	~Runtime() { static_cast<void>(owner_.stop()); }
 private:
	hpx::manage_runtime owner_;
};
}

TEST_CASE("Independent exponential blocks preserve every analytic value",
          "[hpx-feature]") {
	auto runtime = Runtime{};
	auto executor = hpx::run_as_hpx_thread([] {
		return trial::graph::make_scheduled_executor(
				hpx::resource::get_thread_pool("default"));
	});
	for (auto const mode : std::array{
	         trial::Mode::individual, trial::Mode::bulk,
	         trial::Mode::chunk_default, trial::Mode::chunk_sized,
	         trial::Mode::sender}) {
		CAPTURE(static_cast<int>(mode));
		auto result = trial::run(mode, executor, trial::Values(16'384, {0, 0}));
		REQUIRE(result.has_value());
		REQUIRE(result->size() == 16'384);
		for (auto const value : *result) {
			CHECK(value == std::complex<double>{1, 0});
		}
	}
}

TEST_CASE("Sender terminal signals become explicit values before the future bridge",
          "[hpx-feature]") {
	auto value = trial::terminal_outcome(trial::Terminal::value);
	REQUIRE(value.has_value());
	CHECK(*value == trial::Values{{1, 0}});
	auto error = trial::terminal_outcome(trial::Terminal::error);
	REQUIRE_FALSE(error.has_value());
	CHECK(error.error().kind == trial::FailureKind::infrastructure);
	auto stopped = trial::terminal_outcome(trial::Terminal::stopped);
	REQUIRE_FALSE(stopped.has_value());
	CHECK(stopped.error().kind == trial::FailureKind::stopped);
}

TEST_CASE("Independent blocks retain the first sample failure and worker environment",
          "[hpx-feature]") {
	auto runtime = Runtime{1};
	auto executor = hpx::run_as_hpx_thread([] {
		return trial::graph::make_scheduled_executor(
				hpx::resource::get_thread_pool("default"));
	});
	auto const original = std::fegetround();
	REQUIRE(std::fesetround(FE_DOWNWARD) == 0);
	auto const established = hpx::async(executor, [] {
		static_cast<void>(std::fesetround(FE_UPWARD));
		static_cast<void>(std::feclearexcept(FE_ALL_EXCEPT));
		return std::pair{std::fegetround(), std::fetestexcept(FE_ALL_EXCEPT)};
	}).get();
	// Establish the pinned runtime baseline before interpreting cross-task
	// observations as evidence of scope restoration. One OS worker alone
	// does not imply this contract for arbitrary coroutine implementations.
	auto const baseline = hpx::async(executor, [] {
		return std::pair{std::fegetround(), std::fetestexcept(FE_ALL_EXCEPT)};
	}).get();
	REQUIRE(baseline == established);
	for (auto const mode : std::array{
	         trial::Mode::individual, trial::Mode::bulk,
	         trial::Mode::chunk_default, trial::Mode::chunk_sized,
	         trial::Mode::sender}) {
		CAPTURE(static_cast<int>(mode));
		auto input = trial::Values(32'768, {0, 0});
		input[3] = {std::numeric_limits<double>::infinity(), 0};
		input[20'000] = input[3];
		auto result = trial::run(mode, executor, std::move(input));
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error().kind == trial::FailureKind::nonfinite);
		CHECK(result.error().index == 3);
		CHECK(std::fegetround() == FE_DOWNWARD);
		auto worker = hpx::async(executor, [] {
			return std::pair{std::fegetround(), std::fetestexcept(FE_ALL_EXCEPT)};
		}).get();
		CHECK(worker.first == FE_UPWARD);
		CHECK(worker.second == 0);
	}
	CHECK(std::fesetround(original) == 0);
}

TEST_CASE("Failure return follows every independent block and restores each candidate scope",
          "[hpx-feature]") {
	auto runtime = Runtime{2};
	auto executor = hpx::run_as_hpx_thread([] {
		return trial::graph::make_scheduled_executor(
				hpx::resource::get_thread_pool("default"));
	});
	auto const original = std::fegetround();
	REQUIRE(std::fesetround(FE_DOWNWARD) == 0);
	for (auto const mode : std::array{
	         trial::Mode::individual, trial::Mode::bulk,
	         trial::Mode::chunk_default, trial::Mode::chunk_sized,
	         trial::Mode::sender}) {
		CAPTURE(static_cast<int>(mode));
		auto input = trial::Values(32'768, {0.125, 0.25});
		input[2] = {std::numeric_limits<double>::infinity(), 0};
		input[30'000] = input[2];
		auto observed = trial::profile(mode, executor, std::move(input));
		REQUIRE_FALSE(observed.result.has_value());
		CHECK(observed.result.error().index == 2);
		REQUIRE(observed.blocks.size() == 8);
		auto end = std::size_t{};
		for (auto const& block : observed.blocks) {
			CHECK(block.block.begin == end);
			CHECK(block.block.end > block.block.begin);
			CHECK(block.begin_ns > 0);
			CHECK(block.end_ns >= block.begin_ns);
			CHECK(block.observed_rounding == FE_DOWNWARD);
			if (mode != trial::Mode::individual) {
				REQUIRE(block.worker_environment_restored.has_value());
				CHECK(*block.worker_environment_restored);
			}
			end = block.block.end;
		}
		CHECK(end == 32'768);
	}
	CHECK(std::fesetround(original) == 0);
}

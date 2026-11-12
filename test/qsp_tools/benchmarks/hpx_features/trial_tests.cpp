#include "trial.hpp"

#include <catch2/catch_test_macros.hpp>
#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>

#include <array>
#include <complex>

namespace trial = hpx_feature_trial;
namespace {
class Runtime final {
 public:
	Runtime() {
		auto params = hpx::init_params{};
		params.mode = hpx::runtime_mode::local;
		params.cfg = {"hpx.os_threads=2", "hpx.scheduler=local-priority-fifo",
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

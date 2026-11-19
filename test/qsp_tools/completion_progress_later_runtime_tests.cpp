#include "completion_progress_later_test_support.hpp"

#include <catch2/catch_test_macros.hpp>
#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <initializer_list>

namespace {

class RuntimeOwner final {
 public:
	RuntimeOwner() {
		auto parameters = hpx::init_params{};
		parameters.mode = hpx::runtime_mode::local;
		parameters.cfg = {"hpx.os_threads=1", "hpx.scheduler=local-priority-fifo"};
#if !defined(__APPLE__)
		parameters.cfg.emplace_back("hpx.use_process_mask!=1");
#endif
		started_ = runtime_.start(0, nullptr, parameters);
	}
	RuntimeOwner(RuntimeOwner const&) = delete;
	auto operator=(RuntimeOwner const&) -> RuntimeOwner& = delete;
	~RuntimeOwner() {
		if (started_)
			static_cast<void>(runtime_.stop());
	}
	[[nodiscard]] auto started() const noexcept -> bool { return started_; }

 private:
	hpx::manage_runtime runtime_;
	bool started_{};
};

}  // namespace

TEST_CASE("Scheduled completion retains identical later resource-stop facts",
          "[unit][weiss][completion][progress-later][scheduled]") {
	using namespace weiss_progress_later_test;
	REQUIRE(hpx::get_runtime_ptr() == nullptr);
	auto runtime = RuntimeOwner{};
	REQUIRE(runtime.started());
	auto executor = hpx::run_as_hpx_thread([] {
		return graph::make_scheduled_executor(
				hpx::resource::get_thread_pool("default"));
	});
	for (auto limit : {Limit::work, Limit::workspace}) {
		CAPTURE(static_cast<int>(limit));
		auto expected =
				check_later_rejection(hpx::execution::sequenced_executor{}, limit);
		auto actual = check_later_rejection(executor, limit);
		CHECK(actual.cause == expected.cause);
		check_same_progress(actual.first, expected.first);
		check_same_progress(actual.rejected, expected.rejected);
	}
}

#include "late_inverse_test_support.hpp"
#include "reuse_retention_test_support.hpp"

TEST_CASE("Scheduled reuse preserves a bound before the next owner rejects",
          "[unit][qsp][pipeline][reuse-retention][scheduled]") {
	constexpr auto scheduled = true;
	CAPTURE(scheduled);
	auto runtime = qsp_pipeline_test::RuntimeOwner{};
	auto executor = hpx::run_as_hpx_thread([] {
		return qsp_tools::execution::make_scheduled_executor(
				hpx::resource::get_thread_pool("default"));
	});
	qsp_pipeline_test::reuse_retention::check_reused_bound(std::move(executor));
}

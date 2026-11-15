#include "late_inverse_test_support.hpp"
#include "reuse_margin_test_support.hpp"

TEST_CASE("Scheduled phase reuse preserves covered directed margins",
          "[unit][qsp][pipeline][reuse-margin][phase][scheduled]") {
	auto runtime = qsp_pipeline_test::RuntimeOwner{};
	auto executor = hpx::run_as_hpx_thread([] {
		return qsp_tools::execution::make_scheduled_executor(
				hpx::resource::get_thread_pool("default"));
	});
	qsp_pipeline_test::reuse_margin::check_margins<
			qsp_tools::solvers::PipelineRoute::phases>(std::move(executor));
}

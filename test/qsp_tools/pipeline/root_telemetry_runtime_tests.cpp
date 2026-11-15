#include "root_telemetry_test_support.hpp"

#include <catch2/catch_test_macros.hpp>

TEST_CASE(
		"Exceptional scheduled phase roots preserve measured inverse telemetry",
		"[unit][qsp][pipeline][evidence][inverse-late][root-telemetry]["
		"scheduled]") {
	auto runtime = qsp_pipeline_test::RuntimeOwner{};
	auto executor = hpx::run_as_hpx_thread([] {
		return qsp_tools::execution::make_scheduled_executor(
				hpx::resource::get_thread_pool("default"));
	});
	qsp_pipeline_test::check_root_failure_preserves_measured_telemetry<
			qsp_tools::solvers::PipelineRoute::phases>(std::move(executor));
}

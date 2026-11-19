#include "analysis_planner_test_support.hpp"

#include <catch2/catch_test_macros.hpp>

TEST_CASE(
		"Scheduled control planner failure preserves numerical output and analysis "
		"selection",
		"[unit][qsp][pipeline][analysis-planner][control][scheduled]") {
	auto runtime = qsp_pipeline_test::RuntimeOwner{};
	auto executor = hpx::run_as_hpx_thread([] {
		return qsp_tools::execution::make_scheduled_executor(
				hpx::resource::get_thread_pool("default"));
	});
	qsp_pipeline_test::check_analysis_planner_failure<
			qsp_tools::solvers::PipelineRoute::controls>(std::move(executor));
}

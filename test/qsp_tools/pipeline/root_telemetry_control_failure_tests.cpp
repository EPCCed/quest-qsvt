#include "root_telemetry_test_support.hpp"

#include <catch2/catch_test_macros.hpp>

TEST_CASE(
		"Exceptional control pipeline roots preserve measured inverse telemetry",
		"[unit][qsp][pipeline][evidence][inverse-late][root-telemetry]") {
	qsp_pipeline_test::check_root_failure_preserves_measured_telemetry<
			qsp_tools::solvers::PipelineRoute::controls>(
			hpx::execution::sequenced_executor{});
}

#include "analysis_planner_test_support.hpp"

#include <catch2/catch_test_macros.hpp>

TEST_CASE(
		"Sequenced control planner failure preserves numerical output and analysis "
		"selection",
		"[unit][qsp][pipeline][analysis-planner][control][sequenced]") {
	qsp_pipeline_test::check_analysis_planner_failure<
			qsp_tools::solvers::PipelineRoute::controls>(
			qsp_tools::execution::SequencedExecutor{});
}

#include "reuse_margin_test_support.hpp"

TEST_CASE("Sequenced control reuse preserves covered directed margins",
          "[unit][qsp][pipeline][reuse-margin][control][sequenced]") {
	qsp_pipeline_test::reuse_margin::check_margins<
			qsp_tools::solvers::PipelineRoute::controls>(
			qsp_tools::execution::SequencedExecutor{});
}

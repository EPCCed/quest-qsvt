#include "reuse_margin_test_support.hpp"

TEST_CASE("Sequenced phase reuse preserves covered directed margins",
          "[unit][qsp][pipeline][reuse-margin][phase][sequenced]") {
	qsp_pipeline_test::reuse_margin::check_margins<
			qsp_tools::solvers::PipelineRoute::phases>(
			qsp_tools::execution::SequencedExecutor{});
}

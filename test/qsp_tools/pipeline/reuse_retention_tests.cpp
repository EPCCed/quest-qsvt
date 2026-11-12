#include "reuse_retention_test_support.hpp"

TEST_CASE("Sequenced reuse preserves a bound before the next owner rejects",
          "[unit][qsp][pipeline][reuse-retention][sequenced]") {
	constexpr auto scheduled = false;
	CAPTURE(scheduled);
	qsp_pipeline_test::reuse_retention::check_reused_bound(
			qsp_tools::execution::SequencedExecutor{});
}

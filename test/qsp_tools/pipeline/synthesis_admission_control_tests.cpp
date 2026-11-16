#include <catch2/catch_test_macros.hpp>
#include "synthesis_admission_test_support.hpp"
TEST_CASE("Default control synthesis requires admission under sequenced execution",
          "[unit][qsp][pipeline][synthesis-admission][control][sequenced]") {
	auto executor = qsp_tools::execution::SequencedExecutor{};
	qsp_pipeline_test::synthesis_admission::check_rejection<
			qsp_tools::solvers::PipelineRoute::controls>(std::move(executor));
}

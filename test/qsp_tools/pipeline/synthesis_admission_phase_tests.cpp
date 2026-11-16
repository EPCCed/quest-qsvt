#include <catch2/catch_test_macros.hpp>
#include "synthesis_admission_test_support.hpp"
TEST_CASE("Default phase synthesis requires admission under sequenced execution",
          "[unit][qsp][pipeline][synthesis-admission][phase][sequenced]") {
	auto executor = qsp_tools::execution::SequencedExecutor{};
	qsp_pipeline_test::synthesis_admission::check_rejection<
			qsp_tools::solvers::PipelineRoute::phases>(std::move(executor));
}

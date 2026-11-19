#include <catch2/catch_test_macros.hpp>
#include "numerical_default_test_support.hpp"
TEST_CASE(
		"Default phase synthesis omits additional analysis under sequenced "
		"execution",
		"[unit][qsp][pipeline][numerical-default][phase][sequenced]") {
	auto executor = qsp_tools::execution::SequencedExecutor{};
	qsp_pipeline_test::numerical_default::check<
			qsp_tools::solvers::PipelineRoute::phases>(std::move(executor));
}

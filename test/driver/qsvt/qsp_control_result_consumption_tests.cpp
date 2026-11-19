#include "qsp_result_consumption_test_support.hpp"

TEST_CASE("Driver control consumption distinguishes analysis and execution failure",
          "[qsp-execution][qsp-result-consumption][control]") {
	qsp_result_consumption_test::check<
			qsp_result_consumption_test::solvers::PipelineRoute::controls>();
}

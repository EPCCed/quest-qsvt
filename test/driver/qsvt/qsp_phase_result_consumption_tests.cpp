#include "qsp_result_consumption_test_support.hpp"

TEST_CASE("Driver phase consumption distinguishes analysis and execution failure",
          "[qsp-execution][qsp-result-consumption][phase]") {
	qsp_result_consumption_test::check<
			qsp_result_consumption_test::solvers::PipelineRoute::phases>();
}

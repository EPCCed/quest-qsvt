#include "admission_qualification_test_support.hpp"

namespace qsp_pipeline_test::qualification {
auto control_sequenced_summary() -> std::vector<Summary> {
	return check_admission<qsp_tools::solvers::PipelineRoute::controls>(
			qsp_tools::execution::SequencedExecutor{});
}
}  // namespace qsp_pipeline_test::qualification

TEST_CASE(
		"Sequenced control admission qualifies interpretation and typed outcomes",
		"[unit][qsp][pipeline][admission-qualification][control][sequenced]") {
	CHECK(qsp_pipeline_test::qualification::control_sequenced_summary().size() ==
	      8);
}

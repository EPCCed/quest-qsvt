#include "admission_qualification_test_support.hpp"

namespace qsp_pipeline_test::qualification {
auto phase_sequenced_summary() -> std::vector<Summary> {
	return check_admission<qsp_tools::solvers::PipelineRoute::phases>(
			qsp_tools::execution::SequencedExecutor{});
}
}  // namespace qsp_pipeline_test::qualification

TEST_CASE(
		"Sequenced phase admission qualifies interpretation and typed outcomes",
		"[unit][qsp][pipeline][admission-qualification][phase][sequenced]") {
	CHECK(qsp_pipeline_test::qualification::phase_sequenced_summary().size() ==
	      8);
}

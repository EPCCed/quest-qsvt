#include "admission_work_synthesis_test_support.hpp"

namespace qsp_pipeline_test::admission_work {

auto check_synthesis_sequenced(bool limit_completion) -> void {
	check_synthesis(qsp_tools::execution::SequencedExecutor{}, limit_completion);
}

}  // namespace qsp_pipeline_test::admission_work

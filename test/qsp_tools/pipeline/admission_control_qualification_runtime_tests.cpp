#include "admission_qualification_test_support.hpp"
#include "late_inverse_test_support.hpp"

TEST_CASE(
		"Scheduled control admission matches sequenced scoped evidence",
		"[unit][qsp][pipeline][admission-qualification][control][scheduled]") {
	auto baseline = qsp_pipeline_test::qualification::control_sequenced_summary();
	auto runtime = qsp_pipeline_test::RuntimeOwner{};
	auto executor = hpx::run_as_hpx_thread([] {
		return qsp_tools::execution::make_scheduled_executor(
				hpx::resource::get_thread_pool("default"));
	});
	auto scheduled = qsp_pipeline_test::qualification::check_admission<
			qsp_tools::solvers::PipelineRoute::controls>(std::move(executor));
	CHECK(scheduled == baseline);
}

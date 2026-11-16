#include <catch2/catch_test_macros.hpp>
#include "late_inverse_test_support.hpp"
#include "synthesis_admission_test_support.hpp"
TEST_CASE("Default phase synthesis requires admission under scheduled execution",
          "[unit][qsp][pipeline][synthesis-admission][phase][scheduled]") {
	auto runtime = qsp_pipeline_test::RuntimeOwner{};
	auto executor = hpx::run_as_hpx_thread([] {
		return qsp_tools::execution::make_scheduled_executor(
				hpx::resource::get_thread_pool("default"));
	});
	qsp_pipeline_test::synthesis_admission::check_rejection<
			qsp_tools::solvers::PipelineRoute::phases>(std::move(executor));
}

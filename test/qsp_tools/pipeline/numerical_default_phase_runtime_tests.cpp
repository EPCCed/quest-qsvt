#include <catch2/catch_test_macros.hpp>
#include "late_inverse_test_support.hpp"
#include "numerical_default_test_support.hpp"
TEST_CASE(
		"Default phase synthesis omits additional analysis under scheduled "
		"execution",
		"[unit][qsp][pipeline][numerical-default][phase][scheduled]") {
	auto runtime = qsp_pipeline_test::RuntimeOwner{};
	auto executor = hpx::run_as_hpx_thread([] {
		return qsp_tools::execution::make_scheduled_executor(
				hpx::resource::get_thread_pool("default"));
	});
	qsp_pipeline_test::numerical_default::check<
			qsp_tools::solvers::PipelineRoute::phases>(std::move(executor));
}

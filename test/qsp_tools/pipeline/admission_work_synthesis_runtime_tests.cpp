#include "admission_work_synthesis_test_support.hpp"
#include "late_inverse_test_support.hpp"

namespace qsp_pipeline_test::admission_work {

auto check_synthesis_scheduled(bool limit_completion) -> void {
	auto runtime = RuntimeOwner{};
	auto executor = hpx::run_as_hpx_thread([] {
		return qsp_tools::execution::make_scheduled_executor(
				hpx::resource::get_thread_pool("default"));
	});
	check_synthesis(std::move(executor), limit_completion);
}

}  // namespace qsp_pipeline_test::admission_work

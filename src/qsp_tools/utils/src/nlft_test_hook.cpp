#include "nlft.hpp"

#include <atomic>

namespace qsp_tools::nlft::details {
namespace {

auto active_task_test_hook = std::atomic<task_test_hook>{nullptr};

}  // namespace

auto invoke_task_test_hook(TaskTestEvent event, std::size_t index) noexcept
		-> TaskTestFailure {
	auto const hook = active_task_test_hook.load(std::memory_order_acquire);
	return hook == nullptr ? TaskTestFailure::None : hook(event, index);
}

QSP_UTILS_EXPORT auto set_task_test_hook_for_testing(
		task_test_hook hook) noexcept -> void {
	active_task_test_hook.store(hook, std::memory_order_release);
}

}  // namespace qsp_tools::nlft::details

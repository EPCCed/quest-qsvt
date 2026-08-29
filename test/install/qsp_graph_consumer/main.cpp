#include <quest_qsvt/qsp_tools/detail/graph_execution.hpp>

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/executors.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <concepts>
#include <cstdint>
#include <expected>

namespace graph = qsp_tools::detail::graph_execution;

namespace {

enum class ConsumerFailure : std::uint8_t { unexpected };

static_assert(graph::GraphExecutor<hpx::execution::sequenced_executor>);
static_assert(graph::GraphExecutor<graph::ScheduledExecutor>);
static_assert(graph::GraphObserver<graph::NoopObserver>);
static_assert(std::copy_constructible<graph::ScheduledExecutor>);

auto submit_value(auto const& context, int value) {
	return graph::submit_leaf(
			context, graph::NodeId{.stage = graph::StageId::validation, .index = 0},
			graph::SemanticNode::request_validation, 1,
			[value]() noexcept -> std::expected<int, ConsumerFailure> {
				return value;
			});
}

}  // namespace

int main() {
	if (hpx::get_runtime_ptr() != nullptr) {
		return 1;
	}

	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0xC011U},
			                       .requested_workers = 1,
			                       .effective_workers = 1},
			graph::GraphOptions{.transient_workspace_capacity = 1});
	if (!context) {
		return 2;
	}
	auto result = submit_value(*context, 42).get();
	if (!result || *result != 42 || hpx::get_runtime_ptr() != nullptr) {
		return 3;
	}

	hpx::manage_runtime runtime;
	auto parameters = hpx::init_params{};
	parameters.mode = hpx::runtime_mode::local;
	parameters.cfg = {"hpx.os_threads=2", "hpx.scheduler=local-priority-fifo"};
#if !defined(__APPLE__)
	parameters.cfg.emplace_back("hpx.use_process_mask!=1");
#endif
	if (!runtime.start(0, nullptr, parameters)) {
		return 4;
	}

	auto const status = [&]() -> int {
		auto executor = hpx::run_as_hpx_thread([] {
			auto& pool = hpx::resource::get_thread_pool("default");
			return graph::make_scheduled_executor(pool);
		});
		auto scheduled_context = graph::make_graph_context(
				executor,
				graph::GraphDescriptor{.graph_id = graph::GraphId{0xC012U},
				                       .requested_workers = 2,
				                       .effective_workers = 2},
				graph::GraphOptions{.transient_workspace_capacity = 1});
		if (!scheduled_context) {
			return 5;
		}
		auto scheduled_result = submit_value(*scheduled_context, 43).get();
		return scheduled_result && *scheduled_result == 43 ? 0 : 6;
	}();

	auto const stopped = runtime.stop();
	if (status != 0) {
		return status;
	}
	return stopped == 0 && hpx::get_runtime_ptr() == nullptr ? 0 : 7;
}

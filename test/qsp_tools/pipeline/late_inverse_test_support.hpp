#pragma once

#include "test_support.hpp"

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>

#include <cstddef>
#include <memory>
#include <stdexcept>
#include <utility>

namespace qsp_pipeline_test {

class RuntimeOwner final {
 public:
	RuntimeOwner() {
		auto parameters = hpx::init_params{};
		parameters.mode = hpx::runtime_mode::local;
		parameters.cfg = {"hpx.os_threads=1", "hpx.scheduler=local-priority-fifo"};
#if !defined(__APPLE__)
		parameters.cfg.emplace_back("hpx.use_process_mask!=1");
#endif
		started_ = runtime_.start(0, nullptr, parameters);
		if (!started_) {
			throw std::runtime_error{"test HPX runtime did not start"};
		}
	}
	RuntimeOwner(RuntimeOwner const&) = delete;
	auto operator=(RuntimeOwner const&) -> RuntimeOwner& = delete;
	~RuntimeOwner() {
		if (started_) {
			static_cast<void>(runtime_.stop());
		}
	}

 private:
	hpx::manage_runtime runtime_;
	bool started_{};
};

template <typename Check>
auto with_executor(bool scheduled, Check check) -> void {
	if (!scheduled) {
		check(hpx::execution::sequenced_executor{});
		return;
	}
	auto runtime = RuntimeOwner{};
	auto executor = hpx::run_as_hpx_thread([] {
		return qsp_tools::execution::make_scheduled_executor(
				hpx::resource::get_thread_pool("default"));
	});
	check(std::move(executor));
}

// Completed artifacts are produced by real public polynomial requests.
[[nodiscard]] auto completed_input(int degree = 1, bool controls = false)
		-> std::shared_ptr<qsp_tools::solvers::detail::ReflectionInput<Real>>;

template <qsp_tools::solvers::PipelineRoute Route>
[[nodiscard]] auto submit_plan_rejection(
		qsp_tools::detail::graph_execution::GraphContext<
				hpx::execution::sequenced_executor,
				qsp_tools::detail::graph_execution::NoopObserver> const& context,
		std::shared_ptr<qsp_tools::solvers::detail::PipelineEvidenceState<Real>>
				publication)
		-> qsp_tools::solvers::detail::PipelineNodeTask<
				Real, qsp_tools::solvers::PipelineSynthesisValue<Real, Route>>;

template <typename Context, typename Submission>
auto publish_inverse_failure(
		Context const& context,
		std::shared_ptr<qsp_tools::solvers::detail::ReflectionInput<Real>> input,
		Submission submission,
		std::size_t placement_base = 1) -> hpx::future<Result> {
	using namespace qsp_tools::solvers;
	namespace graph = qsp_tools::detail::graph_execution;
	using Failure = detail::PipelineStageFailure<Real>;
	auto const planner =
			graph::NodeId{.stage = graph::StageId::inverse_nlft, .index = 0};
	auto seal = detail::make_pipeline_root_seal<Real>(context, planner);
	seal.state->evidence->latest = input->prepared.retention.evidence;
	input->prepared.retention.publication = seal.state->evidence;
	auto inverse = graph::dataflow_subgraph(
			context, planner, graph::SemanticNode::nlft_inverse_upper,
			graph::IndexedNodeTask<std::shared_ptr<detail::ReflectionInput<Real>>,
			                       Failure>{
					{.stage = graph::StageId::completion, .index = 0},
					hpx::make_ready_future(
							graph::NodeResult<std::shared_ptr<detail::ReflectionInput<Real>>,
							                  Failure>{std::move(input)})},
			[context, submission = std::move(submission),
			 placement_base](auto&& ready) mutable {
				return detail::submit_gamma_graph(context, std::move(ready),
				                                  placement_base, std::move(submission))
				    .task;
			});
	auto const report_node =
			graph::NodeId{.stage = graph::StageId::report_seal, .index = 0};
	auto report = graph::dataflow_leaf(
			context, report_node, graph::SemanticNode::report_seal, 0,
			graph::IndexedNodeTask<detail::ReflectionReady<Real>, Failure>{
					{.stage = graph::StageId::reconstruction, .index = 1},
					std::move(inverse)},
			[](detail::ReflectionReady<Real>&&)
					-> std::expected<PhaseSynthesisResult<Real>, Failure> {
				// A successful inverse is not an outcome of these fault cases.
				return std::unexpected(detail::map_nlft_failure<Real>(
						qsp_tools::nlft::Error::InvalidInput));
			});
	detail::bind_pipeline_root<Real>({report_node, std::move(report)}, seal.state,
	                                 seal.construction);
	return std::move(seal.public_result);
}

}  // namespace qsp_pipeline_test

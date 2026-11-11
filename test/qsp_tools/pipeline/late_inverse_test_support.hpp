#pragma once

#include "test_support.hpp"

#include <memory>
#include <utility>

namespace qsp_pipeline_test {

// Completed artifacts are produced by real public polynomial requests.
[[nodiscard]] auto completed_input(int degree = 1, bool controls = false)
		-> std::shared_ptr<qsp_tools::solvers::detail::ReflectionInput<Real>>;

template <typename Context, typename Submission>
auto publish_inverse_failure(
		Context const& context,
		std::shared_ptr<qsp_tools::solvers::detail::ReflectionInput<Real>> input,
		Submission submission) -> hpx::future<Result> {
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
			[context, submission = std::move(submission)](auto&& ready) mutable {
				return detail::submit_gamma_graph(context, std::move(ready), 1,
				                                  std::move(submission))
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
					-> std::expected<PipelineReport<Real>, Failure> {
				// A successful inverse is not an outcome of these fault cases.
				return std::unexpected(detail::map_nlft_failure<Real>(
						qsp_tools::nlft::Error::InvalidInput));
			});
	detail::bind_pipeline_root<Real>({report_node, std::move(report)}, seal.state,
	                                 seal.construction);
	return std::move(seal.public_result);
}

}  // namespace qsp_pipeline_test

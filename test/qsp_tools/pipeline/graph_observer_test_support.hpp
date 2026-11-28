#pragma once

#include <complex>
#include <memory>
#include <mutex>
#include <vector>

#include "common_callback_observer.hpp"
#include "detail/graph_execution.hpp"
#include "test_support.hpp"

namespace qsp_pipeline_test {
namespace graph = qsp_tools::detail::graph_execution;

struct EventState final {
	std::mutex mutex;
	std::vector<graph::GraphEvent> events;
};

using CallbackObserver = qsp_test_observer::CallbackObserver;
using RecordingObserver = CallbackObserver;

}  // namespace qsp_pipeline_test

namespace qsp_tools::weiss::details {

extern template auto submit_completion_norm<
		qsp_tools::execution::SequencedExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::SequencedExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		graph::NodeId,
		completion_state_pointer<std::complex<double>>)
		-> graph::IndexedNodeTask<completion_state_pointer<std::complex<double>>,
		                          Error>;
extern template auto submit_completion_norm<
		qsp_tools::execution::ScheduledExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::ScheduledExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		graph::NodeId,
		completion_state_pointer<std::complex<double>>)
		-> graph::IndexedNodeTask<completion_state_pointer<std::complex<double>>,
		                          Error>;

extern template auto submit_completion_logarithms<
		qsp_tools::execution::SequencedExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::SequencedExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		std::size_t,
		completion_state_pointer<std::complex<double>>)
		-> graph::IndexedNodeTask<completion_state_pointer<std::complex<double>>,
		                          Error>;
extern template auto submit_first_completion_interpolation<
		qsp_tools::execution::SequencedExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::SequencedExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		std::size_t,
		completion_state_pointer<std::complex<double>>)
		-> graph::IndexedNodeTask<completion_state_pointer<std::complex<double>>,
		                          Error>;
extern template auto submit_completion_exponentials<
		qsp_tools::execution::SequencedExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::SequencedExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		std::size_t,
		completion_state_pointer<std::complex<double>>)
		-> graph::IndexedNodeTask<completion_state_pointer<std::complex<double>>,
		                          Error>;
extern template auto submit_second_completion_interpolation<
		qsp_tools::execution::SequencedExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::SequencedExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		std::size_t,
		completion_state_pointer<std::complex<double>>)
		-> graph::IndexedNodeTask<completion_state_pointer<std::complex<double>>,
		                          Error>;

extern template auto submit_completion_logarithms<
		qsp_tools::execution::ScheduledExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::ScheduledExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		std::size_t,
		completion_state_pointer<std::complex<double>>)
		-> graph::IndexedNodeTask<completion_state_pointer<std::complex<double>>,
		                          Error>;
extern template auto submit_first_completion_interpolation<
		qsp_tools::execution::ScheduledExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::ScheduledExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		std::size_t,
		completion_state_pointer<std::complex<double>>)
		-> graph::IndexedNodeTask<completion_state_pointer<std::complex<double>>,
		                          Error>;
extern template auto submit_completion_exponentials<
		qsp_tools::execution::ScheduledExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::ScheduledExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		std::size_t,
		completion_state_pointer<std::complex<double>>)
		-> graph::IndexedNodeTask<completion_state_pointer<std::complex<double>>,
		                          Error>;
extern template auto submit_second_completion_interpolation<
		qsp_tools::execution::ScheduledExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::ScheduledExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		std::size_t,
		completion_state_pointer<std::complex<double>>)
		-> graph::IndexedNodeTask<completion_state_pointer<std::complex<double>>,
		                          Error>;

}  // namespace qsp_tools::weiss::details

namespace qsp_tools::nlft::details::nlft_graph_implementation {

extern template auto submit_forward_graph<
		qsp_tools::execution::SequencedExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::SequencedExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		NlftPlan,
		std::shared_ptr<std::vector<std::complex<double>> const>,
		std::size_t,
		int,
		PlanNodePlacement)
		-> std::expected<ForwardGraphSubmission<std::complex<double>>, Error>;
extern template auto submit_forward_graph<
		qsp_tools::execution::SequencedExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::SequencedExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		NlftPlan,
		std::shared_ptr<std::vector<std::complex<double>> const>,
		std::size_t,
		int) -> std::expected<ForwardGraphSubmission<std::complex<double>>, Error>;
extern template auto submit_forward_graph<
		qsp_tools::execution::SequencedExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::SequencedExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		NlftPlan,
		std::vector<std::complex<double>>,
		int,
		PlanNodePlacement)
		-> std::expected<ForwardGraphSubmission<std::complex<double>>, Error>;
extern template auto submit_forward_graph<
		qsp_tools::execution::SequencedExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::SequencedExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		NlftPlan,
		std::vector<std::complex<double>>,
		int) -> std::expected<ForwardGraphSubmission<std::complex<double>>, Error>;

extern template auto submit_forward_graph<
		qsp_tools::execution::ScheduledExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::ScheduledExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		NlftPlan,
		std::shared_ptr<std::vector<std::complex<double>> const>,
		std::size_t,
		int,
		PlanNodePlacement)
		-> std::expected<ForwardGraphSubmission<std::complex<double>>, Error>;
extern template auto submit_forward_graph<
		qsp_tools::execution::ScheduledExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::ScheduledExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		NlftPlan,
		std::shared_ptr<std::vector<std::complex<double>> const>,
		std::size_t,
		int) -> std::expected<ForwardGraphSubmission<std::complex<double>>, Error>;
extern template auto submit_forward_graph<
		qsp_tools::execution::ScheduledExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::ScheduledExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		NlftPlan,
		std::vector<std::complex<double>>,
		int,
		PlanNodePlacement)
		-> std::expected<ForwardGraphSubmission<std::complex<double>>, Error>;
extern template auto submit_forward_graph<
		qsp_tools::execution::ScheduledExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::ScheduledExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		NlftPlan,
		std::vector<std::complex<double>>,
		int) -> std::expected<ForwardGraphSubmission<std::complex<double>>, Error>;

extern template auto submit_inverse_graph<
		qsp_tools::execution::SequencedExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::SequencedExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		NlftPlan,
		InverseProblem<std::complex<double>>,
		bool,
		PlanNodePlacement)
		-> std::expected<InverseGraphSubmission<std::complex<double>>, Error>;
extern template auto submit_inverse_graph<
		qsp_tools::execution::SequencedExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::SequencedExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		NlftPlan,
		InverseProblem<std::complex<double>>,
		bool) -> std::expected<InverseGraphSubmission<std::complex<double>>, Error>;
extern template auto submit_inverse_graph<
		qsp_tools::execution::SequencedExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::SequencedExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		NlftPlan,
		Laurent<std::complex<double>>,
		Laurent<std::complex<double>>,
		bool,
		PlanNodePlacement)
		-> std::expected<InverseGraphSubmission<std::complex<double>>, Error>;
extern template auto submit_inverse_graph<
		qsp_tools::execution::SequencedExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::SequencedExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		NlftPlan,
		Laurent<std::complex<double>>,
		Laurent<std::complex<double>>,
		bool) -> std::expected<InverseGraphSubmission<std::complex<double>>, Error>;

extern template auto submit_inverse_graph<
		qsp_tools::execution::ScheduledExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::ScheduledExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		NlftPlan,
		InverseProblem<std::complex<double>>,
		bool,
		PlanNodePlacement)
		-> std::expected<InverseGraphSubmission<std::complex<double>>, Error>;
extern template auto submit_inverse_graph<
		qsp_tools::execution::ScheduledExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::ScheduledExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		NlftPlan,
		InverseProblem<std::complex<double>>,
		bool) -> std::expected<InverseGraphSubmission<std::complex<double>>, Error>;
extern template auto submit_inverse_graph<
		qsp_tools::execution::ScheduledExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::ScheduledExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		NlftPlan,
		Laurent<std::complex<double>>,
		Laurent<std::complex<double>>,
		bool,
		PlanNodePlacement)
		-> std::expected<InverseGraphSubmission<std::complex<double>>, Error>;
extern template auto submit_inverse_graph<
		qsp_tools::execution::ScheduledExecutor,
		qsp_test_observer::CallbackObserver,
		std::complex<double>>(
		graph::GraphContext<qsp_tools::execution::ScheduledExecutor,
		                    qsp_test_observer::CallbackObserver> const&,
		NlftPlan,
		Laurent<std::complex<double>>,
		Laurent<std::complex<double>>,
		bool) -> std::expected<InverseGraphSubmission<std::complex<double>>, Error>;

}  // namespace qsp_tools::nlft::details::nlft_graph_implementation

namespace qsp_tools::solvers::detail {

#ifndef QUEST_QSVT_TEST_DEFINING_OBSERVER_STAGE_ADMISSION
extern template auto submit_target_admission<
		qsp_tools::execution::SequencedExecutor,
		qsp_pipeline_test::CallbackObserver,
		double,
		PipelineRoute::phases>(
		graph::GraphContext<qsp_tools::execution::SequencedExecutor,
		                    qsp_pipeline_test::CallbackObserver> const&,
		graph::IndexedNodeTask<PreparedPipelineTarget<double>,
		                       PipelineStageFailure<double>>)
		-> graph::IndexedNodeTask<PreparedPipelineTarget<double>,
		                          PipelineStageFailure<double>>;
extern template auto submit_target_admission<
		qsp_tools::execution::SequencedExecutor,
		qsp_pipeline_test::CallbackObserver,
		double,
		PipelineRoute::controls>(
		graph::GraphContext<qsp_tools::execution::SequencedExecutor,
		                    qsp_pipeline_test::CallbackObserver> const&,
		graph::IndexedNodeTask<PreparedPipelineTarget<double>,
		                       PipelineStageFailure<double>>)
		-> graph::IndexedNodeTask<PreparedPipelineTarget<double>,
		                          PipelineStageFailure<double>>;
extern template auto submit_prepared_admission<
		qsp_tools::execution::SequencedExecutor,
		qsp_pipeline_test::CallbackObserver,
		double,
		PipelineRoute::phases>(
		graph::GraphContext<qsp_tools::execution::SequencedExecutor,
		                    qsp_pipeline_test::CallbackObserver> const&,
		graph::IndexedNodeTask<PreparedPipelineTarget<double>,
		                       PipelineStageFailure<double>>)
		-> PipelineNodeTask<double, AdmittedSynthesisTarget<double>>;
extern template auto submit_prepared_admission<
		qsp_tools::execution::SequencedExecutor,
		qsp_pipeline_test::CallbackObserver,
		double,
		PipelineRoute::controls>(
		graph::GraphContext<qsp_tools::execution::SequencedExecutor,
		                    qsp_pipeline_test::CallbackObserver> const&,
		graph::IndexedNodeTask<PreparedPipelineTarget<double>,
		                       PipelineStageFailure<double>>)
		-> PipelineNodeTask<double, AdmittedSynthesisTarget<double>>;

extern template auto submit_target_admission<
		qsp_tools::execution::ScheduledExecutor,
		qsp_pipeline_test::CallbackObserver,
		double,
		PipelineRoute::phases>(
		graph::GraphContext<qsp_tools::execution::ScheduledExecutor,
		                    qsp_pipeline_test::CallbackObserver> const&,
		graph::IndexedNodeTask<PreparedPipelineTarget<double>,
		                       PipelineStageFailure<double>>)
		-> graph::IndexedNodeTask<PreparedPipelineTarget<double>,
		                          PipelineStageFailure<double>>;
extern template auto submit_target_admission<
		qsp_tools::execution::ScheduledExecutor,
		qsp_pipeline_test::CallbackObserver,
		double,
		PipelineRoute::controls>(
		graph::GraphContext<qsp_tools::execution::ScheduledExecutor,
		                    qsp_pipeline_test::CallbackObserver> const&,
		graph::IndexedNodeTask<PreparedPipelineTarget<double>,
		                       PipelineStageFailure<double>>)
		-> graph::IndexedNodeTask<PreparedPipelineTarget<double>,
		                          PipelineStageFailure<double>>;
extern template auto submit_prepared_admission<
		qsp_tools::execution::ScheduledExecutor,
		qsp_pipeline_test::CallbackObserver,
		double,
		PipelineRoute::phases>(
		graph::GraphContext<qsp_tools::execution::ScheduledExecutor,
		                    qsp_pipeline_test::CallbackObserver> const&,
		graph::IndexedNodeTask<PreparedPipelineTarget<double>,
		                       PipelineStageFailure<double>>)
		-> PipelineNodeTask<double, AdmittedSynthesisTarget<double>>;
extern template auto submit_prepared_admission<
		qsp_tools::execution::ScheduledExecutor,
		qsp_pipeline_test::CallbackObserver,
		double,
		PipelineRoute::controls>(
		graph::GraphContext<qsp_tools::execution::ScheduledExecutor,
		                    qsp_pipeline_test::CallbackObserver> const&,
		graph::IndexedNodeTask<PreparedPipelineTarget<double>,
		                       PipelineStageFailure<double>>)
		-> PipelineNodeTask<double, AdmittedSynthesisTarget<double>>;
#endif

#ifndef QUEST_QSVT_TEST_DEFINING_OBSERVER_STAGE_COMPLETION
extern template auto submit_completion_graph<
		qsp_tools::execution::SequencedExecutor,
		qsp_pipeline_test::CallbackObserver,
		double,
		PipelineRetentionAllocator>(
		graph::GraphContext<qsp_tools::execution::SequencedExecutor,
		                    qsp_pipeline_test::CallbackObserver> const&,
		PreparedPipelineTarget<double>,
		graph::NodeId,
		PipelineRetentionAllocator)
		-> graph::IndexedNodeTask<std::shared_ptr<ReflectionInput<double>>,
		                          PipelineStageFailure<double>>;
extern template auto submit_completion_graph<
		qsp_tools::execution::ScheduledExecutor,
		qsp_pipeline_test::CallbackObserver,
		double,
		PipelineRetentionAllocator>(
		graph::GraphContext<qsp_tools::execution::ScheduledExecutor,
		                    qsp_pipeline_test::CallbackObserver> const&,
		PreparedPipelineTarget<double>,
		graph::NodeId,
		PipelineRetentionAllocator)
		-> graph::IndexedNodeTask<std::shared_ptr<ReflectionInput<double>>,
		                          PipelineStageFailure<double>>;
#endif

#ifndef QUEST_QSVT_TEST_DEFINING_OBSERVER_STAGE_GAMMA
extern template auto submit_gamma_graph<
		qsp_tools::execution::SequencedExecutor,
		qsp_pipeline_test::CallbackObserver,
		double,
		PipelineInverseSubmission,
		PipelineRetentionAllocator>(
		graph::GraphContext<qsp_tools::execution::SequencedExecutor,
		                    qsp_pipeline_test::CallbackObserver> const&,
		std::shared_ptr<ReflectionInput<double>>,
		std::size_t,
		PipelineInverseSubmission,
		PipelineRetentionAllocator const&)
		-> graph::IndexedNodeTask<ReflectionReady<double>,
		                          PipelineStageFailure<double>>;
extern template auto submit_gamma_graph<
		qsp_tools::execution::ScheduledExecutor,
		qsp_pipeline_test::CallbackObserver,
		double,
		PipelineInverseSubmission,
		PipelineRetentionAllocator>(
		graph::GraphContext<qsp_tools::execution::ScheduledExecutor,
		                    qsp_pipeline_test::CallbackObserver> const&,
		std::shared_ptr<ReflectionInput<double>>,
		std::size_t,
		PipelineInverseSubmission,
		PipelineRetentionAllocator const&)
		-> graph::IndexedNodeTask<ReflectionReady<double>,
		                          PipelineStageFailure<double>>;
#endif

#ifndef QUEST_QSVT_TEST_DEFINING_OBSERVER_STAGE_ANALYSIS
extern template auto submit_optional_analysis<
		qsp_tools::execution::SequencedExecutor,
		qsp_pipeline_test::CallbackObserver,
		double,
		PipelineRoute::phases>(
		graph::GraphContext<qsp_tools::execution::SequencedExecutor,
		                    qsp_pipeline_test::CallbackObserver> const&,
		PipelineNumericalState<double, PipelineRoute::phases>)
		-> PipelineNodeTask<double,
		                    PipelineNumericalState<double, PipelineRoute::phases>>;
extern template auto submit_optional_analysis<
		qsp_tools::execution::SequencedExecutor,
		qsp_pipeline_test::CallbackObserver,
		double,
		PipelineRoute::controls>(
		graph::GraphContext<qsp_tools::execution::SequencedExecutor,
		                    qsp_pipeline_test::CallbackObserver> const&,
		PipelineNumericalState<double, PipelineRoute::controls>)
		-> PipelineNodeTask<double,
		                    PipelineNumericalState<double, PipelineRoute::controls>>;
extern template auto submit_optional_analysis<
		qsp_tools::execution::ScheduledExecutor,
		qsp_pipeline_test::CallbackObserver,
		double,
		PipelineRoute::phases>(
		graph::GraphContext<qsp_tools::execution::ScheduledExecutor,
		                    qsp_pipeline_test::CallbackObserver> const&,
		PipelineNumericalState<double, PipelineRoute::phases>)
		-> PipelineNodeTask<double,
		                    PipelineNumericalState<double, PipelineRoute::phases>>;
extern template auto submit_optional_analysis<
		qsp_tools::execution::ScheduledExecutor,
		qsp_pipeline_test::CallbackObserver,
		double,
		PipelineRoute::controls>(
		graph::GraphContext<qsp_tools::execution::ScheduledExecutor,
		                    qsp_pipeline_test::CallbackObserver> const&,
		PipelineNumericalState<double, PipelineRoute::controls>)
		-> PipelineNodeTask<double,
		                    PipelineNumericalState<double, PipelineRoute::controls>>;
#endif

#ifndef QUEST_QSVT_TEST_DEFINING_OBSERVER_STAGE_TAIL
extern template auto submit_prepared_tail<
		qsp_tools::execution::SequencedExecutor,
		qsp_pipeline_test::CallbackObserver,
		double,
		PipelineRoute::phases>(
		graph::GraphContext<qsp_tools::execution::SequencedExecutor,
		                    qsp_pipeline_test::CallbackObserver> const&,
		graph::IndexedNodeTask<PreparedPipelineTarget<double>,
		                       PipelineStageFailure<double>>,
		graph::NodeId)
		-> PipelineNodeTask<double,
		                    PipelineSynthesisValue<double, PipelineRoute::phases>>;
extern template auto submit_prepared_tail<
		qsp_tools::execution::SequencedExecutor,
		qsp_pipeline_test::CallbackObserver,
		double,
		PipelineRoute::controls>(
		graph::GraphContext<qsp_tools::execution::SequencedExecutor,
		                    qsp_pipeline_test::CallbackObserver> const&,
		graph::IndexedNodeTask<PreparedPipelineTarget<double>,
		                       PipelineStageFailure<double>>,
		graph::NodeId)
		-> PipelineNodeTask<double,
		                    PipelineSynthesisValue<double, PipelineRoute::controls>>;
extern template auto submit_prepared_tail<
		qsp_tools::execution::ScheduledExecutor,
		qsp_pipeline_test::CallbackObserver,
		double,
		PipelineRoute::phases>(
		graph::GraphContext<qsp_tools::execution::ScheduledExecutor,
		                    qsp_pipeline_test::CallbackObserver> const&,
		graph::IndexedNodeTask<PreparedPipelineTarget<double>,
		                       PipelineStageFailure<double>>,
		graph::NodeId)
		-> PipelineNodeTask<double,
		                    PipelineSynthesisValue<double, PipelineRoute::phases>>;
extern template auto submit_prepared_tail<
		qsp_tools::execution::ScheduledExecutor,
		qsp_pipeline_test::CallbackObserver,
		double,
		PipelineRoute::controls>(
		graph::GraphContext<qsp_tools::execution::ScheduledExecutor,
		                    qsp_pipeline_test::CallbackObserver> const&,
		graph::IndexedNodeTask<PreparedPipelineTarget<double>,
		                       PipelineStageFailure<double>>,
		graph::NodeId)
		-> PipelineNodeTask<double,
		                    PipelineSynthesisValue<double, PipelineRoute::controls>>;
#endif

}  // namespace qsp_tools::solvers::detail

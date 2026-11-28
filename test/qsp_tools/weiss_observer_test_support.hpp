#pragma once

#include <complex>
#include <memory>
#include <optional>

#include "common_callback_observer.hpp"
#include "weiss_task_test_access.hpp"

namespace weiss_test_observer {

namespace graph = qsp_tools::detail::graph_execution;

using CallbackObserver = qsp_test_observer::CallbackObserver;

}  // namespace weiss_test_observer

namespace qsp_tools::weiss::details {

using WeissObsSeqExec = hpx::execution::sequenced_executor;
using WeissObsSchedExec = graph::ScheduledExecutor;
using WeissObs = weiss_test_observer::CallbackObserver;
using WeissObsComplex = std::complex<double>;

#ifndef QUEST_QSVT_TEST_DEFINING_WEISS_OBS_INTERP
extern template auto submit_interpolation_validation<
		WeissObsSeqExec,
		WeissObs,
		WeissObsComplex>(
		graph::GraphContext<WeissObsSeqExec, WeissObs> const&,
		graph::NodeId,
		std::shared_ptr<InterpolationState<WeissObsComplex>>)
		-> graph::IndexedNodeTask<std::shared_ptr<InterpolationState<WeissObsComplex>>,
		                          Error>;
extern template auto submit_interpolation_demodulation<
		WeissObsSeqExec,
		WeissObs,
		WeissObsComplex>(
		graph::GraphContext<WeissObsSeqExec, WeissObs> const&,
		graph::NodeId,
		std::shared_ptr<InterpolationState<WeissObsComplex>>)
		-> graph::IndexedNodeTask<std::shared_ptr<InterpolationState<WeissObsComplex>>,
		                          Error>;
extern template auto submit_interpolate_laurent<
		WeissObsSeqExec,
		WeissObs,
		WeissObsComplex>(
		graph::GraphContext<WeissObsSeqExec, WeissObs> const&,
		graph::NodeId,
		Eigen::VectorX<WeissObsComplex>,
		double,
		double) -> graph::IndexedNodeTask<polynomial::Laurent<WeissObsComplex>, Error>;

extern template auto submit_interpolation_validation<
		WeissObsSchedExec,
		WeissObs,
		WeissObsComplex>(
		graph::GraphContext<WeissObsSchedExec, WeissObs> const&,
		graph::NodeId,
		std::shared_ptr<InterpolationState<WeissObsComplex>>)
		-> graph::IndexedNodeTask<std::shared_ptr<InterpolationState<WeissObsComplex>>,
		                          Error>;
extern template auto submit_interpolation_demodulation<
		WeissObsSchedExec,
		WeissObs,
		WeissObsComplex>(
		graph::GraphContext<WeissObsSchedExec, WeissObs> const&,
		graph::NodeId,
		std::shared_ptr<InterpolationState<WeissObsComplex>>)
		-> graph::IndexedNodeTask<std::shared_ptr<InterpolationState<WeissObsComplex>>,
		                          Error>;
extern template auto submit_interpolate_laurent<
		WeissObsSchedExec,
		WeissObs,
		WeissObsComplex>(
		graph::GraphContext<WeissObsSchedExec, WeissObs> const&,
		graph::NodeId,
		Eigen::VectorX<WeissObsComplex>,
		double,
		double) -> graph::IndexedNodeTask<polynomial::Laurent<WeissObsComplex>, Error>;
#endif

#ifndef QUEST_QSVT_TEST_DEFINING_WEISS_OBS_NORM
extern template auto submit_completion_norm<
		WeissObsSeqExec,
		WeissObs,
		WeissObsComplex>(
		graph::GraphContext<WeissObsSeqExec, WeissObs> const&,
		graph::NodeId,
		completion_state_pointer<WeissObsComplex>)
		-> graph::IndexedNodeTask<completion_state_pointer<WeissObsComplex>, Error>;
extern template auto submit_completion_norm<
		WeissObsSchedExec,
		WeissObs,
		WeissObsComplex>(
		graph::GraphContext<WeissObsSchedExec, WeissObs> const&,
		graph::NodeId,
		completion_state_pointer<WeissObsComplex>)
		-> graph::IndexedNodeTask<completion_state_pointer<WeissObsComplex>, Error>;
#endif

#ifndef QUEST_QSVT_TEST_DEFINING_WEISS_OBS_POINTWISE
extern template auto submit_completion_logarithms<
		WeissObsSeqExec,
		WeissObs,
		WeissObsComplex>(
		graph::GraphContext<WeissObsSeqExec, WeissObs> const&,
		std::size_t,
		completion_state_pointer<WeissObsComplex>)
		-> graph::IndexedNodeTask<completion_state_pointer<WeissObsComplex>, Error>;
extern template auto submit_first_completion_interpolation<
		WeissObsSeqExec,
		WeissObs,
		WeissObsComplex>(
		graph::GraphContext<WeissObsSeqExec, WeissObs> const&,
		std::size_t,
		completion_state_pointer<WeissObsComplex>)
		-> graph::IndexedNodeTask<completion_state_pointer<WeissObsComplex>, Error>;
extern template auto submit_completion_exponentials<
		WeissObsSeqExec,
		WeissObs,
		WeissObsComplex>(
		graph::GraphContext<WeissObsSeqExec, WeissObs> const&,
		std::size_t,
		completion_state_pointer<WeissObsComplex>)
		-> graph::IndexedNodeTask<completion_state_pointer<WeissObsComplex>, Error>;
extern template auto submit_second_completion_interpolation<
		WeissObsSeqExec,
		WeissObs,
		WeissObsComplex>(
		graph::GraphContext<WeissObsSeqExec, WeissObs> const&,
		std::size_t,
		completion_state_pointer<WeissObsComplex>)
		-> graph::IndexedNodeTask<completion_state_pointer<WeissObsComplex>, Error>;

extern template auto submit_completion_logarithms<
		WeissObsSchedExec,
		WeissObs,
		WeissObsComplex>(
		graph::GraphContext<WeissObsSchedExec, WeissObs> const&,
		std::size_t,
		completion_state_pointer<WeissObsComplex>)
		-> graph::IndexedNodeTask<completion_state_pointer<WeissObsComplex>, Error>;
extern template auto submit_first_completion_interpolation<
		WeissObsSchedExec,
		WeissObs,
		WeissObsComplex>(
		graph::GraphContext<WeissObsSchedExec, WeissObs> const&,
		std::size_t,
		completion_state_pointer<WeissObsComplex>)
		-> graph::IndexedNodeTask<completion_state_pointer<WeissObsComplex>, Error>;
extern template auto submit_completion_exponentials<
		WeissObsSchedExec,
		WeissObs,
		WeissObsComplex>(
		graph::GraphContext<WeissObsSchedExec, WeissObs> const&,
		std::size_t,
		completion_state_pointer<WeissObsComplex>)
		-> graph::IndexedNodeTask<completion_state_pointer<WeissObsComplex>, Error>;
extern template auto submit_second_completion_interpolation<
		WeissObsSchedExec,
		WeissObs,
		WeissObsComplex>(
		graph::GraphContext<WeissObsSchedExec, WeissObs> const&,
		std::size_t,
		completion_state_pointer<WeissObsComplex>)
		-> graph::IndexedNodeTask<completion_state_pointer<WeissObsComplex>, Error>;
#endif

#ifndef QUEST_QSVT_TEST_DEFINING_WEISS_OBS_COMPLETE
extern template auto submit_completion_residual<
		WeissObsSeqExec,
		WeissObs,
		WeissObsComplex,
		IgnoreCompletionProgress>(
		graph::GraphContext<WeissObsSeqExec, WeissObs> const&,
		std::size_t,
		completion_state_pointer<WeissObsComplex>,
		IgnoreCompletionProgress)
		-> graph::IndexedNodeTask<completion_state_pointer<WeissObsComplex>, Error>;
extern template auto submit_completion_iteration<
		WeissObsSeqExec,
		WeissObs,
		WeissObsComplex,
		IgnoreCompletionProgress>(
		graph::GraphContext<WeissObsSeqExec, WeissObs> const&,
		graph::NodeId,
		completion_state_pointer<WeissObsComplex>,
		IgnoreCompletionProgress)
		-> graph::IndexedNodeTask<CompletionReport<WeissObsComplex>, Error>;
extern template auto submit_complete<
		WeissObsSeqExec,
		WeissObs,
		WeissObsComplex,
		IgnoreCompletionAdmission,
		IgnoreCompletionProgress>(
		graph::GraphContext<WeissObsSeqExec, WeissObs> const&,
		graph::NodeId,
		polynomial::Laurent<WeissObsComplex>,
		double,
		Options,
		NormOptions,
		IgnoreCompletionAdmission,
		std::optional<double>,
		std::optional<polynomial::SupNormEnclosure<double>>,
		IgnoreCompletionProgress)
		-> graph::IndexedNodeTask<CompletionReport<WeissObsComplex>, Error>;

extern template auto submit_completion_residual<
		WeissObsSchedExec,
		WeissObs,
		WeissObsComplex,
		IgnoreCompletionProgress>(
		graph::GraphContext<WeissObsSchedExec, WeissObs> const&,
		std::size_t,
		completion_state_pointer<WeissObsComplex>,
		IgnoreCompletionProgress)
		-> graph::IndexedNodeTask<completion_state_pointer<WeissObsComplex>, Error>;
extern template auto submit_completion_iteration<
		WeissObsSchedExec,
		WeissObs,
		WeissObsComplex,
		IgnoreCompletionProgress>(
		graph::GraphContext<WeissObsSchedExec, WeissObs> const&,
		graph::NodeId,
		completion_state_pointer<WeissObsComplex>,
		IgnoreCompletionProgress)
		-> graph::IndexedNodeTask<CompletionReport<WeissObsComplex>, Error>;
extern template auto submit_complete<
		WeissObsSchedExec,
		WeissObs,
		WeissObsComplex,
		IgnoreCompletionAdmission,
		IgnoreCompletionProgress>(
		graph::GraphContext<WeissObsSchedExec, WeissObs> const&,
		graph::NodeId,
		polynomial::Laurent<WeissObsComplex>,
		double,
		Options,
		NormOptions,
		IgnoreCompletionAdmission,
		std::optional<double>,
		std::optional<polynomial::SupNormEnclosure<double>>,
		IgnoreCompletionProgress)
		-> graph::IndexedNodeTask<CompletionReport<WeissObsComplex>, Error>;
#endif

}  // namespace qsp_tools::weiss::details

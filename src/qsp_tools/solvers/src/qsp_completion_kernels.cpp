#define QUEST_QSVT_QSP_DEFINING_STAGE_COMPLETION_KERNELS 1
#include "detail/qsp_pipeline_graph.hpp"

namespace qsp_tools::weiss::details {

template auto check_completion_gap<
		std::complex<double>,
		qsp_tools::solvers::detail::PipelineCompletionAdmission<double>,
		qsp_tools::solvers::detail::PipelineCompletionProgress<double>>(
		completion_state_pointer<std::complex<double>>,
		qsp_tools::solvers::detail::PipelineCompletionAdmission<double> const&,
		qsp_tools::solvers::detail::PipelineCompletionProgress<double> const&)
		-> std::expected<completion_state_pointer<std::complex<double>>, Error>;

template auto complete_exact_constant<
		std::complex<double>,
		qsp_tools::solvers::detail::PipelineCompletionProgress<double>>(
		completion_state_pointer<std::complex<double>>,
		qsp_tools::solvers::detail::PipelineCompletionProgress<double> const&)
		-> CompletionResult<std::complex<double>>;

template auto preflight_completion_iteration<
		std::complex<double>,
		qsp_tools::solvers::detail::PipelineCompletionProgress<double>>(
		completion_state_pointer<std::complex<double>>,
		qsp_tools::solvers::detail::PipelineCompletionProgress<double> const&)
		-> std::expected<completion_state_pointer<std::complex<double>>, Error>;

template auto decide_completion_iteration<
		std::complex<double>,
		qsp_tools::solvers::detail::PipelineCompletionProgress<double>>(
		completion_state_pointer<std::complex<double>>,
		qsp_tools::solvers::detail::PipelineCompletionProgress<double> const&)
		-> std::expected<completion_decision<std::complex<double>>, Error>;

}  // namespace qsp_tools::weiss::details

add_library(qsp_utils)

set_target_properties(
	qsp_utils
	PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES
)

include(GenerateExportHeader)
set(qsp_utils_generated_include_dir "${CMAKE_CURRENT_BINARY_DIR}/include")
set(qsp_utils_export_header
	"${qsp_utils_generated_include_dir}/qsp_utils_export.hpp"
)
generate_export_header(
	qsp_utils
	BASE_NAME qsp_utils
	EXPORT_FILE_NAME "${qsp_utils_export_header}"
)

target_link_libraries(qsp_utils PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(qsp_utils PUBLIC HPX::hpx)
target_link_libraries(qsp_utils PUBLIC fmt::fmt-header-only)
target_link_libraries(qsp_utils PUBLIC spdlog::spdlog_header_only)
target_link_libraries(qsp_utils PUBLIC Eigen3::Eigen)
target_link_libraries(qsp_utils PUBLIC range-v3::range-v3)
target_link_libraries(qsp_utils PUBLIC Boost::headers)
target_link_libraries(qsp_utils PUBLIC autodiff::autodiff)
target_link_libraries(qsp_utils PUBLIC quest_qsvt::intervals)

target_link_libraries(qsp_utils PUBLIC utilities)
target_link_libraries(qsp_utils PUBLIC qsvt_config)

set(qsp_weiss_instantiations_inc
	"${qsp_utils_generated_include_dir}/detail/weiss_instantiations.inc"
)
set(qsp_nlft_instantiations_inc
	"${qsp_utils_generated_include_dir}/detail/nlft_instantiations.inc"
)
set(qsp_utils_generated_src_dir "${CMAKE_CURRENT_BINARY_DIR}/src/instantiations")

set(_qsp_utils_exec_pairs
	"seq|SeqExec|hpx::execution::sequenced_executor"
	"sched|SchedExec|qsp_tools::detail::graph_execution::ScheduledExecutor"
)

# ---- Weiss explicit instantiations (double / std::complex<double>) ----
string(CONCAT QSP_WEISS_INSTANTIATION_ALIASES
	"using ComplexDouble = std::complex<double>;\n"
	"using NoopObs = qsp_tools::detail::graph_execution::NoopObserver;\n"
)
foreach(_exec_spec IN LISTS _qsp_utils_exec_pairs)
	string(REPLACE "|" ";" _exec_parts "${_exec_spec}")
	list(GET _exec_parts 1 _exec_alias)
	list(GET _exec_parts 2 _exec_type)
	string(APPEND QSP_WEISS_INSTANTIATION_ALIASES
		"using ${_exec_alias} = ${_exec_type};\n"
	)
endforeach()

set(QSP_WEISS_KERNEL_ENTRIES
	"QUEST_QSVT_WEISS_KERNEL(instantiations::ComplexDouble)\n"
)
set(QSP_WEISS_STAGE_INTERP_HELPER_ENTRIES "")
set(QSP_WEISS_STAGE_INTERP_ENTRIES "")
set(QSP_WEISS_STAGE_NORM_ENTRIES "")
set(QSP_WEISS_STAGE_POINTWISE_ENTRIES "")
set(QSP_WEISS_STAGE_RESIDUAL_ENTRIES "")
set(QSP_WEISS_STAGE_ITERATION_ENTRIES "")
set(QSP_WEISS_STAGE_COMPLETE_ENTRIES "")
set(QSP_WEISS_ENTRY_INTERP_ENTRIES "")
set(QSP_WEISS_ENTRY_COMPLETE_ENTRIES "")

foreach(_exec_spec IN LISTS _qsp_utils_exec_pairs)
	string(REPLACE "|" ";" _exec_parts "${_exec_spec}")
	list(GET _exec_parts 1 _exec_alias)
	string(APPEND QSP_WEISS_STAGE_INTERP_HELPER_ENTRIES
		"QUEST_QSVT_WEISS_STAGE_INTERP_HELPERS(instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble)\n"
	)
	string(APPEND QSP_WEISS_STAGE_INTERP_ENTRIES
		"QUEST_QSVT_WEISS_STAGE_INTERP(instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble)\n"
	)
	string(APPEND QSP_WEISS_STAGE_NORM_ENTRIES
		"QUEST_QSVT_WEISS_STAGE_NORM(instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble)\n"
	)
	string(APPEND QSP_WEISS_STAGE_POINTWISE_ENTRIES
		"QUEST_QSVT_WEISS_STAGE_POINTWISE(instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble)\n"
	)
	string(APPEND QSP_WEISS_STAGE_RESIDUAL_ENTRIES
		"QUEST_QSVT_WEISS_STAGE_RESIDUAL(instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble)\n"
	)
	string(APPEND QSP_WEISS_STAGE_ITERATION_ENTRIES
		"QUEST_QSVT_WEISS_STAGE_ITERATION(instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble)\n"
	)
	string(APPEND QSP_WEISS_STAGE_COMPLETE_ENTRIES
		"QUEST_QSVT_WEISS_STAGE_COMPLETE(instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble)\n"
	)
	string(APPEND QSP_WEISS_ENTRY_INTERP_ENTRIES
		"QUEST_QSVT_WEISS_ENTRY_INTERP(details::instantiations::${_exec_alias}, details::instantiations::ComplexDouble)\n"
	)
	string(APPEND QSP_WEISS_ENTRY_COMPLETE_ENTRIES
		"QUEST_QSVT_WEISS_ENTRY_COMPLETE(details::instantiations::${_exec_alias}, details::instantiations::ComplexDouble)\n"
	)
endforeach()

configure_file(
	"${CMAKE_CURRENT_SOURCE_DIR}/cmake/weiss_instantiations.inc.in"
	"${qsp_weiss_instantiations_inc}"
	@ONLY
)

set(qsp_utils_instantiation_sources "")

# Weiss non-executor double kernels TU.
set(QSP_WEISS_SUPPRESS_DEFINES "#define QUEST_QSVT_WEISS_DEFINING_KERNELS 1\n")
string(CONCAT QSP_WEISS_INSTANTIATION_BODY
	"namespace qsp_tools::weiss::details {\n"
	"template auto exact_constant_residual_upper_bound<instantiations::ComplexDouble>(instantiations::ComplexDouble, instantiations::ComplexDouble) -> std::expected<double, Error>;\n"
	"template auto coefficient_l1_residual_upper_bound_impl<instantiations::ComplexDouble>(polynomial::Laurent<instantiations::ComplexDouble> const&, polynomial::Laurent<instantiations::ComplexDouble> const&) -> std::expected<double, Error>;\n"
	"template auto coefficient_l1_residual_upper_bound<instantiations::ComplexDouble>(polynomial::Laurent<instantiations::ComplexDouble> const&, polynomial::Laurent<instantiations::ComplexDouble> const&) -> std::expected<double, Error>;\n"
	"template auto contractivity_gap_lower_bound<double>(polynomial::SupNormEnclosure<double> const&) -> std::expected<double, Error>;\n"
	"template auto validate_completion_request<instantiations::ComplexDouble>(polynomial::Laurent<instantiations::ComplexDouble>, double, Options, NormOptions, std::optional<double>, std::optional<polynomial::SupNormEnclosure<double>>) -> std::expected<completion_state_pointer<instantiations::ComplexDouble>, Error>;\n"
	"template auto check_completion_gap<instantiations::ComplexDouble, IgnoreCompletionAdmission, IgnoreCompletionProgress>(completion_state_pointer<instantiations::ComplexDouble>, IgnoreCompletionAdmission const&, IgnoreCompletionProgress const&) -> std::expected<completion_state_pointer<instantiations::ComplexDouble>, Error>;\n"
	"template auto complete_exact_constant<instantiations::ComplexDouble, IgnoreCompletionProgress>(completion_state_pointer<instantiations::ComplexDouble>, IgnoreCompletionProgress const&) -> CompletionResult<instantiations::ComplexDouble>;\n"
	"template auto preflight_completion_iteration<instantiations::ComplexDouble, IgnoreCompletionProgress>(completion_state_pointer<instantiations::ComplexDouble>, IgnoreCompletionProgress const&) -> std::expected<completion_state_pointer<instantiations::ComplexDouble>, Error>;\n"
	"template auto evaluate_completion_grid<instantiations::ComplexDouble>(completion_state_pointer<instantiations::ComplexDouble>) -> std::expected<completion_state_pointer<instantiations::ComplexDouble>, Error>;\n"
	"template auto evaluate_analytic_completion_factor<instantiations::ComplexDouble>(completion_state_pointer<instantiations::ComplexDouble>) -> std::expected<completion_state_pointer<instantiations::ComplexDouble>, Error>;\n"
	"template auto prepare_completion_residual<instantiations::ComplexDouble>(completion_state_pointer<instantiations::ComplexDouble>) -> std::expected<completion_state_pointer<instantiations::ComplexDouble>, Error>;\n"
	"template auto completion_residual_coefficient<instantiations::ComplexDouble>(completion_state_pointer<instantiations::ComplexDouble> const&, std::size_t) -> residual_coefficient_result<double>;\n"
	"template auto decide_completion_iteration<instantiations::ComplexDouble, IgnoreCompletionProgress>(completion_state_pointer<instantiations::ComplexDouble>, IgnoreCompletionProgress const&) -> std::expected<completion_decision<instantiations::ComplexDouble>, Error>;\n"
	"}\n"
)
set(_weiss_kernels_cpp "${qsp_utils_generated_src_dir}/instantiate_weiss_kernels_double.cpp")
configure_file(
	"${CMAKE_CURRENT_SOURCE_DIR}/cmake/weiss_instantiate.cpp.in"
	"${_weiss_kernels_cpp}"
	@ONLY
)
list(APPEND qsp_utils_instantiation_sources "${_weiss_kernels_cpp}")

foreach(_exec_spec IN LISTS _qsp_utils_exec_pairs)
	string(REPLACE "|" ";" _exec_parts "${_exec_spec}")
	list(GET _exec_parts 0 _exec_id)
	list(GET _exec_parts 1 _exec_alias)

	# Weiss interp TU
	string(CONCAT QSP_WEISS_SUPPRESS_DEFINES
		"#define QUEST_QSVT_WEISS_DEFINING_INTERP_HELPERS 1\n"
		"#define QUEST_QSVT_WEISS_DEFINING_INTERP 1\n"
	)
	string(CONCAT QSP_WEISS_INSTANTIATION_BODY
		"namespace qsp_tools::weiss::details {\n"
		"template auto submit_interpolation_validation<instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble>(graph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&, graph::NodeId, std::shared_ptr<InterpolationState<instantiations::ComplexDouble>>) -> graph::IndexedNodeTask<std::shared_ptr<InterpolationState<instantiations::ComplexDouble>>, Error>;\n"
		"template auto submit_interpolation_demodulation<instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble>(graph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&, graph::NodeId, std::shared_ptr<InterpolationState<instantiations::ComplexDouble>>) -> graph::IndexedNodeTask<std::shared_ptr<InterpolationState<instantiations::ComplexDouble>>, Error>;\n"
		"template auto submit_interpolate_laurent<instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble>(graph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&, graph::NodeId, Eigen::VectorX<instantiations::ComplexDouble>, double, double) -> graph::IndexedNodeTask<polynomial::Laurent<instantiations::ComplexDouble>, Error>;\n"
		"}\n"
		"namespace qsp_tools::weiss {\n"
		"template auto interpolate_laurent<details::instantiations::${_exec_alias}, details::instantiations::ComplexDouble>(details::instantiations::${_exec_alias}, Eigen::VectorX<details::instantiations::ComplexDouble>, double, double) -> hpx::future<std::expected<polynomial::Laurent<details::instantiations::ComplexDouble>, Error>>;\n"
	)
	if(_exec_id STREQUAL "seq")
		string(APPEND QSP_WEISS_INSTANTIATION_BODY
			"template auto interpolate_laurent<details::instantiations::ComplexDouble>(Eigen::VectorX<details::instantiations::ComplexDouble> const&, double const&, double const&) -> std::expected<polynomial::Laurent<details::instantiations::ComplexDouble>, Error>;\n"
		)
	endif()
	string(APPEND QSP_WEISS_INSTANTIATION_BODY "}\n")
	set(_weiss_interp_cpp "${qsp_utils_generated_src_dir}/instantiate_weiss_interp_${_exec_id}.cpp")
	configure_file(
		"${CMAKE_CURRENT_SOURCE_DIR}/cmake/weiss_instantiate.cpp.in"
		"${_weiss_interp_cpp}"
		@ONLY
	)
	list(APPEND qsp_utils_instantiation_sources "${_weiss_interp_cpp}")

	# Weiss norm TU
	set(QSP_WEISS_SUPPRESS_DEFINES "#define QUEST_QSVT_WEISS_DEFINING_NORM 1\n")
	string(CONCAT QSP_WEISS_INSTANTIATION_BODY
		"namespace qsp_tools::weiss::details {\n"
		"template auto submit_completion_norm<instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble>(graph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&, graph::NodeId, completion_state_pointer<instantiations::ComplexDouble>) -> graph::IndexedNodeTask<completion_state_pointer<instantiations::ComplexDouble>, Error>;\n"
		"}\n"
	)
	set(_weiss_norm_cpp "${qsp_utils_generated_src_dir}/instantiate_weiss_norm_${_exec_id}.cpp")
	configure_file(
		"${CMAKE_CURRENT_SOURCE_DIR}/cmake/weiss_instantiate.cpp.in"
		"${_weiss_norm_cpp}"
		@ONLY
	)
	list(APPEND qsp_utils_instantiation_sources "${_weiss_norm_cpp}")

	# Weiss pointwise TU
	set(QSP_WEISS_SUPPRESS_DEFINES "#define QUEST_QSVT_WEISS_DEFINING_POINTWISE 1\n")
	string(CONCAT QSP_WEISS_INSTANTIATION_BODY
		"namespace qsp_tools::weiss::details {\n"
		"template auto submit_completion_logarithms<instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble>(graph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&, std::size_t, completion_state_pointer<instantiations::ComplexDouble>) -> graph::IndexedNodeTask<completion_state_pointer<instantiations::ComplexDouble>, Error>;\n"
		"template auto submit_first_completion_interpolation<instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble>(graph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&, std::size_t, completion_state_pointer<instantiations::ComplexDouble>) -> graph::IndexedNodeTask<completion_state_pointer<instantiations::ComplexDouble>, Error>;\n"
		"template auto submit_completion_exponentials<instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble>(graph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&, std::size_t, completion_state_pointer<instantiations::ComplexDouble>) -> graph::IndexedNodeTask<completion_state_pointer<instantiations::ComplexDouble>, Error>;\n"
		"template auto submit_second_completion_interpolation<instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble>(graph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&, std::size_t, completion_state_pointer<instantiations::ComplexDouble>) -> graph::IndexedNodeTask<completion_state_pointer<instantiations::ComplexDouble>, Error>;\n"
		"}\n"
	)
	set(_weiss_pw_cpp "${qsp_utils_generated_src_dir}/instantiate_weiss_pointwise_${_exec_id}.cpp")
	configure_file(
		"${CMAKE_CURRENT_SOURCE_DIR}/cmake/weiss_instantiate.cpp.in"
		"${_weiss_pw_cpp}"
		@ONLY
	)
	list(APPEND qsp_utils_instantiation_sources "${_weiss_pw_cpp}")

	# Weiss complete TU
	string(CONCAT QSP_WEISS_SUPPRESS_DEFINES
		"#define QUEST_QSVT_WEISS_DEFINING_RESIDUAL 1\n"
		"#define QUEST_QSVT_WEISS_DEFINING_ITERATION 1\n"
		"#define QUEST_QSVT_WEISS_DEFINING_COMPLETE 1\n"
	)
	string(CONCAT QSP_WEISS_INSTANTIATION_BODY
		"namespace qsp_tools::weiss::details {\n"
		"template auto submit_completion_residual<instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble, IgnoreCompletionProgress>(graph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&, std::size_t, completion_state_pointer<instantiations::ComplexDouble>, IgnoreCompletionProgress) -> graph::IndexedNodeTask<completion_state_pointer<instantiations::ComplexDouble>, Error>;\n"
		"template auto submit_completion_iteration<instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble, IgnoreCompletionProgress>(graph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&, graph::NodeId, completion_state_pointer<instantiations::ComplexDouble>, IgnoreCompletionProgress) -> graph::IndexedNodeTask<CompletionReport<instantiations::ComplexDouble>, Error>;\n"
		"template auto submit_complete<instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble, IgnoreCompletionAdmission, IgnoreCompletionProgress>(graph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&, graph::NodeId, polynomial::Laurent<instantiations::ComplexDouble>, double, Options, NormOptions, IgnoreCompletionAdmission, std::optional<double>, std::optional<polynomial::SupNormEnclosure<double>>, IgnoreCompletionProgress) -> graph::IndexedNodeTask<CompletionReport<instantiations::ComplexDouble>, Error>;\n"
		"}\n"
		"namespace qsp_tools::weiss {\n"
		"template auto complete<details::instantiations::${_exec_alias}, details::instantiations::ComplexDouble>(details::instantiations::${_exec_alias}, polynomial::Laurent<details::instantiations::ComplexDouble>, double, Options) -> hpx::future<CompletionResult<details::instantiations::ComplexDouble>>;\n"
	)
	if(_exec_id STREQUAL "seq")
		string(APPEND QSP_WEISS_INSTANTIATION_BODY
			"template auto complete<details::instantiations::ComplexDouble>(polynomial::Laurent<details::instantiations::ComplexDouble> const&, double, Options const&) -> CompletionResult<details::instantiations::ComplexDouble>;\n"
		)
	endif()
	string(APPEND QSP_WEISS_INSTANTIATION_BODY "}\n")
	set(_weiss_complete_cpp "${qsp_utils_generated_src_dir}/instantiate_weiss_complete_${_exec_id}.cpp")
	configure_file(
		"${CMAKE_CURRENT_SOURCE_DIR}/cmake/weiss_instantiate.cpp.in"
		"${_weiss_complete_cpp}"
		@ONLY
	)
	list(APPEND qsp_utils_instantiation_sources "${_weiss_complete_cpp}")
endforeach()

# ---- NLFT explicit instantiations (double / std::complex<double>) ----
string(CONCAT QSP_NLFT_INSTANTIATION_ALIASES
	"using ComplexDouble = std::complex<double>;\n"
	"using NoopObs = qsp_tools::detail::graph_execution::NoopObserver;\n"
)
foreach(_exec_spec IN LISTS _qsp_utils_exec_pairs)
	string(REPLACE "|" ";" _exec_parts "${_exec_spec}")
	list(GET _exec_parts 1 _exec_alias)
	list(GET _exec_parts 2 _exec_type)
	string(APPEND QSP_NLFT_INSTANTIATION_ALIASES
		"using ${_exec_alias} = ${_exec_type};\n"
	)
endforeach()

set(QSP_NLFT_KERNEL_ENTRIES
	"QUEST_QSVT_NLFT_KERNELS(instantiations::ComplexDouble)\n"
)
set(QSP_NLFT_SUBTREE_FWD_ENTRIES "")
set(QSP_NLFT_SUBTREE_INV_ENTRIES "")
set(QSP_NLFT_GRAPH_FWD_ENTRIES "")
set(QSP_NLFT_GRAPH_INV_ENTRIES "")
set(QSP_NLFT_ROOT_FWD_ENTRIES "")
set(QSP_NLFT_ROOT_INV_ENTRIES "")
set(QSP_NLFT_ENTRY_FWD_ENTRIES "")
set(QSP_NLFT_ENTRY_INV_ENTRIES "")

foreach(_exec_spec IN LISTS _qsp_utils_exec_pairs)
	string(REPLACE "|" ";" _exec_parts "${_exec_spec}")
	list(GET _exec_parts 1 _exec_alias)
	string(APPEND QSP_NLFT_SUBTREE_FWD_ENTRIES
		"QUEST_QSVT_NLFT_SUBTREE_FWD(instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble)\n"
	)
	string(APPEND QSP_NLFT_SUBTREE_INV_ENTRIES
		"QUEST_QSVT_NLFT_SUBTREE_INV(instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble)\n"
	)
	string(APPEND QSP_NLFT_GRAPH_FWD_ENTRIES
		"QUEST_QSVT_NLFT_GRAPH_FWD(instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble)\n"
	)
	string(APPEND QSP_NLFT_GRAPH_INV_ENTRIES
		"QUEST_QSVT_NLFT_GRAPH_INV(instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble)\n"
	)
	string(APPEND QSP_NLFT_ROOT_FWD_ENTRIES
		"QUEST_QSVT_NLFT_ROOT_FWD(instantiations::${_exec_alias}, instantiations::ComplexDouble)\n"
	)
	string(APPEND QSP_NLFT_ROOT_INV_ENTRIES
		"QUEST_QSVT_NLFT_ROOT_INV(instantiations::${_exec_alias}, instantiations::ComplexDouble)\n"
	)
	string(APPEND QSP_NLFT_ENTRY_FWD_ENTRIES
		"QUEST_QSVT_NLFT_ENTRY_FWD(details::instantiations::${_exec_alias}, details::instantiations::ComplexDouble)\n"
	)
	string(APPEND QSP_NLFT_ENTRY_INV_ENTRIES
		"QUEST_QSVT_NLFT_ENTRY_INV(details::instantiations::${_exec_alias}, details::instantiations::ComplexDouble)\n"
	)
endforeach()

configure_file(
	"${CMAKE_CURRENT_SOURCE_DIR}/cmake/nlft_instantiations.inc.in"
	"${qsp_nlft_instantiations_inc}"
	@ONLY
)

foreach(_exec_spec IN LISTS _qsp_utils_exec_pairs)
	string(REPLACE "|" ";" _exec_parts "${_exec_spec}")
	list(GET _exec_parts 0 _exec_id)
	list(GET _exec_parts 1 _exec_alias)

	# NLFT subtree forward TU
	set(QSP_NLFT_SUPPRESS_DEFINES "#define QUEST_QSVT_NLFT_DEFINING_SUBTREE_FWD 1\n")
	string(CONCAT QSP_NLFT_INSTANTIATION_BODY
		"namespace qsp_tools::nlft::details::nlft_graph_implementation {\n"
		"template auto submit_forward_subtree<instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble>(graph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&, std::shared_ptr<NlftWorkspace<instantiations::ComplexDouble>> const&, PlanNodeIndex const&, std::shared_ptr<ForwardCoefficientSource<instantiations::ComplexDouble> const> const&, std::size_t, std::size_t, PlanNodePlacement const&, std::optional<int>) -> graph::IndexedNodeTask<ResidentValue<instantiations::ComplexDouble, ScatteringPair<instantiations::ComplexDouble>>, Error>;\n"
		"}\n"
	)
	set(_nlft_sub_fwd_cpp "${qsp_utils_generated_src_dir}/instantiate_nlft_subtree_forward_${_exec_id}.cpp")
	configure_file(
		"${CMAKE_CURRENT_SOURCE_DIR}/cmake/nlft_instantiate.cpp.in"
		"${_nlft_sub_fwd_cpp}"
		@ONLY
	)
	list(APPEND qsp_utils_instantiation_sources "${_nlft_sub_fwd_cpp}")

	# NLFT subtree inverse TU (seq also defines double inverse kernels)
	set(QSP_NLFT_SUPPRESS_DEFINES "#define QUEST_QSVT_NLFT_DEFINING_SUBTREE_INV 1\n")
	set(QSP_NLFT_INSTANTIATION_BODY "")
	if(_exec_id STREQUAL "seq")
		string(APPEND QSP_NLFT_SUPPRESS_DEFINES "#define QUEST_QSVT_NLFT_DEFINING_KERNELS 1\n")
		string(APPEND QSP_NLFT_INSTANTIATION_BODY
			"namespace qsp_tools::nlft::details {\n"
			"template auto conjugate_owned<instantiations::ComplexDouble>(Laurent<instantiations::ComplexDouble>) -> std::expected<Laurent<instantiations::ComplexDouble>, Error>;\n"
			"template auto make_inverse_problem<instantiations::ComplexDouble>(Laurent<instantiations::ComplexDouble>, Laurent<instantiations::ComplexDouble>) -> std::expected<InverseProblem<instantiations::ComplexDouble>, Error>;\n"
			"template auto borrow_inverse_problem_rebased<instantiations::ComplexDouble>(Laurent<instantiations::ComplexDouble> const&, Laurent<instantiations::ComplexDouble> const&) -> std::expected<InverseProblem<instantiations::ComplexDouble>, Error>;\n"
			"}\n"
		)
	endif()
	string(APPEND QSP_NLFT_INSTANTIATION_BODY
		"namespace qsp_tools::nlft::details::nlft_graph_implementation {\n"
		"template auto submit_inverse_subtree<instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble>(graph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&, std::shared_ptr<NlftWorkspace<instantiations::ComplexDouble>> const&, std::shared_ptr<PlanNodeIndex const> const&, std::shared_ptr<std::vector<instantiations::ComplexDouble>> const&, InverseProblem<instantiations::ComplexDouble>, std::size_t, bool, graph::SemanticNode, PlanNodePlacement const&) -> graph::IndexedNodeTask<ResidentInverseAuxiliary<instantiations::ComplexDouble>, Error>;\n"
		"}\n"
	)
	set(_nlft_sub_inv_cpp "${qsp_utils_generated_src_dir}/instantiate_nlft_subtree_inverse_${_exec_id}.cpp")
	configure_file(
		"${CMAKE_CURRENT_SOURCE_DIR}/cmake/nlft_instantiate.cpp.in"
		"${_nlft_sub_inv_cpp}"
		@ONLY
	)
	list(APPEND qsp_utils_instantiation_sources "${_nlft_sub_inv_cpp}")

	# NLFT entry forward TU
	string(CONCAT QSP_NLFT_SUPPRESS_DEFINES
		"#define QUEST_QSVT_NLFT_DEFINING_GRAPH_FWD 1\n"
		"#define QUEST_QSVT_NLFT_DEFINING_ENTRY_FWD 1\n"
	)
	string(CONCAT QSP_NLFT_INSTANTIATION_BODY
		"namespace qsp_tools::nlft::details::nlft_graph_implementation {\n"
		"template auto submit_forward_graph<instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble>(graph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&, NlftPlan, std::shared_ptr<std::vector<instantiations::ComplexDouble> const>, std::size_t, int, PlanNodePlacement) -> std::expected<ForwardGraphSubmission<instantiations::ComplexDouble>, Error>;\n"
		"template auto submit_forward_graph<instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble>(graph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&, NlftPlan, std::shared_ptr<std::vector<instantiations::ComplexDouble> const>, std::size_t, int) -> std::expected<ForwardGraphSubmission<instantiations::ComplexDouble>, Error>;\n"
		"template auto submit_forward_graph<instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble>(graph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&, NlftPlan, std::vector<instantiations::ComplexDouble>, int, PlanNodePlacement) -> std::expected<ForwardGraphSubmission<instantiations::ComplexDouble>, Error>;\n"
		"template auto submit_forward_graph<instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble>(graph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&, NlftPlan, std::vector<instantiations::ComplexDouble>, int) -> std::expected<ForwardGraphSubmission<instantiations::ComplexDouble>, Error>;\n"
		"template auto submit_planned_forward_root<instantiations::${_exec_alias}, instantiations::ComplexDouble>(instantiations::${_exec_alias}, NlftPlan, std::shared_ptr<std::vector<instantiations::ComplexDouble> const>, std::size_t, int) -> hpx::future<ForwardResult<instantiations::ComplexDouble>>;\n"
		"}\n"
		"namespace qsp_tools::nlft {\n"
		"template auto submit_forward_transform<details::instantiations::${_exec_alias}, details::instantiations::ComplexDouble>(details::instantiations::${_exec_alias}, std::vector<details::instantiations::ComplexDouble>, int, Options) -> hpx::future<ForwardResult<details::instantiations::ComplexDouble>>;\n"
		"template auto forward_transform<details::instantiations::${_exec_alias}, details::instantiations::ComplexDouble>(details::instantiations::${_exec_alias}, std::vector<details::instantiations::ComplexDouble>, int, Options) -> hpx::future<ForwardResult<details::instantiations::ComplexDouble>>;\n"
	)
	if(_exec_id STREQUAL "seq")
		string(APPEND QSP_NLFT_INSTANTIATION_BODY
			"template auto forward_transform<details::instantiations::ComplexDouble>(std::vector<details::instantiations::ComplexDouble> const&, int) -> ForwardResult<details::instantiations::ComplexDouble>;\n"
		)
	endif()
	string(APPEND QSP_NLFT_INSTANTIATION_BODY "}\n")
	set(_nlft_entry_fwd_cpp "${qsp_utils_generated_src_dir}/instantiate_nlft_entry_forward_${_exec_id}.cpp")
	configure_file(
		"${CMAKE_CURRENT_SOURCE_DIR}/cmake/nlft_instantiate.cpp.in"
		"${_nlft_entry_fwd_cpp}"
		@ONLY
	)
	list(APPEND qsp_utils_instantiation_sources "${_nlft_entry_fwd_cpp}")

	# NLFT entry inverse TU
	string(CONCAT QSP_NLFT_SUPPRESS_DEFINES
		"#define QUEST_QSVT_NLFT_DEFINING_GRAPH_INV 1\n"
		"#define QUEST_QSVT_NLFT_DEFINING_ENTRY_INV 1\n"
	)
	string(CONCAT QSP_NLFT_INSTANTIATION_BODY
		"namespace qsp_tools::nlft::details::nlft_graph_implementation {\n"
		"template auto submit_inverse_graph<instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble>(graph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&, NlftPlan, InverseProblem<instantiations::ComplexDouble>, bool, PlanNodePlacement) -> std::expected<InverseGraphSubmission<instantiations::ComplexDouble>, Error>;\n"
		"template auto submit_inverse_graph<instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble>(graph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&, NlftPlan, InverseProblem<instantiations::ComplexDouble>, bool) -> std::expected<InverseGraphSubmission<instantiations::ComplexDouble>, Error>;\n"
		"template auto submit_inverse_graph<instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble>(graph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&, NlftPlan, Laurent<instantiations::ComplexDouble>, Laurent<instantiations::ComplexDouble>, bool, PlanNodePlacement) -> std::expected<InverseGraphSubmission<instantiations::ComplexDouble>, Error>;\n"
		"template auto submit_inverse_graph<instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::ComplexDouble>(graph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&, NlftPlan, Laurent<instantiations::ComplexDouble>, Laurent<instantiations::ComplexDouble>, bool) -> std::expected<InverseGraphSubmission<instantiations::ComplexDouble>, Error>;\n"
		"template auto submit_planned_inverse_root<instantiations::${_exec_alias}, instantiations::ComplexDouble>(instantiations::${_exec_alias}, NlftPlan, InverseProblem<instantiations::ComplexDouble>) -> hpx::future<InverseResult<instantiations::ComplexDouble>>;\n"
		"}\n"
		"namespace qsp_tools::nlft {\n"
		"template auto submit_inverse_transform<details::instantiations::${_exec_alias}, details::instantiations::ComplexDouble>(details::instantiations::${_exec_alias}, Laurent<details::instantiations::ComplexDouble>, Laurent<details::instantiations::ComplexDouble>, Options) -> hpx::future<InverseResult<details::instantiations::ComplexDouble>>;\n"
		"template auto inverse_transform<details::instantiations::${_exec_alias}, details::instantiations::ComplexDouble>(details::instantiations::${_exec_alias}, Laurent<details::instantiations::ComplexDouble>, Laurent<details::instantiations::ComplexDouble>, Options) -> hpx::future<InverseResult<details::instantiations::ComplexDouble>>;\n"
	)
	if(_exec_id STREQUAL "seq")
		string(APPEND QSP_NLFT_INSTANTIATION_BODY
			"template auto inverse_transform<details::instantiations::ComplexDouble>(Laurent<details::instantiations::ComplexDouble> const&, Laurent<details::instantiations::ComplexDouble> const&) -> InverseResult<details::instantiations::ComplexDouble>;\n"
		)
	endif()
	string(APPEND QSP_NLFT_INSTANTIATION_BODY "}\n")
	set(_nlft_entry_inv_cpp "${qsp_utils_generated_src_dir}/instantiate_nlft_entry_inverse_${_exec_id}.cpp")
	configure_file(
		"${CMAKE_CURRENT_SOURCE_DIR}/cmake/nlft_instantiate.cpp.in"
		"${_nlft_entry_inv_cpp}"
		@ONLY
	)
	list(APPEND qsp_utils_instantiation_sources "${_nlft_entry_inv_cpp}")
endforeach()

target_sources(
	qsp_utils
	PUBLIC FILE_SET
				 qsp_headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 include "${qsp_utils_generated_include_dir}"
				 FILES
				 "${qsp_utils_export_header}"
				 "${qsp_weiss_instantiations_inc}"
				 "${qsp_nlft_instantiations_inc}"
				 include/qsp_utils.hpp
				 include/qsp_execution_policy.hpp
				 include/chebyshev.hpp
				 include/golden_search.hpp
				 include/remez.hpp
				 include/qsp_approximation.hpp
				 include/qsp_approximation_hamiltonian.hpp
				 include/qsp_approximation_constrained.hpp
				 include/qsp_approximation_filters.hpp
				 include/qsp_approximation_reciprocal.hpp
				 include/qsp_approximation_search.hpp
				 include/qsp_approximation_barycentric.hpp
				 include/qsp_approximation_interpolation.hpp
				 include/critical_points.hpp
				 include/critical_points/contractors.hpp
				 include/critical_points/finder.hpp
				 include/critical_points/formatters.hpp
				 include/critical_points/root_isolation.hpp
				 include/critical_points/types.hpp
				 include/function_info.hpp
				 include/interval_derivative.hpp
				 include/detail/graph_execution.hpp
				 include/detail/chebyshev_interpolation.hpp
				 include/detail/remez_resources.hpp
				 include/detail/shared_owner_allocator.hpp
				 include/detail/graph_publication.hpp
				 include/detail/nlft_graph.hpp
				 include/detail/nlft_plan.hpp
				 include/detail/nlft_structured_convolution.hpp
				 include/detail/nlft_types.hpp
				 include/detail/nlft_workspace.hpp
				 include/detail/weiss_types.hpp
				 include/polynomial.hpp
				 include/polynomial/basis.hpp
				 include/polynomial/conversion.hpp
				 include/polynomial/core.hpp
				 include/polynomial/disc_norm.hpp
				 include/polynomial/evaluation.hpp
				 include/polynomial/formatting.hpp
				 include/polynomial/laurent_norms.hpp
				 include/polynomial/norms.hpp
				 include/polynomial/operations.hpp
				 include/polynomial/poly_base.hpp
				 include/nlft.hpp
				 include/weiss.hpp
)

target_sources(
	qsp_utils
	PRIVATE src/critical_points.cpp src/disc_norm.cpp src/golden_search.cpp
				src/nlft_plan.cpp src/polynomial.cpp src/qsp_approximation_kernels.cpp
				src/weiss.cpp
				${qsp_utils_instantiation_sources}
)
if(quest_qsvt_REDUCE_DEBUG_INFO)
	set_property(
		SOURCE src/nlft_plan.cpp
			   src/qsp_approximation_kernels.cpp
			   src/weiss.cpp
			   ${qsp_utils_instantiation_sources}
		APPEND PROPERTY COMPILE_OPTIONS
			"$<$<AND:$<CONFIG:Debug,RelWithDebInfo>,$<COMPILE_LANG_AND_ID:CXX,GNU>>:-g1>"
			"$<$<AND:$<CONFIG:Debug,RelWithDebInfo>,$<COMPILE_LANG_AND_ID:CXX,Clang,AppleClang>>:-gline-tables-only>"
	)
endif()
if(CMAKE_GENERATOR MATCHES "Ninja")
	set_property(
		TARGET qsp_utils PROPERTY JOB_POOL_COMPILE quest_qsp_template_tests
	)
endif()

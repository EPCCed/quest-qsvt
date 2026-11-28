add_library(qsp_solver)

target_link_libraries(qsp_solver PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(qsp_solver PUBLIC fmt::fmt-header-only)
target_link_libraries(qsp_solver PUBLIC spdlog::spdlog_header_only)
target_link_libraries(qsp_solver PUBLIC Eigen3::Eigen)
target_link_libraries(qsp_solver PUBLIC range-v3::range-v3)
target_link_libraries(qsp_solver PUBLIC autodiff::autodiff)
target_link_libraries(qsp_solver PUBLIC Boost::headers)
target_link_libraries(qsp_solver PUBLIC qsp_utils)
target_link_libraries(qsp_solver PUBLIC qsp_phase_conventions)

target_link_libraries(qsp_solver PUBLIC utilities)
target_link_libraries(qsp_solver PUBLIC qsvt_config)

set(qsp_solver_generated_include_dir "${CMAKE_CURRENT_BINARY_DIR}/include")
set(qsp_solver_generated_src_dir "${CMAKE_CURRENT_BINARY_DIR}/src/instantiations")
set(qsp_pipeline_instantiations_inc
	"${qsp_solver_generated_include_dir}/detail/qsp_pipeline_instantiations.inc"
)
set(qsp_approximation_instantiations_inc
	"${qsp_solver_generated_include_dir}/detail/qsp_approximation_instantiations.inc"
)

# Closed type sets for explicit instantiation of QSP pipeline stages and
# common entry points. Unlisted request/executor/observer types remain implicit.
set(_qsp_inst_exec_pairs
	"seq|SeqExec|qsp_tools::execution::SequencedExecutor"
	"sched|SchedExec|qsp_tools::execution::ScheduledExecutor"
)
set(_qsp_inst_reals "double|Double")
set(_qsp_inst_poly_bases
	"Chebyshev|Cheb"
	"Monomial|Mono"
	"Laurent|Laurent"
)
set(_qsp_inst_routes
	"phases|Phase"
	"controls|Control"
)

set(QSP_PIPELINE_INSTANTIATION_ALIASES "")
foreach(_exec_spec IN LISTS _qsp_inst_exec_pairs)
	string(REPLACE "|" ";" _exec_parts "${_exec_spec}")
	list(GET _exec_parts 1 _exec_alias)
	list(GET _exec_parts 2 _exec_type)
	string(APPEND QSP_PIPELINE_INSTANTIATION_ALIASES
		"using ${_exec_alias} = ${_exec_type};\n"
	)
endforeach()
string(APPEND QSP_PIPELINE_INSTANTIATION_ALIASES
	"using NoopObs = qsp_tools::detail::graph_execution::NoopObserver;\n"
)

set(_qsp_admitted_aliases "")
set(_qsp_phase_complex_aliases "")
set(_qsp_phase_real_aliases "")
set(_qsp_control_complex_aliases "")
set(_qsp_control_real_aliases "")
set(_qsp_poly_aliases "")

foreach(_real_spec IN LISTS _qsp_inst_reals)
	string(REPLACE "|" ";" _real_parts "${_real_spec}")
	list(GET _real_parts 0 _real_type)
	list(GET _real_parts 1 _real_suffix)

	foreach(_route_spec IN LISTS _qsp_inst_routes)
		string(REPLACE "|" ";" _route_parts "${_route_spec}")
		list(GET _route_parts 0 _route_val)
		list(GET _route_parts 1 _route_name)
		set(_adm_alias "Admitted${_route_name}s${_real_suffix}")
		string(APPEND QSP_PIPELINE_INSTANTIATION_ALIASES
			"using ${_adm_alias} = AdmittedSynthesisRequest<${_real_type}, PipelineRoute::${_route_val}>;\n"
		)
		list(APPEND _qsp_admitted_aliases "${_adm_alias}")
	endforeach()

	foreach(_base_spec IN LISTS _qsp_inst_poly_bases)
		string(REPLACE "|" ";" _base_parts "${_base_spec}")
		list(GET _base_parts 0 _base_class)
		list(GET _base_parts 1 _base_short)
		foreach(_scalar_kind IN ITEMS "Complex" "Real")
			if(_scalar_kind STREQUAL "Complex")
				set(_scalar_type "std::complex<${_real_type}>")
			else()
				set(_scalar_type "${_real_type}")
			endif()
			foreach(_route_spec IN LISTS _qsp_inst_routes)
				string(REPLACE "|" ";" _route_parts "${_route_spec}")
				list(GET _route_parts 1 _route_name)
				set(_req_alias "${_base_short}${_scalar_kind}${_route_name}${_real_suffix}")
				set(_req_class "Polynomial${_route_name}Request")
				string(APPEND QSP_PIPELINE_INSTANTIATION_ALIASES
					"using ${_req_alias} = ${_req_class}<polynomial::${_base_class}<${_scalar_type}>>;\n"
				)
				list(APPEND _qsp_poly_aliases "${_req_alias}")
				if(_route_name STREQUAL "Phase" AND _scalar_kind STREQUAL "Complex")
					list(APPEND _qsp_phase_complex_aliases "${_req_alias}")
				elseif(_route_name STREQUAL "Phase" AND _scalar_kind STREQUAL "Real")
					list(APPEND _qsp_phase_real_aliases "${_req_alias}")
				elseif(_route_name STREQUAL "Control" AND _scalar_kind STREQUAL "Complex")
					list(APPEND _qsp_control_complex_aliases "${_req_alias}")
				else()
					list(APPEND _qsp_control_real_aliases "${_req_alias}")
				endif()
			endforeach()
		endforeach()
	endforeach()
endforeach()

set(_qsp_all_entry_aliases ${_qsp_admitted_aliases} ${_qsp_poly_aliases})

set(QSP_PIPELINE_STAGE_ADMISSION_ENTRIES "")
set(QSP_PIPELINE_STAGE_COMPLETION_ENTRIES "")
set(QSP_PIPELINE_STAGE_GAMMA_ENTRIES "")
set(QSP_PIPELINE_STAGE_ANALYSIS_ENTRIES "")
set(QSP_PIPELINE_STAGE_TAIL_ENTRIES "")

foreach(_exec_spec IN LISTS _qsp_inst_exec_pairs)
	string(REPLACE "|" ";" _exec_parts "${_exec_spec}")
	list(GET _exec_parts 1 _exec_alias)
	foreach(_real_spec IN LISTS _qsp_inst_reals)
		string(REPLACE "|" ";" _real_parts "${_real_spec}")
		list(GET _real_parts 0 _real_type)
		string(APPEND QSP_PIPELINE_STAGE_COMPLETION_ENTRIES
			"QUEST_QSVT_QSP_STAGE_COMPLETION(instantiations::${_exec_alias}, instantiations::NoopObs, ${_real_type})\n"
		)
		string(APPEND QSP_PIPELINE_STAGE_GAMMA_ENTRIES
			"QUEST_QSVT_QSP_STAGE_GAMMA(instantiations::${_exec_alias}, instantiations::NoopObs, ${_real_type})\n"
		)
		foreach(_route_spec IN LISTS _qsp_inst_routes)
			string(REPLACE "|" ";" _route_parts "${_route_spec}")
			list(GET _route_parts 0 _route_val)
			string(APPEND QSP_PIPELINE_STAGE_ADMISSION_ENTRIES
				"QUEST_QSVT_QSP_STAGE_ADMISSION(instantiations::${_exec_alias}, instantiations::NoopObs, ${_real_type}, PipelineRoute::${_route_val})\n"
			)
			string(APPEND QSP_PIPELINE_STAGE_ANALYSIS_ENTRIES
				"QUEST_QSVT_QSP_STAGE_ANALYSIS(instantiations::${_exec_alias}, instantiations::NoopObs, ${_real_type}, PipelineRoute::${_route_val})\n"
			)
			string(APPEND QSP_PIPELINE_STAGE_TAIL_ENTRIES
				"QUEST_QSVT_QSP_STAGE_TAIL(instantiations::${_exec_alias}, instantiations::NoopObs, ${_real_type}, PipelineRoute::${_route_val})\n"
			)
		endforeach()
	endforeach()
endforeach()

set(QSP_PIPELINE_ENTRY_ADMIT_ENTRIES "")
set(QSP_PIPELINE_ENTRY_SUBMIT_ENTRIES "")
set(QSP_PIPELINE_ENTRY_RUN_ENTRIES "")
set(QSP_PIPELINE_ENTRY_SUBMIT_OBSERVED_ENTRIES "")

foreach(_exec_spec IN LISTS _qsp_inst_exec_pairs)
	string(REPLACE "|" ";" _exec_parts "${_exec_spec}")
	list(GET _exec_parts 1 _exec_alias)
	foreach(_req_alias IN LISTS _qsp_poly_aliases)
		string(APPEND QSP_PIPELINE_ENTRY_ADMIT_ENTRIES
			"QUEST_QSVT_QSP_ENTRY_ADMIT(detail::instantiations::${_exec_alias}, detail::instantiations::${_req_alias})\n"
		)
	endforeach()
	foreach(_req_alias IN LISTS _qsp_all_entry_aliases)
		string(APPEND QSP_PIPELINE_ENTRY_SUBMIT_ENTRIES
			"QUEST_QSVT_QSP_ENTRY_SUBMIT(detail::instantiations::${_exec_alias}, detail::instantiations::${_req_alias})\n"
		)
		string(APPEND QSP_PIPELINE_ENTRY_RUN_ENTRIES
			"QUEST_QSVT_QSP_ENTRY_RUN(detail::instantiations::${_exec_alias}, detail::instantiations::${_req_alias})\n"
		)
		string(APPEND QSP_PIPELINE_ENTRY_SUBMIT_OBSERVED_ENTRIES
			"QUEST_QSVT_QSP_ENTRY_SUBMIT_OBSERVED(instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::${_req_alias})\n"
		)
	endforeach()
endforeach()

configure_file(
	"${CMAKE_CURRENT_SOURCE_DIR}/cmake/qsp_pipeline_instantiations.inc.in"
	"${qsp_pipeline_instantiations_inc}"
	@ONLY
)

set(QSP_APPROX_INSTANTIATION_ALIASES "")
foreach(_real_spec IN LISTS _qsp_inst_reals)
	string(REPLACE "|" ";" _real_parts "${_real_spec}")
	list(GET _real_parts 0 _real_type)
	list(GET _real_parts 1 _real_suffix)
	string(APPEND QSP_APPROX_INSTANTIATION_ALIASES
		"using ApproxPhase${_real_suffix} = ApproximationPhaseRequest<${_real_type}>;\n"
	)
endforeach()

set(QSP_APPROX_ENTRY_ADMIT_ENTRIES "")
set(QSP_APPROX_ENTRY_SUBMIT_ENTRIES "")
set(QSP_APPROX_ENTRY_RUN_ENTRIES "")
set(QSP_APPROX_ENTRY_SYNTH_ENTRIES "")
foreach(_exec_spec IN LISTS _qsp_inst_exec_pairs)
	string(REPLACE "|" ";" _exec_parts "${_exec_spec}")
	list(GET _exec_parts 1 _exec_alias)
	foreach(_real_spec IN LISTS _qsp_inst_reals)
		string(REPLACE "|" ";" _real_parts "${_real_spec}")
		list(GET _real_parts 0 _real_type)
		list(GET _real_parts 1 _real_suffix)
		set(_approx_req "ApproxPhase${_real_suffix}")
		string(APPEND QSP_APPROX_ENTRY_ADMIT_ENTRIES
			"QUEST_QSVT_QSP_APPROX_ENTRY_ADMIT(detail::instantiations::${_exec_alias}, detail::instantiations::${_approx_req})\n"
		)
		string(APPEND QSP_APPROX_ENTRY_SUBMIT_ENTRIES
			"QUEST_QSVT_QSP_APPROX_ENTRY_SUBMIT(detail::instantiations::${_exec_alias}, detail::instantiations::${_approx_req})\n"
		)
		string(APPEND QSP_APPROX_ENTRY_RUN_ENTRIES
			"QUEST_QSVT_QSP_APPROX_ENTRY_RUN(detail::instantiations::${_exec_alias}, detail::instantiations::${_approx_req})\n"
		)
		string(APPEND QSP_APPROX_ENTRY_SYNTH_ENTRIES
			"QUEST_QSVT_QSP_APPROX_ENTRY_SYNTH(detail::instantiations::${_exec_alias}, ${_real_type})\n"
		)
	endforeach()
endforeach()

configure_file(
	"${CMAKE_CURRENT_SOURCE_DIR}/cmake/qsp_approximation_instantiations.inc.in"
	"${qsp_approximation_instantiations_inc}"
	@ONLY
)

set(qsp_solver_instantiation_sources "")

foreach(_exec_spec IN LISTS _qsp_inst_exec_pairs)
	string(REPLACE "|" ";" _exec_parts "${_exec_spec}")
	list(GET _exec_parts 0 _exec_id)
	list(GET _exec_parts 1 _exec_alias)

	# 1. Stage instantiation TUs (basis-independent, one stage + one executor each).
	foreach(_stage_id IN ITEMS "admission" "completion" "gamma" "analysis" "tail")
		string(TOUPPER "${_stage_id}" _stage_upper)
		set(QSP_STAGE_SUPPRESS_MACRO "QUEST_QSVT_QSP_DEFINING_STAGE_${_stage_upper}")
		set(QSP_STAGE_INSTANTIATION_BODY "")
		foreach(_real_spec IN LISTS _qsp_inst_reals)
			string(REPLACE "|" ";" _real_parts "${_real_spec}")
			list(GET _real_parts 0 _real_type)
			if(_stage_id STREQUAL "admission")
				foreach(_route_spec IN LISTS _qsp_inst_routes)
					string(REPLACE "|" ";" _route_parts "${_route_spec}")
					list(GET _route_parts 0 _route_val)
					string(APPEND QSP_STAGE_INSTANTIATION_BODY
						"template auto submit_target_admission<instantiations::${_exec_alias}, instantiations::NoopObs, ${_real_type}, PipelineRoute::${_route_val}>(\n"
						"\t\tgraph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&,\n"
						"\t\tgraph::IndexedNodeTask<PreparedPipelineTarget<${_real_type}>, PipelineStageFailure<${_real_type}>>)\n"
						"\t\t-> graph::IndexedNodeTask<PreparedPipelineTarget<${_real_type}>, PipelineStageFailure<${_real_type}>>;\n"
						"template auto submit_prepared_admission<instantiations::${_exec_alias}, instantiations::NoopObs, ${_real_type}, PipelineRoute::${_route_val}>(\n"
						"\t\tgraph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&,\n"
						"\t\tgraph::IndexedNodeTask<PreparedPipelineTarget<${_real_type}>, PipelineStageFailure<${_real_type}>>)\n"
						"\t\t-> PipelineNodeTask<${_real_type}, AdmittedSynthesisTarget<${_real_type}>>;\n\n"
					)
				endforeach()
			elseif(_stage_id STREQUAL "completion")
				string(APPEND QSP_STAGE_INSTANTIATION_BODY
					"template auto submit_completion_graph<instantiations::${_exec_alias}, instantiations::NoopObs, ${_real_type}, PipelineRetentionAllocator>(\n"
					"\t\tgraph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&,\n"
					"\t\tPreparedPipelineTarget<${_real_type}>,\n"
					"\t\tgraph::NodeId,\n"
					"\t\tPipelineRetentionAllocator)\n"
					"\t\t-> graph::IndexedNodeTask<std::shared_ptr<ReflectionInput<${_real_type}>>, PipelineStageFailure<${_real_type}>>;\n"
				)
			elseif(_stage_id STREQUAL "gamma")
				string(APPEND QSP_STAGE_INSTANTIATION_BODY
					"template auto submit_gamma_graph<instantiations::${_exec_alias}, instantiations::NoopObs, ${_real_type}, PipelineInverseSubmission, PipelineRetentionAllocator>(\n"
					"\t\tgraph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&,\n"
					"\t\tstd::shared_ptr<ReflectionInput<${_real_type}>>,\n"
					"\t\tstd::size_t,\n"
					"\t\tPipelineInverseSubmission,\n"
					"\t\tPipelineRetentionAllocator const&)\n"
					"\t\t-> graph::IndexedNodeTask<ReflectionReady<${_real_type}>, PipelineStageFailure<${_real_type}>>;\n"
				)
			elseif(_stage_id STREQUAL "analysis")
				foreach(_route_spec IN LISTS _qsp_inst_routes)
					string(REPLACE "|" ";" _route_parts "${_route_spec}")
					list(GET _route_parts 0 _route_val)
					string(APPEND QSP_STAGE_INSTANTIATION_BODY
						"template auto submit_optional_analysis<instantiations::${_exec_alias}, instantiations::NoopObs, ${_real_type}, PipelineRoute::${_route_val}>(\n"
						"\t\tgraph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&,\n"
						"\t\tPipelineNumericalState<${_real_type}, PipelineRoute::${_route_val}>)\n"
						"\t\t-> PipelineNodeTask<${_real_type}, PipelineNumericalState<${_real_type}, PipelineRoute::${_route_val}>>;\n\n"
					)
				endforeach()
			elseif(_stage_id STREQUAL "tail")
				foreach(_route_spec IN LISTS _qsp_inst_routes)
					string(REPLACE "|" ";" _route_parts "${_route_spec}")
					list(GET _route_parts 0 _route_val)
					string(APPEND QSP_STAGE_INSTANTIATION_BODY
						"template auto submit_prepared_tail<instantiations::${_exec_alias}, instantiations::NoopObs, ${_real_type}, PipelineRoute::${_route_val}>(\n"
						"\t\tgraph::GraphContext<instantiations::${_exec_alias}, instantiations::NoopObs> const&,\n"
						"\t\tgraph::IndexedNodeTask<PreparedPipelineTarget<${_real_type}>, PipelineStageFailure<${_real_type}>>,\n"
						"\t\tgraph::NodeId)\n"
						"\t\t-> PipelineNodeTask<${_real_type}, PipelineSynthesisValue<${_real_type}, PipelineRoute::${_route_val}>>;\n\n"
					)
				endforeach()
			endif()
		endforeach()

		set(_stage_cpp "${qsp_solver_generated_src_dir}/instantiate_stage_${_stage_id}_${_exec_id}.cpp")
		configure_file(
			"${CMAKE_CURRENT_SOURCE_DIR}/cmake/qsp_stage_instantiate.cpp.in"
			"${_stage_cpp}"
			@ONLY
		)
		list(APPEND qsp_solver_instantiation_sources "${_stage_cpp}")
	endforeach()

	# 2. Entry-point instantiation TUs (thin request wrappers calling extern stage templates;
	# split to one polynomial basis per TU to keep per-TU peak RSS low at full -g).
	string(JOIN "+" _qsp_admitted_joined ${_qsp_admitted_aliases})
	set(_qsp_entry_unit_specs "admitted|FALSE|${_qsp_admitted_joined}")
	foreach(_req_alias IN LISTS _qsp_poly_aliases)
		list(APPEND _qsp_entry_unit_specs "${_req_alias}|TRUE|${_req_alias}")
	endforeach()

	foreach(_entry_spec IN LISTS _qsp_entry_unit_specs)
		string(REPLACE "|" ";" _entry_parts "${_entry_spec}")
		list(GET _entry_parts 0 _group_id)
		list(GET _entry_parts 1 _group_has_admit)
		list(GET _entry_parts 2 _aliases_joined)
		string(REPLACE "+" ";" _group_aliases "${_aliases_joined}")

		set(QSP_ENTRY_INSTANTIATION_BODY "")
		foreach(_req_alias IN LISTS _group_aliases)
			if(_group_has_admit)
				string(APPEND QSP_ENTRY_INSTANTIATION_BODY
					"template auto admit_qsp<detail::instantiations::${_exec_alias}, detail::instantiations::${_req_alias}>(\n"
					"\t\tdetail::instantiations::${_exec_alias},\n"
					"\t\tdetail::instantiations::${_req_alias})\n"
					"\t\t-> std::expected<AdmittedSynthesisTarget<typename detail::instantiations::${_req_alias}::real_type>, PipelineFailure<typename detail::instantiations::${_req_alias}::real_type>>;\n"
				)
			endif()
			string(APPEND QSP_ENTRY_INSTANTIATION_BODY
				"namespace detail {\n"
				"template auto submit_qsp_observed<instantiations::${_exec_alias}, instantiations::NoopObs, instantiations::${_req_alias}>(\n"
				"\t\tinstantiations::${_exec_alias},\n"
				"\t\tinstantiations::${_req_alias},\n"
				"\t\tgraph::RootDescriptor,\n"
				"\t\tstd::size_t,\n"
				"\t\tstd::size_t,\n"
				"\t\tinstantiations::NoopObs)\n"
				"\t\t-> hpx::future<PipelineOperationResult<instantiations::${_req_alias}>>;\n"
				"}  // namespace detail\n"
				"template auto submit_qsp<detail::instantiations::${_exec_alias}, detail::instantiations::${_req_alias}>(\n"
				"\t\tdetail::instantiations::${_exec_alias},\n"
				"\t\tdetail::instantiations::${_req_alias})\n"
				"\t\t-> hpx::future<PipelineResult<typename detail::instantiations::${_req_alias}::real_type, detail::instantiations::${_req_alias}::route>>;\n"
				"template auto run_qsp<detail::instantiations::${_exec_alias}, detail::instantiations::${_req_alias}>(\n"
				"\t\tdetail::instantiations::${_exec_alias},\n"
				"\t\tdetail::instantiations::${_req_alias})\n"
				"\t\t-> PipelineResult<typename detail::instantiations::${_req_alias}::real_type, detail::instantiations::${_req_alias}::route>;\n\n"
			)
		endforeach()

		string(TOLOWER "${_group_id}" _group_file_id)
		set(_entry_cpp "${qsp_solver_generated_src_dir}/instantiate_entry_${_group_file_id}_${_exec_id}.cpp")
		configure_file(
			"${CMAKE_CURRENT_SOURCE_DIR}/cmake/qsp_entry_instantiate.cpp.in"
			"${_entry_cpp}"
			@ONLY
		)
		list(APPEND qsp_solver_instantiation_sources "${_entry_cpp}")
	endforeach()

	# 3. ApproximationPhaseRequest entry-point TUs.
	foreach(_real_spec IN LISTS _qsp_inst_reals)
		string(REPLACE "|" ";" _real_parts "${_real_spec}")
		list(GET _real_parts 0 _real_type)
		list(GET _real_parts 1 _real_suffix)
		set(QSP_APPROX_EXEC_ALIAS "${_exec_alias}")
		set(QSP_APPROX_REQ_ALIAS "ApproxPhase${_real_suffix}")
		set(_approx_cpp "${qsp_solver_generated_src_dir}/instantiate_entry_approx_${_real_type}_${_exec_id}.cpp")
		configure_file(
			"${CMAKE_CURRENT_SOURCE_DIR}/cmake/qsp_approx_entry_instantiate.cpp.in"
			"${_approx_cpp}"
			@ONLY
		)
		list(APPEND qsp_solver_instantiation_sources "${_approx_cpp}")
	endforeach()
endforeach()

target_sources(
	qsp_solver
	PUBLIC FILE_SET
				 qsp_headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 include "${qsp_solver_generated_include_dir}"
				 FILES
				 "${qsp_pipeline_instantiations_inc}"
				 "${qsp_approximation_instantiations_inc}"
				 include/qsp_control_sequence.hpp
				 include/qsp_direct_certificate.hpp
				 include/qsp_executor.hpp
				 include/qsp_solver.hpp
				 include/qsp_approximation_synthesis.hpp
				 include/detail/qsp_pipeline.hpp
				 include/detail/qsp_pipeline_graph.hpp
				 include/detail/qsp_pipeline_nodes.hpp
)
target_sources(
	qsp_solver
	PRIVATE src/qsp_completion_kernels.cpp
			src/qsp_direct_certificate.cpp
			src/qsp_solver.cpp
			${qsp_solver_instantiation_sources}
)
if(quest_qsvt_REDUCE_DEBUG_INFO)
	set_property(
		SOURCE ${qsp_solver_instantiation_sources}
			   src/qsp_completion_kernels.cpp
			   src/qsp_direct_certificate.cpp
		APPEND PROPERTY COMPILE_OPTIONS
			"$<$<AND:$<CONFIG:Debug,RelWithDebInfo>,$<COMPILE_LANG_AND_ID:CXX,GNU>>:-g1>"
			"$<$<AND:$<CONFIG:Debug,RelWithDebInfo>,$<COMPILE_LANG_AND_ID:CXX,Clang,AppleClang>>:-gline-tables-only>"
	)
endif()
if(CMAKE_GENERATOR MATCHES "Ninja")
	set_property(
		TARGET qsp_solver PROPERTY JOB_POOL_COMPILE quest_qsp_template_tests
	)
endif()

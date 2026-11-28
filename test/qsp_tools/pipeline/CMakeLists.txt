# Keep full debug information linkable by separating cohesive pipeline suites.
add_executable(
	unit_tests_qsp_pipeline_contracts
	api_contract_tests.cpp
	graph_lifecycle_observer_tests.cpp
	graph_phase_work_tests.cpp
	graph_control_work_tests.cpp
	graph_observer_test_support.hpp
	test_support.hpp
)
add_executable(
	unit_tests_qsp_pipeline_admission
	admission_policy_tests.cpp
	admission_retention_tests.cpp
	admission_sharing_tests.cpp
	admission_threshold_tests.cpp
	admitted_target_tests.cpp
	admitted_retention_tests.cpp
)
add_executable(
	unit_tests_qsp_pipeline_qualification
	admission_phase_qualification_tests.cpp
	admission_phase_qualification_runtime_tests.cpp
	admission_control_qualification_tests.cpp
	admission_control_qualification_runtime_tests.cpp
	admission_qualification_summary.hpp
	admission_qualification_test_support.hpp
)
add_executable(
	unit_tests_qsp_pipeline_failures
	late_inverse_evidence_tests.cpp
	inverse_failure_lifecycle_tests.cpp
	inverse_submission_tests.cpp
	completion_setup_failure_tests.cpp
	completion_failure_facts_tests.cpp
	late_inverse_test_support.hpp
)
add_executable(
	unit_tests_qsp_pipeline_telemetry
	root_telemetry_failure_tests.cpp
	root_telemetry_runtime_tests.cpp
	root_telemetry_control_failure_tests.cpp
	root_telemetry_control_runtime_tests.cpp
	root_telemetry_test_support.hpp
)
add_executable(
	unit_tests_qsp_pipeline_numerical
	numerical_evidence_tests.cpp
	numerical_default_phase_tests.cpp
	numerical_default_phase_runtime_tests.cpp
	numerical_default_control_tests.cpp
	numerical_default_control_runtime_tests.cpp
	numerical_root_publication_tests.cpp
	numerical_default_test_support.hpp
)
add_executable(
	unit_tests_qsp_pipeline_synthesis_admission
	synthesis_admission_phase_tests.cpp
	synthesis_admission_phase_runtime_tests.cpp
	synthesis_admission_control_tests.cpp
	synthesis_admission_control_runtime_tests.cpp
	synthesis_admission_test_support.hpp
)
add_executable(
	unit_tests_qsp_pipeline_analysis
	optional_phase_analysis_tests.cpp
	optional_diagnostic_tests.cpp
	optional_control_analysis_tests.cpp
	optional_analysis_submission_tests.cpp
	analysis_planner_phase_tests.cpp
	analysis_planner_phase_runtime_tests.cpp
	analysis_planner_control_tests.cpp
	analysis_planner_control_runtime_tests.cpp
	analysis_planner_test_support.hpp
)
add_executable(
	unit_tests_qsp_pipeline_ownership
	output_ownership_control_tests.cpp
	reflection_ownership_tests.cpp
	reflection_allocation_tests.cpp
	phase_total_acceptance_tests.cpp
	function_analysis_ownership_tests.cpp
)
add_executable(
	unit_tests_qsp_pipeline_reuse
	reuse_phase_margin_tests.cpp
	reuse_phase_margin_runtime_tests.cpp
	reuse_control_margin_tests.cpp
	reuse_control_margin_runtime_tests.cpp
	reuse_margin_test_support.hpp
	reuse_policy_tests.cpp
	reuse_preparation_tests.cpp
	reuse_retention_tests.cpp
	reuse_retention_runtime_tests.cpp
	reuse_retention_allocation_tests.cpp
	reuse_retention_test_support.hpp
)
add_executable(
	unit_tests_qsp_admission_work
	admission_work_tests.cpp
	admission_work_synthesis_tests.cpp
	admission_work_synthesis_runtime_tests.cpp
	admission_work_test_support.hpp
	admission_work_synthesis_test_support.hpp
)
set(
	pipeline_test_targets
	unit_tests_qsp_pipeline_contracts
	unit_tests_qsp_pipeline_admission
	unit_tests_qsp_pipeline_qualification
	unit_tests_qsp_pipeline_failures
	unit_tests_qsp_pipeline_telemetry
	unit_tests_qsp_pipeline_numerical
	unit_tests_qsp_pipeline_synthesis_admission
	unit_tests_qsp_pipeline_analysis
	unit_tests_qsp_pipeline_ownership
	unit_tests_qsp_pipeline_reuse
	unit_tests_qsp_admission_work
)

set(qsp_pipeline_observer_stage_sources "")
foreach(_exec_spec IN ITEMS
		"seq|qsp_tools::execution::SequencedExecutor"
		"sched|qsp_tools::execution::ScheduledExecutor")
	string(REPLACE "|" ";" _exec_parts "${_exec_spec}")
	list(GET _exec_parts 0 _exec_id)
	list(GET _exec_parts 1 _exec_type)
	foreach(_stage_id IN ITEMS "admission" "completion" "gamma" "analysis" "tail")
		string(TOUPPER "${_stage_id}" _stage_upper)
		set(QSP_OBSERVER_STAGE_SUPPRESS_MACRO
			"QUEST_QSVT_TEST_DEFINING_OBSERVER_STAGE_${_stage_upper}"
		)
		set(QSP_OBSERVER_STAGE_INSTANTIATION_BODY "")
		if(_stage_id STREQUAL "admission")
			foreach(_route_val IN ITEMS "phases" "controls")
				string(APPEND QSP_OBSERVER_STAGE_INSTANTIATION_BODY
					"template auto submit_target_admission<${_exec_type}, qsp_pipeline_test::CallbackObserver, double, PipelineRoute::${_route_val}>(\n"
					"\t\tgraph::GraphContext<${_exec_type}, qsp_pipeline_test::CallbackObserver> const&,\n"
					"\t\tgraph::IndexedNodeTask<PreparedPipelineTarget<double>, PipelineStageFailure<double>>)\n"
					"\t\t-> graph::IndexedNodeTask<PreparedPipelineTarget<double>, PipelineStageFailure<double>>;\n"
					"template auto submit_prepared_admission<${_exec_type}, qsp_pipeline_test::CallbackObserver, double, PipelineRoute::${_route_val}>(\n"
					"\t\tgraph::GraphContext<${_exec_type}, qsp_pipeline_test::CallbackObserver> const&,\n"
					"\t\tgraph::IndexedNodeTask<PreparedPipelineTarget<double>, PipelineStageFailure<double>>)\n"
					"\t\t-> PipelineNodeTask<double, AdmittedSynthesisTarget<double>>;\n\n"
				)
			endforeach()
		elseif(_stage_id STREQUAL "completion")
			string(APPEND QSP_OBSERVER_STAGE_INSTANTIATION_BODY
				"template auto submit_completion_graph<${_exec_type}, qsp_pipeline_test::CallbackObserver, double, PipelineRetentionAllocator>(\n"
				"\t\tgraph::GraphContext<${_exec_type}, qsp_pipeline_test::CallbackObserver> const&,\n"
				"\t\tPreparedPipelineTarget<double>,\n"
				"\t\tgraph::NodeId,\n"
				"\t\tPipelineRetentionAllocator)\n"
				"\t\t-> graph::IndexedNodeTask<std::shared_ptr<ReflectionInput<double>>, PipelineStageFailure<double>>;\n"
			)
		elseif(_stage_id STREQUAL "gamma")
			string(APPEND QSP_OBSERVER_STAGE_INSTANTIATION_BODY
				"template auto submit_gamma_graph<${_exec_type}, qsp_pipeline_test::CallbackObserver, double, PipelineInverseSubmission, PipelineRetentionAllocator>(\n"
				"\t\tgraph::GraphContext<${_exec_type}, qsp_pipeline_test::CallbackObserver> const&,\n"
				"\t\tstd::shared_ptr<ReflectionInput<double>>,\n"
				"\t\tstd::size_t,\n"
				"\t\tPipelineInverseSubmission,\n"
				"\t\tPipelineRetentionAllocator const&)\n"
				"\t\t-> graph::IndexedNodeTask<ReflectionReady<double>, PipelineStageFailure<double>>;\n"
			)
		elseif(_stage_id STREQUAL "analysis")
			foreach(_route_val IN ITEMS "phases" "controls")
				string(APPEND QSP_OBSERVER_STAGE_INSTANTIATION_BODY
					"template auto submit_optional_analysis<${_exec_type}, qsp_pipeline_test::CallbackObserver, double, PipelineRoute::${_route_val}>(\n"
					"\t\tgraph::GraphContext<${_exec_type}, qsp_pipeline_test::CallbackObserver> const&,\n"
					"\t\tPipelineNumericalState<double, PipelineRoute::${_route_val}>)\n"
					"\t\t-> PipelineNodeTask<double, PipelineNumericalState<double, PipelineRoute::${_route_val}>>;\n\n"
				)
			endforeach()
		elseif(_stage_id STREQUAL "tail")
			foreach(_route_val IN ITEMS "phases" "controls")
				string(APPEND QSP_OBSERVER_STAGE_INSTANTIATION_BODY
					"template auto submit_prepared_tail<${_exec_type}, qsp_pipeline_test::CallbackObserver, double, PipelineRoute::${_route_val}>(\n"
					"\t\tgraph::GraphContext<${_exec_type}, qsp_pipeline_test::CallbackObserver> const&,\n"
					"\t\tgraph::IndexedNodeTask<PreparedPipelineTarget<double>, PipelineStageFailure<double>>,\n"
					"\t\tgraph::NodeId)\n"
					"\t\t-> PipelineNodeTask<double, PipelineSynthesisValue<double, PipelineRoute::${_route_val}>>;\n\n"
				)
			endforeach()
		endif()
		set(_obs_stage_cpp "${CMAKE_CURRENT_BINARY_DIR}/observer_stages/observer_stage_${_stage_id}_${_exec_id}.cpp")
		configure_file(
			"${CMAKE_CURRENT_SOURCE_DIR}/observer_stage_instantiate.cpp.in"
			"${_obs_stage_cpp}"
			@ONLY
		)
		list(APPEND qsp_pipeline_observer_stage_sources "${_obs_stage_cpp}")
	endforeach()
endforeach()

add_library(qsp_pipeline_test_observer_stages STATIC
	${qsp_pipeline_observer_stage_sources}
)
qsp_add_test_headers(
	qsp_pipeline_test_observer_stages
	qsp_pipeline_observer_test_headers
	graph_observer_test_support.hpp
	test_support.hpp
)
target_link_libraries(
	qsp_pipeline_test_observer_stages
	PRIVATE HPX::hpx
			quest_qsvt::quest_qsvt_warnings
			quest_qsvt::quest_qsvt_options
			Eigen3::Eigen
			fmt::fmt-header-only
			spdlog::spdlog_header_only
			range-v3::range-v3
			quest_qsvt::qsvt_config
			quest_qsvt::utilities
			quest_qsvt::qsp_tools
	PUBLIC qsp_common_test_observer
			qsp_weiss_test_observer_stages
			qsp_nlft_test_observer_stages
)
qsp_limit_template_test_compilation(qsp_pipeline_test_observer_stages)

add_custom_target(unit_tests_qsp_pipeline DEPENDS ${pipeline_test_targets})

foreach(pipeline_test_target IN LISTS pipeline_test_targets)
	target_link_libraries(
		${pipeline_test_target}
		PRIVATE HPX::hpx
				quest_qsvt::quest_qsvt_warnings
				quest_qsvt::quest_qsvt_options
				Catch2::Catch2WithMain
				Eigen3::Eigen
				fmt::fmt-header-only
				spdlog::spdlog_header_only
				range-v3::range-v3
				quest_qsvt::qsvt_config
				quest_qsvt::utilities
				quest_qsvt::qsp_tools
				qsp_pipeline_test_observer_stages
	)
	qsp_limit_template_test_compilation(${pipeline_test_target})
	set_target_properties(
		${pipeline_test_target}
		PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/.."
	)
	catch_discover_tests(
		${pipeline_test_target}
		TEST_PREFIX
		"unittests.qsp_pipeline."
		REPORTER
		XML
		WORKING_DIRECTORY
		"${CMAKE_CURRENT_BINARY_DIR}/.."
		OUTPUT_DIR
		"${CMAKE_CURRENT_BINARY_DIR}/.."
		OUTPUT_PREFIX
		"unittests.qsp_pipeline."
		OUTPUT_SUFFIX
		.xml
	)
endforeach()

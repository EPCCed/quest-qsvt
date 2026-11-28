set(_nlft_obs_exec_pairs
	"seq|NlftObsSeqExec"
	"sched|NlftObsSchedExec"
)
set(_nlft_obs_generated_dir "${CMAKE_CURRENT_BINARY_DIR}/observer_stages")
set(_nlft_obs_stage_sources "")

foreach(_exec_spec IN LISTS _nlft_obs_exec_pairs)
	string(REPLACE "|" ";" _exec_parts "${_exec_spec}")
	list(GET _exec_parts 0 _exec_id)
	list(GET _exec_parts 1 _exec_alias)

	set(QSP_NLFT_OBS_SUPPRESS_MACRO "QUEST_QSVT_TEST_DEFINING_NLFT_OBS_SUBTREE_FWD")
	set(QSP_NLFT_OBS_INSTANTIATION_BODY
		"template auto submit_forward_subtree<${_exec_alias}, NlftObs, NlftObsScalar>(graph::GraphContext<${_exec_alias}, NlftObs> const&, std::shared_ptr<NlftWorkspace<NlftObsScalar>> const&, PlanNodeIndex const&, std::shared_ptr<ForwardCoefficientSource<NlftObsScalar> const> const&, std::size_t, std::size_t, PlanNodePlacement const&, std::optional<int>) -> graph::IndexedNodeTask<ResidentValue<NlftObsScalar, ScatteringPair<NlftObsScalar>>, Error>;\n"
	)
	set(_cpp "${_nlft_obs_generated_dir}/nlft_obs_subtree_fwd_${_exec_id}.cpp")
	configure_file(
		"${CMAKE_CURRENT_SOURCE_DIR}/cmake/nlft_observer_stage_instantiate.cpp.in"
		"${_cpp}"
		@ONLY
	)
	list(APPEND _nlft_obs_stage_sources "${_cpp}")

	set(QSP_NLFT_OBS_SUPPRESS_MACRO "QUEST_QSVT_TEST_DEFINING_NLFT_OBS_SUBTREE_INV")
	set(QSP_NLFT_OBS_INSTANTIATION_BODY
		"template auto submit_inverse_subtree<${_exec_alias}, NlftObs, NlftObsScalar>(graph::GraphContext<${_exec_alias}, NlftObs> const&, std::shared_ptr<NlftWorkspace<NlftObsScalar>> const&, std::shared_ptr<PlanNodeIndex const> const&, std::shared_ptr<std::vector<NlftObsScalar>> const&, InverseProblem<NlftObsScalar>, std::size_t, bool, graph::SemanticNode, PlanNodePlacement const&) -> graph::IndexedNodeTask<ResidentInverseAuxiliary<NlftObsScalar>, Error>;\n"
	)
	set(_cpp "${_nlft_obs_generated_dir}/nlft_obs_subtree_inv_${_exec_id}.cpp")
	configure_file(
		"${CMAKE_CURRENT_SOURCE_DIR}/cmake/nlft_observer_stage_instantiate.cpp.in"
		"${_cpp}"
		@ONLY
	)
	list(APPEND _nlft_obs_stage_sources "${_cpp}")

	set(QSP_NLFT_OBS_SUPPRESS_MACRO "QUEST_QSVT_TEST_DEFINING_NLFT_OBS_GRAPH_FWD")
	string(CONCAT QSP_NLFT_OBS_INSTANTIATION_BODY
		"template auto submit_forward_graph<${_exec_alias}, NlftObs, NlftObsScalar>(graph::GraphContext<${_exec_alias}, NlftObs> const&, NlftPlan, std::shared_ptr<std::vector<NlftObsScalar> const>, std::size_t, int, PlanNodePlacement) -> std::expected<ForwardGraphSubmission<NlftObsScalar>, Error>;\n"
		"template auto submit_forward_graph<${_exec_alias}, NlftObs, NlftObsScalar>(graph::GraphContext<${_exec_alias}, NlftObs> const&, NlftPlan, std::shared_ptr<std::vector<NlftObsScalar> const>, std::size_t, int) -> std::expected<ForwardGraphSubmission<NlftObsScalar>, Error>;\n"
		"template auto submit_forward_graph<${_exec_alias}, NlftObs, NlftObsScalar>(graph::GraphContext<${_exec_alias}, NlftObs> const&, NlftPlan, std::vector<NlftObsScalar>, int, PlanNodePlacement) -> std::expected<ForwardGraphSubmission<NlftObsScalar>, Error>;\n"
		"template auto submit_forward_graph<${_exec_alias}, NlftObs, NlftObsScalar>(graph::GraphContext<${_exec_alias}, NlftObs> const&, NlftPlan, std::vector<NlftObsScalar>, int) -> std::expected<ForwardGraphSubmission<NlftObsScalar>, Error>;\n"
	)
	set(_cpp "${_nlft_obs_generated_dir}/nlft_obs_graph_fwd_${_exec_id}.cpp")
	configure_file(
		"${CMAKE_CURRENT_SOURCE_DIR}/cmake/nlft_observer_stage_instantiate.cpp.in"
		"${_cpp}"
		@ONLY
	)
	list(APPEND _nlft_obs_stage_sources "${_cpp}")

	set(QSP_NLFT_OBS_SUPPRESS_MACRO "QUEST_QSVT_TEST_DEFINING_NLFT_OBS_GRAPH_INV")
	string(CONCAT QSP_NLFT_OBS_INSTANTIATION_BODY
		"template auto submit_inverse_graph<${_exec_alias}, NlftObs, NlftObsScalar>(graph::GraphContext<${_exec_alias}, NlftObs> const&, NlftPlan, InverseProblem<NlftObsScalar>, bool, PlanNodePlacement) -> std::expected<InverseGraphSubmission<NlftObsScalar>, Error>;\n"
		"template auto submit_inverse_graph<${_exec_alias}, NlftObs, NlftObsScalar>(graph::GraphContext<${_exec_alias}, NlftObs> const&, NlftPlan, InverseProblem<NlftObsScalar>, bool) -> std::expected<InverseGraphSubmission<NlftObsScalar>, Error>;\n"
		"template auto submit_inverse_graph<${_exec_alias}, NlftObs, NlftObsScalar>(graph::GraphContext<${_exec_alias}, NlftObs> const&, NlftPlan, Laurent<NlftObsScalar>, Laurent<NlftObsScalar>, bool, PlanNodePlacement) -> std::expected<InverseGraphSubmission<NlftObsScalar>, Error>;\n"
		"template auto submit_inverse_graph<${_exec_alias}, NlftObs, NlftObsScalar>(graph::GraphContext<${_exec_alias}, NlftObs> const&, NlftPlan, Laurent<NlftObsScalar>, Laurent<NlftObsScalar>, bool) -> std::expected<InverseGraphSubmission<NlftObsScalar>, Error>;\n"
	)
	set(_cpp "${_nlft_obs_generated_dir}/nlft_obs_graph_inv_${_exec_id}.cpp")
	configure_file(
		"${CMAKE_CURRENT_SOURCE_DIR}/cmake/nlft_observer_stage_instantiate.cpp.in"
		"${_cpp}"
		@ONLY
	)
	list(APPEND _nlft_obs_stage_sources "${_cpp}")
endforeach()

add_library(qsp_nlft_test_observer_stages STATIC ${_nlft_obs_stage_sources})
target_sources(
	qsp_nlft_test_observer_stages
	PRIVATE FILE_SET nlft_observer_headers
			TYPE HEADERS
			BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}"
			FILES test_support.hpp
)
target_link_libraries(
	qsp_nlft_test_observer_stages
	PRIVATE quest_qsvt::quest_qsvt_warnings
			quest_qsvt::quest_qsvt_options
			Catch2::Catch2
			qsp_utils
	PUBLIC qsp_common_test_observer
)
qsp_limit_template_test_compilation(qsp_nlft_test_observer_stages)

add_executable(unit_tests_nlft_executor_roots)
target_sources(
	unit_tests_nlft_executor_roots
	PRIVATE contract_tests.cpp
			publication_tests.cpp
			resource_tests.cpp
			scheduled_tests.cpp
			topology_tests.cpp
			test_support.hpp
)
target_link_libraries(
	unit_tests_nlft_executor_roots
	PRIVATE quest_qsvt::quest_qsvt_warnings
			quest_qsvt::quest_qsvt_options
			Catch2::Catch2WithMain
			qsp_utils
			qsp_nlft_test_observer_stages
)
qsp_limit_template_test_compilation(unit_tests_nlft_executor_roots)
set_target_properties(
	unit_tests_nlft_executor_roots
	PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/.."
)
catch_discover_tests(
	unit_tests_nlft_executor_roots
	TEST_PREFIX
	"unittests.nlft_executor_roots."
	REPORTER
	XML
	WORKING_DIRECTORY
	"${CMAKE_CURRENT_BINARY_DIR}/.."
	OUTPUT_DIR
	"${CMAKE_CURRENT_BINARY_DIR}/.."
	OUTPUT_PREFIX
	"unittests.nlft_executor_roots."
	OUTPUT_SUFFIX
	.xml
)

foreach(nlft_worker_count IN ITEMS 2 4)
	add_test(
		NAME
			"unittests.nlft_executor_roots.scheduled_${nlft_worker_count}_workers"
		COMMAND
			$<TARGET_FILE:unit_tests_nlft_executor_roots> "[scheduled-parity]"
	)
	set_tests_properties(
		"unittests.nlft_executor_roots.scheduled_${nlft_worker_count}_workers"
		PROPERTIES
			ENVIRONMENT "QUEST_QSVT_NLFT_TEST_WORKERS=${nlft_worker_count}"
			PROCESSORS ${nlft_worker_count}
			TIMEOUT 120
			WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/.."
	)
endforeach()

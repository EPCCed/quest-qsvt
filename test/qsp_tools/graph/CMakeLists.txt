add_executable(unit_tests_qsp_graph_execution)
target_sources(
	unit_tests_qsp_graph_execution
	PRIVATE admission_activity_tests.cpp
			bulk_policy_tests.cpp
			block_plan_tests.cpp
			dataflow_tests.cpp
			error_mapping_tests.cpp
			sequenced_fenv_tests.cpp
			fenv_support.hpp
			test_support.hpp
)
target_link_libraries(
	unit_tests_qsp_graph_execution
	PRIVATE HPX::hpx
			quest_qsvt::quest_qsvt_warnings
			quest_qsvt::quest_qsvt_options
			Catch2::Catch2WithMain
			qsp_utils
)
qsp_limit_template_test_compilation(unit_tests_qsp_graph_execution)
set_target_properties(
	unit_tests_qsp_graph_execution
	PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/.."
)
catch_discover_tests(
	unit_tests_qsp_graph_execution
	TEST_PREFIX
	"unittests.qsp_graph_execution."
	REPORTER
	XML
	WORKING_DIRECTORY
	"${CMAKE_CURRENT_BINARY_DIR}/.."
	OUTPUT_DIR
	"${CMAKE_CURRENT_BINARY_DIR}/.."
	OUTPUT_PREFIX
	"unittests.qsp_graph_execution."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_qsp_graph_execution_runtime)
target_sources(
	unit_tests_qsp_graph_execution_runtime
	PRIVATE ../graph_execution_runtime_tests.cpp
)
target_link_libraries(
	unit_tests_qsp_graph_execution_runtime
	PRIVATE HPX::hpx
			quest_qsvt::quest_qsvt_warnings
			quest_qsvt::quest_qsvt_options
			Catch2::Catch2WithMain
			qsp_utils
)
qsp_limit_template_test_compilation(unit_tests_qsp_graph_execution_runtime)
set_target_properties(
	unit_tests_qsp_graph_execution_runtime
	PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/.."
)
catch_discover_tests(
	unit_tests_qsp_graph_execution_runtime
	TEST_PREFIX
	"unittests.qsp_graph_execution_runtime."
	REPORTER
	XML
	WORKING_DIRECTORY
	"${CMAKE_CURRENT_BINARY_DIR}/.."
	OUTPUT_DIR
	"${CMAKE_CURRENT_BINARY_DIR}/.."
	OUTPUT_PREFIX
	"unittests.qsp_graph_execution_runtime."
	OUTPUT_SUFFIX
	.xml
)

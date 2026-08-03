add_library(qsvt_circuit_test_access INTERFACE)
target_sources(
	qsvt_circuit_test_access
	INTERFACE
		FILE_SET qsvt_circuit_test_headers
		TYPE HEADERS
		BASE_DIRS "${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/circuit"
		FILES
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/circuit/content_identity_test_support.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/circuit/freeze_inspector.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/circuit/numeric_bounds.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/circuit/numeric_environment.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/circuit/projector_test_support.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/circuit/stats_test_fixture.hpp"
)

add_executable(unit_tests_circuit_core)
target_sources(
	unit_tests_circuit_core
	PRIVATE
		circuit_values_tests.cpp
		circuit_payload_tests.cpp
		circuit_content_identity_tests.cpp
		circuit_numeric_environment_tests.cpp
		circuit_expression_tests.cpp
		circuit_freeze_tests.cpp
		circuit_inspection_tests.cpp
		recording_backend_tests.cpp
		circuit_stats_tests.cpp
		gate_registry_tests.cpp
)
target_link_libraries(
	unit_tests_circuit_core
	PRIVATE
		quest_qsvt::quest_qsvt_warnings
		quest_qsvt::quest_qsvt_options
		Catch2::Catch2WithMain
		Threads::Threads
		quest_qsvt::circuit_core
		qsvt_circuit_test_access
)
qsvt_test_pin_runtime_output(unit_tests_circuit_core)
catch_discover_tests(
	unit_tests_circuit_core
	TEST_PREFIX "unittests.circuit_core."
	REPORTER XML
	OUTPUT_DIR "${QSVT_TOOLS_TEST_BINARY_DIR}"
	OUTPUT_PREFIX "unittests.circuit_core."
	OUTPUT_SUFFIX .xml
)

add_executable(
	circuit_numeric_environment_trap_test
	circuit_numeric_environment_trap_test.cpp
)
target_link_libraries(
	circuit_numeric_environment_trap_test
	PRIVATE
		quest_qsvt::quest_qsvt_warnings
		quest_qsvt::quest_qsvt_options
		quest_qsvt::circuit_core
		qsvt_circuit_test_access
)
qsvt_test_pin_runtime_output(circuit_numeric_environment_trap_test)
add_test(
	NAME unittests.circuit_core.numeric_environment.trap_control_state
	COMMAND circuit_numeric_environment_trap_test
)
set_tests_properties(
	unittests.circuit_core.numeric_environment.trap_control_state
	PROPERTIES SKIP_RETURN_CODE 77
)

add_executable(
	circuit_numeric_environment_x86_rounding_test
	circuit_numeric_environment_x86_rounding_test.cpp
)
target_link_libraries(
	circuit_numeric_environment_x86_rounding_test
	PRIVATE
		quest_qsvt::quest_qsvt_warnings
		quest_qsvt::quest_qsvt_options
		quest_qsvt::circuit_core
		qsvt_circuit_test_access
)
qsvt_test_pin_runtime_output(circuit_numeric_environment_x86_rounding_test)
add_test(
	NAME unittests.circuit_core.numeric_environment.x86_split_rounding
	COMMAND circuit_numeric_environment_x86_rounding_test
)
set_tests_properties(
	unittests.circuit_core.numeric_environment.x86_split_rounding
	PROPERTIES SKIP_RETURN_CODE 77
)
add_dependencies(
	unit_tests_circuit_core
	circuit_numeric_environment_trap_test
	circuit_numeric_environment_x86_rounding_test
)

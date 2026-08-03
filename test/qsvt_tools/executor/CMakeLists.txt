add_library(qsvt_executor_test_access INTERFACE)
target_sources(
	qsvt_executor_test_access
	INTERFACE
		FILE_SET qsvt_executor_test_headers
		TYPE HEADERS
		BASE_DIRS "${CMAKE_SOURCE_DIR}/src/qsvt_tools/src"
		FILES
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/apply_instruction.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/execution_context.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/instruction.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/lowering.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/native_api.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/native_cache.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/native_resource.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/numerical_proof.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/planning.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/preparation_transaction.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/prepared_stats.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/prepared_storage.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/structured_scratch.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/transform_native.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/unitary_certificate.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/validation.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/circuit/freeze_inspector.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/circuit/numeric_environment.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/circuit/projector_test_support.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/circuit/stats_test_fixture.hpp"
)

add_executable(unit_tests_quest_executor)
target_sources(
	unit_tests_quest_executor
	PRIVATE
		quest_executor_lowering_tests.cpp
		quest_executor_validation_tests.cpp
		quest_executor_numerical_tests.cpp
		quest_executor_gate_conformance_tests.cpp
		quest_executor_differential_tests.cpp
		quest_executor_api_tests.cpp
		quest_executor_application_tests.cpp
		quest_executor_execution_tests.cpp
		quest_executor_fault_injection_tests.cpp
		quest_executor_prepared_storage_tests.cpp
		quest_executor_stats_tests.cpp
		quest_executor_cache_tests.cpp
		quest_executor_scratch_tests.cpp
		quest_executor_resource_tests.cpp
)
target_link_libraries(
	unit_tests_quest_executor
	PRIVATE
		quest_qsvt::quest_qsvt_warnings
		quest_qsvt::quest_qsvt_options
		quest_test_runner
		qsvt_quest_executor
		qsvt_executor_test_access
		qsvt_tools_test_support
)
qsvt_test_pin_runtime_output(unit_tests_quest_executor)

function(qsvt_discover_executor_tests spec prefix)
	catch_discover_tests(
		unit_tests_quest_executor
		TEST_SPEC "${spec}"
		TEST_PREFIX "${prefix}"
		REPORTER XML
		OUTPUT_DIR "${QSVT_TOOLS_TEST_BINARY_DIR}"
		OUTPUT_PREFIX "${prefix}"
		OUTPUT_SUFFIX .xml
	)
endfunction()

qsvt_discover_executor_tests(
	"[quest_executor_differential]" "unittests.quest_executor.differential."
)
qsvt_discover_executor_tests(
	"[gate_conformance]" "unittests.quest_executor.gate_conformance."
)
qsvt_discover_executor_tests(
	"[quest_executor_api]" "unittests.quest_executor.api."
)
qsvt_discover_executor_tests(
	"[quest_executor_execution]" "unittests.quest_executor.execution."
)
qsvt_discover_executor_tests(
	"[fault_injection]" "unittests.quest_executor.fault_injection."
)
qsvt_discover_executor_tests(
	"[quest_executor_prepared_storage]"
	"unittests.quest_executor.validation.prepared_storage."
)
qsvt_discover_executor_tests(
	"[quest_executor_stats]" "unittests.quest_executor.stats."
)
qsvt_discover_executor_tests(
	"[lowering]" "unittests.quest_executor.lowering."
)
qsvt_discover_executor_tests(
	"[quest_executor_validation]" "unittests.quest_executor.validation."
)
qsvt_discover_executor_tests(
	"[quest_executor_numerical]" "unittests.quest_executor.numerical."
)
qsvt_discover_executor_tests(
	"[resources]" "unittests.quest_executor.resources."
)
qsvt_discover_executor_tests(
	"[cache]" "unittests.quest_executor.cache."
)
qsvt_discover_executor_tests(
	"[scratch]" "unittests.quest_executor.scratch."
)

add_executable(
	quest_executor_public_header_test
	quest_executor_public_header_test.cpp
)
target_link_libraries(
	quest_executor_public_header_test
	PRIVATE
		quest_qsvt::quest_executor
		quest_qsvt::quest_qsvt_warnings
		quest_qsvt::quest_qsvt_options
)
qsvt_test_pin_runtime_output(quest_executor_public_header_test)
add_test(
	NAME unittests.quest_executor.public_header.compile_link
	COMMAND quest_executor_public_header_test
)

add_executable(
	quest_executor_inactive_environment_test
	quest_executor_inactive_environment_test.cpp
)
target_link_libraries(
	quest_executor_inactive_environment_test
	PRIVATE
		quest_qsvt::quest_executor
		quest_qsvt::quest_qsvt_warnings
		quest_qsvt::quest_qsvt_options
)
qsvt_test_pin_runtime_output(quest_executor_inactive_environment_test)
add_test(
	NAME unittests.quest_executor.api.inactive_environment
	COMMAND quest_executor_inactive_environment_test
)

add_test(
	NAME cmake.quest_unitary_flag_audit
	COMMAND "${CMAKE_COMMAND}"
		-D "PROJECT_SOURCE_DIR=${CMAKE_SOURCE_DIR}"
		-D "Python3_EXECUTABLE=${Python3_EXECUTABLE}"
		-P "${CMAKE_SOURCE_DIR}/cmake/CheckQuESTUnitaryFlagWrites.cmake"
)
add_test(
	NAME cmake.quest_unitary_flag_audit_fixtures
	COMMAND "${CMAKE_COMMAND}"
		-D "PROJECT_SOURCE_DIR=${CMAKE_SOURCE_DIR}"
		-D "BINARY_DIR=${QSVT_TOOLS_TEST_BINARY_DIR}/unitary-flag-audit-fixtures"
		-D "Python3_EXECUTABLE=${Python3_EXECUTABLE}"
		-P "${CMAKE_SOURCE_DIR}/cmake/TestQuESTUnitaryFlagWriteAudit.cmake"
)

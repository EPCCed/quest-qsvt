find_package(Threads REQUIRED)

get_target_property(
	qsvt_tools_private_noninstallable
	qsvt_tools
	QUEST_QSVT_PRIVATE_NONINSTALLABLE
)
if(NOT qsvt_tools_private_noninstallable)
	message(FATAL_ERROR
		"the legacy qsvt_tools compatibility facade must not be auto-exported")
endif()

get_target_property(
	qsvt_transform_public_headers
	qsvt_transforms
	HEADER_SET_qsvt_headers
)
foreach(
	required_header
	IN ITEMS
		"${CMAKE_SOURCE_DIR}/src/qsvt_tools/include/base.hpp"
		"${CMAKE_SOURCE_DIR}/src/qsvt_tools/include/circuit_utils.hpp"
		"${CMAKE_SOURCE_DIR}/src/qsvt_tools/include/encoding/block_encoding.hpp"
		"${CMAKE_SOURCE_DIR}/src/qsvt_tools/include/encoding/hermitianization.hpp"
		"${CMAKE_SOURCE_DIR}/src/qsvt_tools/include/pauli_decomposer.hpp"
)
	if(NOT required_header IN_LIST qsvt_transform_public_headers)
		message(FATAL_ERROR
			"qsvt_transforms is missing neutral public header ${required_header}")
	endif()
endforeach()

get_target_property(hadamard_ir_family qsvt_hadamard QSVT_CIRCUIT_IR_FAMILY)
if(NOT hadamard_ir_family STREQUAL "typed")
	message(FATAL_ERROR "qsvt_hadamard must expose the typed circuit family")
endif()
get_target_property(hadamard_public_links qsvt_hadamard INTERFACE_LINK_LIBRARIES)
if(NOT qsvt_transforms IN_LIST hadamard_public_links OR
	NOT qsvt_quest_executor IN_LIST hadamard_public_links)
	message(FATAL_ERROR
		"qsvt_hadamard must publicly link transforms and the QuEST executor")
endif()
foreach(forbidden_link IN ITEMS qsvt_legacy_tools qsvt_tools)
	if(forbidden_link IN_LIST hadamard_public_links)
		message(FATAL_ERROR
			"qsvt_hadamard must not expose legacy target ${forbidden_link}")
	endif()
endforeach()

get_target_property(
	quest43_fixture_includes
	QuEST::QuEST
	INTERFACE_INCLUDE_DIRECTORIES
)
# The negative configure fixtures deliberately shadow only the selected
# package's quest.h; production consumers still use QuEST::QuEST normally.
set(quest43_fixture_include "")
foreach(candidate IN LISTS quest43_fixture_includes)
	if(candidate MATCHES "^\\$<BUILD_INTERFACE:(.*)>$")
		set(candidate "${CMAKE_MATCH_1}")
	elseif(candidate MATCHES "^\\$<")
		continue()
	endif()
	if(IS_ABSOLUTE "${candidate}" AND EXISTS "${candidate}/quest.h")
		set(quest43_fixture_include "${candidate}")
		break()
	endif()
endforeach()
if(NOT quest43_fixture_include)
	message(FATAL_ERROR
		"QuEST::QuEST does not expose a direct include directory containing quest.h")
endif()
set(quest43_fixture_root
	"${CMAKE_CURRENT_BINARY_DIR}/quest43-api-compatibility-fixture"
)
set(quest43_fixture_source "${quest43_fixture_root}/source")
file(MAKE_DIRECTORY
	"${quest43_fixture_source}"
	"${quest43_fixture_source}/wrong-signature"
	"${quest43_fixture_source}/missing-symbol"
	"${quest43_fixture_source}/missing-pauli-symbol"
)
file(WRITE "${quest43_fixture_source}/wrong-signature/quest.h"
"#define syncDiagMatr quest_qsvt_hidden_syncDiagMatr\n"
"#include \"${quest43_fixture_include}/quest.h\"\n"
"#undef syncDiagMatr\n"
"int syncDiagMatr(DiagMatr);\n"
)
file(WRITE "${quest43_fixture_source}/missing-symbol/quest.h"
"#define syncDiagMatr quest_qsvt_hidden_syncDiagMatr\n"
"#include \"${quest43_fixture_include}/quest.h\"\n"
"#undef syncDiagMatr\n"
"void syncDiagMatr(DiagMatr);\n"
)
file(WRITE "${quest43_fixture_source}/missing-pauli-symbol/quest.h"
"#define getPauliStr quest_qsvt_missing_getPauliStr\n"
"#include \"${quest43_fixture_include}/quest.h\"\n"
)
file(WRITE "${quest43_fixture_source}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.28)
project(quest43_api_compatibility_fixture LANGUAGES CXX)

find_package(QuEST CONFIG REQUIRED)
include("@QUEST43_CHECK_MODULE@")

if(PROBE_MODE STREQUAL "success")
	set(probe_target QuEST::QuEST)
elseif(PROBE_MODE STREQUAL "wrong-signature"
		OR PROBE_MODE STREQUAL "missing-symbol"
		OR PROBE_MODE STREQUAL "missing-pauli-symbol")
	add_library(quest43_fixture_target INTERFACE IMPORTED)
	set_target_properties(quest43_fixture_target PROPERTIES
		INTERFACE_INCLUDE_DIRECTORIES
			"${CMAKE_CURRENT_SOURCE_DIR}/${PROBE_MODE}"
		INTERFACE_LINK_LIBRARIES QuEST::QuEST
	)
	set(probe_target quest43_fixture_target)
else()
	message(FATAL_ERROR "unknown PROBE_MODE: ${PROBE_MODE}")
endif()

quest_qsvt_check_quest43_api(${probe_target})
]=])
file(READ "${quest43_fixture_source}/CMakeLists.txt" quest43_fixture_project)
string(REPLACE
	"@QUEST43_CHECK_MODULE@"
	"${CMAKE_SOURCE_DIR}/cmake/CheckQuEST43Api.cmake"
	quest43_fixture_project
	"${quest43_fixture_project}"
)
file(WRITE
	"${quest43_fixture_source}/CMakeLists.txt"
	"${quest43_fixture_project}"
)
file(WRITE "${quest43_fixture_root}/run.cmake" [=[
if(FORWARDING_PROBE)
	set(OSX_ARCHITECTURES "arm64;x86_64")
endif()
file(REMOVE_RECURSE "${BINARY_DIR}")
set(configure_command
	"${CMAKE_COMMAND}"
	-S "${SOURCE_DIR}"
	-B "${BINARY_DIR}"
	-G "${GENERATOR}"
)
if(GENERATOR_PLATFORM)
	list(APPEND configure_command -A "${GENERATOR_PLATFORM}")
endif()
if(GENERATOR_TOOLSET)
	list(APPEND configure_command -T "${GENERATOR_TOOLSET}")
endif()
set(forwarded_cache_variables
	CXX_COMPILER CMAKE_CXX_COMPILER
	CXX_COMPILER_TARGET CMAKE_CXX_COMPILER_TARGET
	CXX_COMPILER_EXTERNAL_TOOLCHAIN CMAKE_CXX_COMPILER_EXTERNAL_TOOLCHAIN
	TOOLCHAIN_FILE CMAKE_TOOLCHAIN_FILE
	SYSROOT CMAKE_SYSROOT
	SYSTEM_NAME CMAKE_SYSTEM_NAME
	SYSTEM_PROCESSOR CMAKE_SYSTEM_PROCESSOR
	MAKE_PROGRAM CMAKE_MAKE_PROGRAM
	TRY_COMPILE_CONFIGURATION CMAKE_TRY_COMPILE_CONFIGURATION
	OSX_ARCHITECTURES CMAKE_OSX_ARCHITECTURES
	OSX_SYSROOT CMAKE_OSX_SYSROOT
	OSX_DEPLOYMENT_TARGET CMAKE_OSX_DEPLOYMENT_TARGET
)
while(forwarded_cache_variables)
	list(POP_FRONT forwarded_cache_variables variable cache_variable)
	if(DEFINED ${variable} AND NOT "${${variable}}" STREQUAL "")
		string(REPLACE ";" "\\;" forwarded_value "${${variable}}")
		list(APPEND configure_command "-D${cache_variable}=${forwarded_value}")
	endif()
endwhile()
if(FORWARDING_PROBE)
	set(forwarded_list_found FALSE)
	foreach(argument IN LISTS configure_command)
		if(argument STREQUAL "-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64")
			set(forwarded_list_found TRUE)
		endif()
	endforeach()
	if(NOT forwarded_list_found)
		message(FATAL_ERROR
			"list-valued cache forwarding split the universal architecture argument: "
			"${configure_command}")
	endif()
	return()
endif()
if(OPTIMIZED)
	list(APPEND configure_command
		"-DCMAKE_BUILD_TYPE=Release"
		"-DCMAKE_TRY_COMPILE_CONFIGURATION=Release")
elseif(BUILD_TYPE)
	list(APPEND configure_command "-DCMAKE_BUILD_TYPE=${BUILD_TYPE}")
endif()
list(APPEND configure_command
	"-DQuEST_DIR=${QUEST_DIR}"
	"-DPROBE_MODE=${PROBE_MODE}"
)
execute_process(
	COMMAND ${configure_command}
	RESULT_VARIABLE result
	OUTPUT_VARIABLE standard_output
	ERROR_VARIABLE standard_error
)
set(output "${standard_output}\n${standard_error}")
if(EXPECT_SUCCESS)
	if(NOT result EQUAL 0)
		message(FATAL_ERROR
			"expected compatibility fixture to configure successfully:\n${output}")
	endif()
else()
	if(result EQUAL 0)
		message(FATAL_ERROR
			"expected compatibility fixture to reject ${PROBE_MODE}")
	endif()
	if(NOT output MATCHES "${EXPECTED_DIAGNOSTIC}")
		message(FATAL_ERROR
			"compatibility fixture failed without the expected diagnostic "
			"'${EXPECTED_DIAGNOSTIC}':\n${output}")
	endif()
	if(NOT output MATCHES "${EXPECTED_DETAIL}")
		message(FATAL_ERROR
			"compatibility fixture failed without compiler/linker evidence "
			"'${EXPECTED_DETAIL}':\n${output}")
	endif()
endif()
]=])

function(add_quest43_compatibility_test
	name mode expect_success diagnostic detail optimized)
	add_test(
		NAME "cmake.quest43_api.${name}"
		COMMAND "${CMAKE_COMMAND}"
			-D "SOURCE_DIR=${quest43_fixture_source}"
			-D "BINARY_DIR=${quest43_fixture_root}/build-${mode}"
			-D "GENERATOR=${CMAKE_GENERATOR}"
			-D "GENERATOR_PLATFORM=${CMAKE_GENERATOR_PLATFORM}"
			-D "GENERATOR_TOOLSET=${CMAKE_GENERATOR_TOOLSET}"
			-D "CXX_COMPILER=${CMAKE_CXX_COMPILER}"
			-D "CXX_COMPILER_TARGET=${CMAKE_CXX_COMPILER_TARGET}"
			-D "CXX_COMPILER_EXTERNAL_TOOLCHAIN=${CMAKE_CXX_COMPILER_EXTERNAL_TOOLCHAIN}"
			-D "TOOLCHAIN_FILE=${CMAKE_TOOLCHAIN_FILE}"
			-D "SYSROOT=${CMAKE_SYSROOT}"
			-D "SYSTEM_NAME=${CMAKE_SYSTEM_NAME}"
			-D "SYSTEM_PROCESSOR=${CMAKE_SYSTEM_PROCESSOR}"
			-D "MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
			-D "TRY_COMPILE_CONFIGURATION=${CMAKE_TRY_COMPILE_CONFIGURATION}"
			-D "OSX_ARCHITECTURES=${CMAKE_OSX_ARCHITECTURES}"
			-D "OSX_SYSROOT=${CMAKE_OSX_SYSROOT}"
			-D "OSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET}"
			-D "BUILD_TYPE=${CMAKE_BUILD_TYPE}"
			-D "QUEST_DIR=${QuEST_DIR}"
			-D "PROBE_MODE=${mode}"
			-D "EXPECT_SUCCESS=${expect_success}"
			-D "EXPECTED_DIAGNOSTIC=${diagnostic}"
			-D "EXPECTED_DETAIL=${detail}"
			-D "OPTIMIZED=${optimized}"
			-P "${quest43_fixture_root}/run.cmake"
	)
endfunction()

add_test(
	NAME cmake.quest43_api.list_forwarding
	COMMAND "${CMAKE_COMMAND}"
		-D "FORWARDING_PROBE=TRUE"
		-D "SOURCE_DIR=${quest43_fixture_source}"
		-D "BINARY_DIR=${quest43_fixture_root}/build-list-forwarding"
		-D "GENERATOR=${CMAKE_GENERATOR}"
		-P "${quest43_fixture_root}/run.cmake"
)

add_quest43_compatibility_test(
	success
	success
	TRUE
	"QuEST 4.3 API compatibility probe compiled and linked"
	"unused"
	FALSE
)
add_quest43_compatibility_test(
	wrong_signature
	wrong-signature
	FALSE
	"QuEST 4.3 API matrix lifecycle probe failed to compile and link"
	"static_cast|not allowed|cannot convert|invalid conversion"
	FALSE
)
add_quest43_compatibility_test(
	missing_symbol
	missing-symbol
	FALSE
	"QuEST 4.3 API matrix lifecycle probe failed to compile and link"
	"Undefined symbols|undefined reference|undefined symbol:|unresolved external"
	FALSE
)
add_quest43_compatibility_test(
	missing_pauli_symbol_optimized
	missing-pauli-symbol
	FALSE
	"QuEST 4.3 API Pauli constructor probe failed to compile and link"
	"Undefined symbols|undefined reference|undefined symbol:|unresolved external"
	TRUE
)

add_executable(unit_tests_circuit_core)
target_sources(
	unit_tests_circuit_core
	PRIVATE circuit_values_tests.cpp
				circuit_payload_tests.cpp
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
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					Threads::Threads
					quest_qsvt::circuit_core
)
target_include_directories(
	unit_tests_circuit_core
	PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../../src/qsvt_tools/src/circuit
)

add_public_header_checks(
	TARGET
	qsvt_circuit_core
	FILE_SET
	qsvt_headers
	CHECK_TARGET
	public_header_checks
)
add_public_header_checks(
	TARGET
	qsvt_analysis
	FILE_SET
	qsvt_headers
	CHECK_TARGET
	public_header_checks
)
add_public_header_checks(
	TARGET
	qsvt_quest_diagnostics
	FILE_SET
	qsvt_headers
	CHECK_TARGET
	public_header_checks
)
add_public_header_checks(
	TARGET
	qsvt_hadamard
	FILE_SET
	qsvt_headers
	CHECK_TARGET
	public_header_checks
)

catch_discover_tests(
	unit_tests_circuit_core
	TEST_PREFIX
	"unittests.circuit_core."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.circuit_core."
	OUTPUT_SUFFIX
	.xml
)

add_executable(
	circuit_numeric_environment_trap_test
	circuit_numeric_environment_trap_test.cpp
)
target_include_directories(
	circuit_numeric_environment_trap_test
	PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../../src/qsvt_tools/src/circuit
)
target_link_libraries(
	circuit_numeric_environment_trap_test
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					quest_qsvt::circuit_core
)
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
target_include_directories(
	circuit_numeric_environment_x86_rounding_test
	PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../../src/qsvt_tools/src/circuit
)
target_link_libraries(
	circuit_numeric_environment_x86_rounding_test
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					quest_qsvt::circuit_core
)
add_test(
	NAME unittests.circuit_core.numeric_environment.x86_split_rounding
	COMMAND circuit_numeric_environment_x86_rounding_test
)
set_tests_properties(
	unittests.circuit_core.numeric_environment.x86_split_rounding
	PROPERTIES SKIP_RETURN_CODE 77
)

add_executable(unit_tests_quest_executor)

add_executable(
	quest_executor_legacy_oracle
	quest_executor_differential_tests.cpp
)
target_compile_definitions(
	quest_executor_legacy_oracle
	PRIVATE QSVT_TEST_LEGACY_ORACLE=1
)
target_link_libraries(
	quest_executor_legacy_oracle
	PRIVATE quest_qsvt::quest_qsvt_warnings
				quest_qsvt::quest_qsvt_options
				quest_qsvt::qsvt_tools
)
set(
	quest_executor_legacy_reference
	"${CMAKE_CURRENT_BINARY_DIR}/quest_executor_legacy_reference_$<CONFIG>.bin"
)
add_custom_command(
	OUTPUT "${quest_executor_legacy_reference}"
	COMMAND
		quest_executor_legacy_oracle
		"${quest_executor_legacy_reference}"
	DEPENDS
		quest_executor_legacy_oracle
		"${CMAKE_CURRENT_LIST_DIR}/../../src/qsvt_tools/include/gates/registry.hpp"
		"${CMAKE_CURRENT_LIST_DIR}/quest_executor_differential_tests.cpp"
		"${CMAKE_CURRENT_LIST_DIR}/support/dense_circuit_reference.hpp"
		"${CMAKE_CURRENT_LIST_DIR}/support/gate_samples.hpp"
	COMMENT "Generating process-isolated legacy executor references"
	VERBATIM
)
add_custom_target(
	quest_executor_legacy_reference_data
	DEPENDS "${quest_executor_legacy_reference}"
)

target_sources(
	unit_tests_quest_executor
	PRIVATE quest_executor_lowering_tests.cpp
				quest_executor_validation_tests.cpp
				quest_executor_numerical_tests.cpp
				quest_executor_all_gate_tests.cpp
				quest_executor_differential_tests.cpp
				quest_executor_api_tests.cpp
				quest_executor_application_tests.cpp
				quest_executor_execution_tests.cpp
				quest_executor_injected_tests.cpp
				quest_executor_prepared_storage_tests.cpp
				quest_executor_stats_tests.cpp
				quest_executor_cache_tests.cpp
				quest_executor_scratch_tests.cpp
				quest_executor_resource_tests.cpp
)
add_dependencies(
	unit_tests_quest_executor
	quest_executor_legacy_reference_data
)
target_compile_definitions(
	unit_tests_quest_executor
	PRIVATE
		"QSVT_TEST_LEGACY_REFERENCE_PATH=\"${quest_executor_legacy_reference}\""
)
target_include_directories(
	unit_tests_quest_executor
	PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../../src/qsvt_tools/src
)
target_link_libraries(
	unit_tests_quest_executor
	PRIVATE quest_qsvt::quest_qsvt_warnings
				quest_qsvt::quest_qsvt_options
				quest_test_runner
				qsvt_quest_executor
)
catch_discover_tests(
	unit_tests_quest_executor
	TEST_SPEC
	"[quest_executor_differential]"
	TEST_PREFIX
	"unittests.quest_executor.differential."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.quest_executor.differential."
	OUTPUT_SUFFIX
	.xml
)
catch_discover_tests(
	unit_tests_quest_executor
	TEST_SPEC
	"[quest_executor_all_gates]"
	TEST_PREFIX
	"unittests.quest_executor.execution.all_gates."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.quest_executor.execution.all_gates."
	OUTPUT_SUFFIX
	.xml
)
catch_discover_tests(
	unit_tests_quest_executor
	TEST_SPEC
	"[quest_executor_api]"
	TEST_PREFIX
	"unittests.quest_executor.api."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.quest_executor.api."
	OUTPUT_SUFFIX
	.xml
)
catch_discover_tests(
	unit_tests_quest_executor
	TEST_SPEC
	"[quest_executor_execution]"
	TEST_PREFIX
	"unittests.quest_executor.execution."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.quest_executor.execution."
	OUTPUT_SUFFIX
	.xml
)
catch_discover_tests(
	unit_tests_quest_executor
	TEST_SPEC
	"[quest_executor_injected]"
	TEST_PREFIX
	"unittests.quest_executor.execution.injected."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.quest_executor.execution.injected."
	OUTPUT_SUFFIX
	.xml
)
catch_discover_tests(
	unit_tests_quest_executor
	TEST_SPEC
	"[quest_executor_prepared_storage]"
	TEST_PREFIX
	"unittests.quest_executor.validation.prepared_storage."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.quest_executor.validation.prepared_storage."
	OUTPUT_SUFFIX
	.xml
)
catch_discover_tests(
	unit_tests_quest_executor
	TEST_SPEC
	"[quest_executor_stats]"
	TEST_PREFIX
	"unittests.quest_executor.stats."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.quest_executor.stats."
	OUTPUT_SUFFIX
	.xml
)
catch_discover_tests(
	unit_tests_quest_executor
	TEST_SPEC
	"[lowering]"
	TEST_PREFIX
	"unittests.quest_executor.lowering."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.quest_executor.lowering."
	OUTPUT_SUFFIX
	.xml
)
catch_discover_tests(
	unit_tests_quest_executor
	TEST_SPEC
	"[quest_executor_validation]"
	TEST_PREFIX
	"unittests.quest_executor.validation."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.quest_executor.validation."
	OUTPUT_SUFFIX
	.xml
)
catch_discover_tests(
	unit_tests_quest_executor
	TEST_SPEC
	"[quest_executor_numerical]"
	TEST_PREFIX
	"unittests.quest_executor.numerical."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.quest_executor.numerical."
	OUTPUT_SUFFIX
	.xml
)
catch_discover_tests(
	unit_tests_quest_executor
	TEST_SPEC
	"[resources]"
	TEST_PREFIX
	"unittests.quest_executor.resources."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.quest_executor.resources."
	OUTPUT_SUFFIX
	.xml
)
catch_discover_tests(
	unit_tests_quest_executor
	TEST_SPEC
	"[cache]"
	TEST_PREFIX
	"unittests.quest_executor.cache."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.quest_executor.cache."
	OUTPUT_SUFFIX
	.xml
)
catch_discover_tests(
	unit_tests_quest_executor
	TEST_SPEC
	"[scratch]"
	TEST_PREFIX
	"unittests.quest_executor.scratch."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.quest_executor.scratch."
	OUTPUT_SUFFIX
	.xml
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
		-D "BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}/unitary-flag-audit-fixtures"
		-D "Python3_EXECUTABLE=${Python3_EXECUTABLE}"
		-P "${CMAKE_SOURCE_DIR}/cmake/TestQuESTUnitaryFlagWriteAudit.cmake"
)

# ######################################################################################################################

add_executable(unit_tests_matrix_sqrt)
target_sources(unit_tests_matrix_sqrt PRIVATE unit_tests_matrix_sqrt.cpp)
target_link_libraries(
	unit_tests_matrix_sqrt
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					quest_qsvt::quest_test_support
					range-v3::range-v3
					Eigen3::Eigen
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					quest_qsvt::qsvt_tools
					quest_qsvt::qsvt_config
					quest_qsvt::utilities
)

# automatically discover tests that are defined in catch based test files you can modify the unittests. Set TEST_PREFIX
# to whatever you want, or use different for different binaries
catch_discover_tests(
	unit_tests_matrix_sqrt
	TEST_PREFIX
	"unittests.matrix_sqrt."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.matrix_sqrt."
	OUTPUT_SUFFIX
	.xml
)

# ######################################################################################################################

add_executable(unit_tests_encoding)
target_sources(unit_tests_encoding PRIVATE unit_tests_encoding.cpp)
target_link_libraries(
	unit_tests_encoding
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					range-v3::range-v3
					Eigen3::Eigen
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					quest_qsvt::qsvt_tools
					quest_qsvt::utilities
					quest_qsvt::qsvt_config
					QuEST::QuEST
)

# automatically discover tests that are defined in catch based test files you can modify the unittests. Set TEST_PREFIX
# to whatever you want, or use different for different binaries
catch_discover_tests(
	unit_tests_encoding
	TEST_PREFIX
	"unittests."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_typed_encoding)
target_sources(unit_tests_typed_encoding PRIVATE typed_encoding_tests.cpp)
target_link_libraries(
	unit_tests_typed_encoding
	PRIVATE quest_qsvt::quest_qsvt_warnings
				quest_qsvt::quest_qsvt_options
				Catch2::Catch2WithMain
				quest_qsvt::transforms
)
catch_discover_tests(
	unit_tests_typed_encoding
	TEST_PREFIX
	"unittests.typed."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.typed."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_qsvt_transforms)

add_executable(
	gqsvt_hermitianized_legacy_oracle
	gqsvt_hermitianized_legacy_oracle.cpp
)
target_link_libraries(
	gqsvt_hermitianized_legacy_oracle
	PRIVATE quest_qsvt::quest_qsvt_warnings
			quest_qsvt::quest_qsvt_options
			quest_qsvt::qsvt_tools
)
set(
	gqsvt_hermitianized_legacy_reference
	"${CMAKE_CURRENT_BINARY_DIR}/gqsvt_hermitianized_legacy_reference_$<CONFIG>.bin"
)
add_custom_command(
	OUTPUT "${gqsvt_hermitianized_legacy_reference}"
	COMMAND
		gqsvt_hermitianized_legacy_oracle
		"${gqsvt_hermitianized_legacy_reference}"
	DEPENDS
		gqsvt_hermitianized_legacy_oracle
		"${CMAKE_CURRENT_LIST_DIR}/gqsvt_hermitianized_legacy_oracle.cpp"
	COMMENT "Generating process-isolated legacy Hermitianized-GQSVT reference"
	VERBATIM
)
add_custom_target(
	gqsvt_hermitianized_legacy_reference_data
	DEPENDS "${gqsvt_hermitianized_legacy_reference}"
)

add_executable(
	gqsvt_direct_legacy_oracle
	gqsvt_direct_legacy_oracle.cpp
)
target_link_libraries(
	gqsvt_direct_legacy_oracle
	PRIVATE quest_qsvt::quest_qsvt_warnings
				quest_qsvt::quest_qsvt_options
				quest_qsvt::qsvt_tools
)
set(
	gqsvt_direct_legacy_reference
	"${CMAKE_CURRENT_BINARY_DIR}/gqsvt_direct_legacy_reference_$<CONFIG>.bin"
)
add_custom_command(
	OUTPUT "${gqsvt_direct_legacy_reference}"
	COMMAND
		gqsvt_direct_legacy_oracle
		"${gqsvt_direct_legacy_reference}"
	DEPENDS
		gqsvt_direct_legacy_oracle
		"${CMAKE_CURRENT_LIST_DIR}/gqsvt_direct_legacy_oracle.cpp"
	COMMENT "Generating process-isolated legacy direct-GQSVT reference"
	VERBATIM
)
add_custom_target(
	gqsvt_direct_legacy_reference_data
	DEPENDS "${gqsvt_direct_legacy_reference}"
)

target_sources(
	unit_tests_qsvt_transforms
	PRIVATE typed_standard_qsvt_tests.cpp
			error_analysis_tests.cpp
			typed_standard_qsvt_execution_tests.cpp
			typed_gqsvt_direct_tests.cpp
			typed_gqsvt_direct_execution_tests.cpp
			typed_gqsvt_hermitianized_tests.cpp
			typed_gqsvt_hermitianized_execution_tests.cpp
			typed_gqsvt_multiplication_tests.cpp
			typed_gqsvt_multiplication_execution_tests.cpp
			typed_transform_execution_tests.cpp
)
add_dependencies(
	unit_tests_qsvt_transforms
	gqsvt_direct_legacy_reference_data
	gqsvt_hermitianized_legacy_reference_data
)
target_include_directories(
	unit_tests_qsvt_transforms
	PRIVATE "${CMAKE_SOURCE_DIR}/src/qsvt_tools/src"
)
target_compile_definitions(
	unit_tests_qsvt_transforms
	PRIVATE
		QSVT_TEST_GQSVT_LEGACY_REFERENCE_PATH="${gqsvt_direct_legacy_reference}"
		QSVT_TEST_GQSVT_HERMITIANIZED_LEGACY_REFERENCE_PATH="${gqsvt_hermitianized_legacy_reference}"
)
target_link_libraries(
	unit_tests_qsvt_transforms
	PRIVATE quest_qsvt::quest_qsvt_warnings
				quest_qsvt::quest_qsvt_options
				quest_test_runner
				quest_qsvt::quest_test_support
				qsvt_quest_diagnostics
				glaze::glaze
				spdlog::spdlog_header_only
)

# Deliberately does not link quest_test_runner: invalid diagnostic requests must
# be rejected from typed layouts before native preparation needs a QuEST env.
add_executable(
	diagnostics_prevalidation_no_env
	diagnostics_prevalidation_no_env.cpp
)
target_link_libraries(
	diagnostics_prevalidation_no_env
	PRIVATE quest_qsvt::quest_qsvt_warnings
			quest_qsvt::quest_qsvt_options
			qsvt_quest_diagnostics
)
add_test(
	NAME unittests.qsvt_transforms.diagnostics_prevalidation_no_env
	COMMAND diagnostics_prevalidation_no_env
)
catch_discover_tests(
	unit_tests_qsvt_transforms
	TEST_PREFIX
	"unittests.qsvt_transforms."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.qsvt_transforms."
	OUTPUT_SUFFIX
	.xml
)

foreach(fixture_mode plain conditional direct object compatible)
	add_test(
		NAME "cmake.circuit_ir_isolation.${fixture_mode}"
		COMMAND "${CMAKE_COMMAND}"
			-D "SOURCE_DIR=${CMAKE_CURRENT_LIST_DIR}/circuit_ir_isolation_fixture"
			-D "BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}/circuit-ir-isolation-${fixture_mode}"
			-D "QUEST_QSVT_SOURCE_DIR=${CMAKE_SOURCE_DIR}"
			-D "FIXTURE_MODE=${fixture_mode}"
			-P "${CMAKE_CURRENT_LIST_DIR}/circuit_ir_isolation_fixture/run.cmake"
	)
endforeach()

foreach(family_mode no_family both_families)
	set(target_name "circuit_ir_leaf_${family_mode}")
	add_library(
		${target_name}
		OBJECT EXCLUDE_FROM_ALL
		circuit_ir_leaf_header_probe.cpp
	)
	target_compile_features(${target_name} PRIVATE cxx_std_23)
	target_include_directories(
		${target_name}
		PRIVATE "${CMAKE_SOURCE_DIR}/src/qsvt_tools/include"
	)
	target_link_libraries(${target_name} PRIVATE fmt::fmt-header-only)
	if(family_mode STREQUAL "both_families")
		target_compile_definitions(
			${target_name}
			PRIVATE
				QSVT_CIRCUIT_IR_FAMILY_LEGACY=1
				QSVT_CIRCUIT_IR_FAMILY_TYPED=1
		)
	endif()
endforeach()

function(add_circuit_ir_leaf_negative_test name target diagnostic)
	add_test(
		NAME "cmake.circuit_ir_leaf_header.${name}"
		COMMAND "${CMAKE_COMMAND}"
			-D "BINARY_DIR=${CMAKE_BINARY_DIR}"
			-D "CONFIG=$<CONFIG>"
			-D "TARGET=${target}"
			-D "EXPECTED_DIAGNOSTIC=${diagnostic}"
			-P "${CMAKE_CURRENT_LIST_DIR}/circuit_ir_leaf_header_fixture/run.cmake"
	)
endfunction()

add_circuit_ir_leaf_negative_test(
	no_family
	circuit_ir_leaf_no_family
	"quest-qsvt circuit IR family admission violation: consume circuit headers through qsvt_legacy_tools or qsvt_transforms/circuit_core"
)
add_circuit_ir_leaf_negative_test(
	both_families
	circuit_ir_leaf_both_families
	"quest-qsvt circuit IR family isolation violation: legacy and typed circuit models cannot occur in one linked image"
)

set(removed_hadamard_apis
	run_overlap_test
	hadamard_unitary
	hadamard_circuit
)
set(removed_hadamard_api_index 0)
foreach(removed_api IN LISTS removed_hadamard_apis)
	math(EXPR removed_hadamard_api_index "${removed_hadamard_api_index} + 1")
	set(target_name "hadamard_removed_api_${removed_api}")
	add_library(
		${target_name}
		OBJECT EXCLUDE_FROM_ALL
		hadamard_removed_api_probe.cpp
	)
	target_compile_definitions(
		${target_name}
		PRIVATE QSVT_REMOVED_HADAMARD_API=${removed_hadamard_api_index}
	)
	if(EXISTS "${CMAKE_SOURCE_DIR}/src/qsvt_tools/legacy/include/hadamard.hpp")
		target_link_libraries(${target_name} PRIVATE qsvt_legacy_tools)
	else()
		target_link_libraries(${target_name} PRIVATE qsvt_hadamard)
	endif()
	add_test(
		NAME "cmake.hadamard_removed_api.${removed_api}"
		COMMAND "${CMAKE_COMMAND}"
			-D "BINARY_DIR=${CMAKE_BINARY_DIR}"
			-D "CONFIG=$<CONFIG>"
			-D "TARGET=${target_name}"
			-D "EXPECTED_DIAGNOSTIC=${removed_api}"
			-P "${CMAKE_CURRENT_LIST_DIR}/hadamard_removed_api_fixture/run.cmake"
	)
endforeach()

# ######################################################################################################################

add_executable(unit_tests_qsvt)
target_sources(
	unit_tests_qsvt
	PRIVATE qsvt_gqsvt_tests.cpp
					legacy_transform_contract_tests.cpp
					qsvt_inverse_tests.cpp
					qsvt_route_tests.cpp
					qsvt_standard_tests.cpp
)
target_link_libraries(
		unit_tests_qsvt
		PRIVATE quest_qsvt::quest_qsvt_warnings
		        quest_qsvt::quest_qsvt_options
		        quest_test_runner
		        quest_qsvt::quest_test_support
		        Eigen3::Eigen
		        range-v3::range-v3
		        fmt::fmt-header-only
		        glaze::glaze
		        spdlog::spdlog_header_only
	        quest_qsvt::qsvt_tools
		        quest_qsvt::qsp_tools
		        json_reader
		        quest_qsvt::utilities
		        quest_qsvt::qsvt_config
		        QuEST::QuEST)

# automatically discover tests that are defined in catch based test files you can modify the unittests. Set TEST_PREFIX
# to whatever you want, or use different for different binaries
catch_discover_tests(
	unit_tests_qsvt
	TEST_PREFIX
	"unittests."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_pauli)
target_sources(unit_tests_pauli PRIVATE unit_tests_pauli.cpp)
target_link_libraries(
	unit_tests_pauli
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					quest_qsvt::quest_test_support
					Eigen3::Eigen
					range-v3::range-v3
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					quest_qsvt::qsvt_tools
					quest_qsvt::utilities
					quest_qsvt::qsvt_config
					QuEST::QuEST
)

# automatically discover tests that are defined in catch based test files you can modify the unittests. Set TEST_PREFIX
# to whatever you want, or use different for different binaries
catch_discover_tests(
	unit_tests_pauli
	TEST_PREFIX
	"unittests."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_compat)
target_sources(unit_tests_compat PRIVATE unit_tests_standard_qsvt.cpp)
target_link_libraries(
	unit_tests_compat
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					quest_test_runner
					quest_qsvt::quest_test_support
					Eigen3::Eigen
					range-v3::range-v3
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					quest_qsvt::qsvt_tools
					quest_qsvt::utilities
					quest_qsvt::qsvt_config
					QuEST::QuEST
)

# automatically discover tests that are defined in catch based test files you can modify the unittests. Set TEST_PREFIX
# to whatever you want, or use different for different binaries
catch_discover_tests(
	unit_tests_compat
	TEST_PREFIX
	"unittests."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_gates)
target_sources(
	unit_tests_gates
	PRIVATE unit_tests_gates.cpp
					circuit_ir_tests.cpp
					legacy_circuit_contract_tests.cpp
					legacy_memory_contract_tests.cpp
)
target_link_libraries(
	unit_tests_gates
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					quest_test_runner
					quest_qsvt::quest_test_support
					Eigen3::Eigen
					range-v3::range-v3
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					quest_qsvt::qsvt_tools
					quest_qsvt::utilities
					quest_qsvt::qsvt_config
					QuEST::QuEST
)

catch_discover_tests(
	unit_tests_gates
	TEST_PREFIX
	"unittests.gates."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.gates."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_hadamard)
target_sources(unit_tests_hadamard PRIVATE unit_tests_hadamard.cpp)
target_include_directories(
	unit_tests_hadamard
	PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../../src/qsvt_tools/src
)
target_link_libraries(
	unit_tests_hadamard
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					quest_test_runner
					quest_qsvt::quest_test_support
					Eigen3::Eigen
					range-v3::range-v3
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					quest_qsvt::hadamard
					quest_qsvt::utilities
					quest_qsvt::qsvt_config
					QuEST::QuEST
)

add_executable(hadamard_public_header_test hadamard_public_header_test.cpp)
target_link_libraries(
	hadamard_public_header_test
	PRIVATE quest_qsvt::hadamard
			quest_qsvt::quest_qsvt_warnings
			quest_qsvt::quest_qsvt_options
)
add_test(
	NAME unittests.hadamard.public_header.compile_link
	COMMAND hadamard_public_header_test
)

add_executable(hadamard_lifecycle_test hadamard_lifecycle_test.cpp)
target_link_libraries(
	hadamard_lifecycle_test
	PRIVATE quest_qsvt::hadamard
			quest_qsvt::quest_qsvt_warnings
			quest_qsvt::quest_qsvt_options
)
add_test(
	NAME unittests.hadamard.lifecycle.process_isolated
	COMMAND hadamard_lifecycle_test
)

catch_discover_tests(
	unit_tests_hadamard
	TEST_PREFIX
	"unittests.hadamard."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.hadamard."
	OUTPUT_SUFFIX
	.xml
)

if(MPI_FOUND)
	target_link_libraries(unit_tests_encoding PRIVATE MPI::MPI_CXX)
	target_link_libraries(unit_tests_qsvt PRIVATE MPI::MPI_CXX)
	target_link_libraries(unit_tests_pauli PRIVATE MPI::MPI_CXX)
	target_link_libraries(unit_tests_compat PRIVATE MPI::MPI_CXX)
	target_link_libraries(unit_tests_gates PRIVATE MPI::MPI_CXX)
	target_link_libraries(unit_tests_hadamard PRIVATE MPI::MPI_CXX)
endif()

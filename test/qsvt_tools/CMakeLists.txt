find_package(Threads REQUIRED)

foreach(required_target IN ITEMS circuit_core transforms analysis qsvt_tools)
	if(NOT TARGET "quest_qsvt::${required_target}")
		message(FATAL_ERROR "missing public target quest_qsvt::${required_target}")
	endif()
endforeach()
if(quest_qsvt_ENABLE_QUEST)
	foreach(required_target IN ITEMS quest_executor quest_diagnostics hadamard)
		if(NOT TARGET "quest_qsvt::${required_target}")
			message(FATAL_ERROR "missing QuEST target quest_qsvt::${required_target}")
		endif()
	endforeach()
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

if(quest_qsvt_ENABLE_QUEST)
get_target_property(hadamard_public_links qsvt_hadamard INTERFACE_LINK_LIBRARIES)
if(NOT qsvt_transforms IN_LIST hadamard_public_links OR
	NOT qsvt_quest_executor IN_LIST hadamard_public_links)
	message(FATAL_ERROR
		"qsvt_hadamard must publicly link transforms and the QuEST executor")
endif()
foreach(forbidden_link IN ITEMS qsvt_tools)
	if(forbidden_link IN_LIST hadamard_public_links)
		message(FATAL_ERROR
			"qsvt_hadamard must not expose aggregate target ${forbidden_link}")
	endif()
endforeach()
endif()

add_executable(unit_tests_circuit_core)
target_sources(
	unit_tests_circuit_core
	PRIVATE circuit_values_tests.cpp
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
if(quest_qsvt_ENABLE_QUEST)
add_public_header_checks(
	TARGET
	qsvt_quest_executor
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
endif()
add_dependencies(
	public_header_checks
	qsp_utils qsp_solver qsvt_circuit_core qsvt_transforms qsvt_analysis
)
if(TARGET intervals)
	add_dependencies(public_header_checks intervals)
endif()
if(quest_qsvt_ENABLE_QUEST)
	add_dependencies(
		public_header_checks
		qsvt_quest_executor qsvt_quest_diagnostics qsvt_hadamard
	)
endif()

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
add_dependencies(
	unit_tests_circuit_core
	circuit_numeric_environment_trap_test
	circuit_numeric_environment_x86_rounding_test
)

if(quest_qsvt_ENABLE_QUEST)
add_executable(unit_tests_quest_executor)

target_sources(
	unit_tests_quest_executor
	PRIVATE quest_executor_lowering_tests.cpp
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
	"[gate_conformance]"
	TEST_PREFIX
	"unittests.quest_executor.gate_conformance."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.quest_executor.gate_conformance."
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
	"[fault_injection]"
	TEST_PREFIX
	"unittests.quest_executor.fault_injection."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.quest_executor.fault_injection."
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

if(quest_qsvt_ENABLE_BENCHMARKS)
	add_executable(circuit_benchmarks circuit_benchmarks.cpp)
	target_include_directories(
		circuit_benchmarks
		PRIVATE "${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/circuit"
	)
	target_link_libraries(
		circuit_benchmarks
		PRIVATE quest_qsvt::quest_qsvt_warnings
				quest_qsvt::quest_qsvt_options
				quest_test_runner
				quest_qsvt::quest_executor
	)
endif()
endif()

# ######################################################################################################################

add_executable(unit_tests_matrix_sqrt)
target_sources(unit_tests_matrix_sqrt PRIVATE matrix_square_root_tests.cpp)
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
					quest_qsvt::transforms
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
target_sources(
	unit_tests_encoding
	PRIVATE block_encoding_tests.cpp projected_unitary_encoding_tests.cpp
)
target_link_libraries(
	unit_tests_encoding
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					range-v3::range-v3
					Eigen3::Eigen
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					quest_qsvt::transforms
					quest_qsvt::utilities
					quest_qsvt::qsvt_config
)

# automatically discover tests that are defined in catch based test files you can modify the unittests. Set TEST_PREFIX
# to whatever you want, or use different for different binaries
catch_discover_tests(
	unit_tests_encoding
	TEST_PREFIX
	"unittests.encoding."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.encoding."
	OUTPUT_SUFFIX
	.xml
)

if(quest_qsvt_ENABLE_QUEST)
add_executable(unit_tests_qsvt_transforms)

target_sources(
	unit_tests_qsvt_transforms
	PRIVATE standard_qsvt_tests.cpp
			error_analysis_tests.cpp
			standard_qsvt_execution_tests.cpp
			gqsvt_direct_tests.cpp
			gqsvt_direct_execution_tests.cpp
			gqsvt_hermitianized_tests.cpp
			gqsvt_hermitianized_execution_tests.cpp
			gqsvt_multiplication_tests.cpp
			gqsvt_multiplication_execution_tests.cpp
			transform_execution_tests.cpp
)
target_include_directories(
	unit_tests_qsvt_transforms
	PRIVATE "${CMAKE_SOURCE_DIR}/src/qsvt_tools/src"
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
# be rejected from transform layouts before native preparation needs a QuEST env.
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
add_custom_target(unit_tests_qsvt DEPENDS unit_tests_qsvt_transforms)
add_custom_target(
	unit_tests_compat
	DEPENDS unit_tests_qsvt_transforms unit_tests_qsp_solvers
)
endif()

add_test(
	NAME cmake.required_intervals.rejects_disabled
	COMMAND "${CMAKE_COMMAND}"
		-D "SOURCE_DIR=${CMAKE_CURRENT_LIST_DIR}/required_intervals_fixture"
		-D "BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}/required-intervals-fixture"
		-D "QUEST_QSVT_SOURCE_DIR=${CMAKE_SOURCE_DIR}"
		-P "${CMAKE_CURRENT_LIST_DIR}/required_intervals_fixture/run.cmake"
)

function(add_compile_failure_test name target diagnostic)
	add_test(
		NAME "cmake.compile_failure.${name}"
		COMMAND "${CMAKE_COMMAND}"
			-D "BINARY_DIR=${CMAKE_BINARY_DIR}"
			-D "CONFIG=$<CONFIG>"
			-D "TARGET=${target}"
			-D "EXPECTED_DIAGNOSTIC=${diagnostic}"
			-P "${CMAKE_CURRENT_LIST_DIR}/compile_failure_fixture/run.cmake"
	)
endfunction()

add_library(
	circuit_projector_factory_admission_probe
	OBJECT EXCLUDE_FROM_ALL
	circuit_projector_factory_admission_probe.cpp
)
target_link_libraries(
	circuit_projector_factory_admission_probe
	PRIVATE quest_qsvt::circuit_core
)
add_compile_failure_test(
	projector_factory_admission
	circuit_projector_factory_admission_probe
	"private"
)

# ######################################################################################################################

add_executable(unit_tests_pauli)
target_sources(unit_tests_pauli PRIVATE pauli_decomposer_tests.cpp)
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
					quest_qsvt::transforms
					quest_qsvt::utilities
					quest_qsvt::qsvt_config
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

if(quest_qsvt_ENABLE_QUEST)
add_executable(unit_tests_hadamard)
target_sources(unit_tests_hadamard PRIVATE hadamard_tests.cpp)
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
endif()

if(MPI_FOUND)
	target_link_libraries(unit_tests_encoding PRIVATE MPI::MPI_CXX)
	target_link_libraries(unit_tests_pauli PRIVATE MPI::MPI_CXX)
	if(quest_qsvt_ENABLE_QUEST)
		target_link_libraries(unit_tests_hadamard PRIVATE MPI::MPI_CXX)
	endif()
endif()

add_test(
	NAME cmake.required_intervals.rejects_disabled
	COMMAND "${CMAKE_COMMAND}"
		-D "SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/required_intervals_fixture"
		-D "BINARY_DIR=${QSVT_TOOLS_TEST_BINARY_DIR}/required-intervals-fixture"
		-D "QUEST_QSVT_SOURCE_DIR=${CMAKE_SOURCE_DIR}"
		-P "${CMAKE_CURRENT_SOURCE_DIR}/required_intervals_fixture/run.cmake"
)

add_test(
	NAME cmake.dependencies.system_packages_only
	COMMAND "${CMAKE_COMMAND}"
		-D "QUEST_QSVT_SOURCE_DIR=${CMAKE_SOURCE_DIR}"
		-D "BINARY_DIR=${QSVT_TOOLS_TEST_BINARY_DIR}/legacy-fetch-option"
		-P "${CMAKE_CURRENT_SOURCE_DIR}/DependencyProviderContract.cmake"
)

add_test(
	NAME cmake.compile_failure.diagnostic_matcher
	COMMAND "${CMAKE_COMMAND}"
		-D "MATCHER=${CMAKE_CURRENT_SOURCE_DIR}/compile_failure_fixture/CompilerDiagnostic.cmake"
		-P "${CMAKE_CURRENT_SOURCE_DIR}/compile_failure_fixture/compiler_diagnostic_tests.cmake"
)

function(add_compile_failure_test name target diagnostic)
	add_test(
		NAME "cmake.compile_failure.${name}"
		COMMAND "${CMAKE_COMMAND}"
			-D "BINARY_DIR=${CMAKE_BINARY_DIR}"
			-D "CONFIG=$<CONFIG>"
			-D "TARGET=${target}"
			-D "EXPECTED_DIAGNOSTIC=${diagnostic}"
			-P "${CMAKE_CURRENT_SOURCE_DIR}/compile_failure_fixture/run.cmake"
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

function(add_private_access_rejection_probe family header access_target)
	set(target "qsvt_${family}_private_access_rejection_probe")
	add_library(
		${target}
		OBJECT EXCLUDE_FROM_ALL
		private_access_rejection_probe.cpp
	)
	target_compile_definitions(
		${target}
		PRIVATE "QSVT_PRIVATE_ACCESS_PROBE_HEADER=<${header}>"
	)
	target_link_libraries(
		${target}
		PRIVATE
			quest_qsvt::quest_qsvt_warnings
			quest_qsvt::quest_qsvt_options
			${access_target}
			${ARGN}
	)
	add_compile_failure_test(
		"private_access.${family}"
		${target}
		"${header}"
	)
endfunction()

add_private_access_rejection_probe(
	circuit
	semantic_view.hpp
	qsvt_circuit_test_access
	quest_qsvt::circuit_core
)

if(quest_qsvt_ENABLE_QUEST)
	add_private_access_rejection_probe(
		executor
		transforms/gqsvt_factory_access.hpp
		qsvt_executor_test_access
		quest_qsvt::transforms
		quest_qsvt::quest_executor
	)
	add_private_access_rejection_probe(
		transform
		hadamard_test_access.hpp
		qsvt_transform_test_access
		quest_qsvt::hadamard
	)
	add_private_access_rejection_probe(
		hadamard
		standard_premise_classifier.hpp
		qsvt_hadamard_test_access
		quest_qsvt::analysis
		quest_qsvt::hadamard
	)
endif()

add_test(
	NAME cmake.test_layout.rejects_nested_forbidden_command
	COMMAND "${CMAKE_COMMAND}"
		-D "FIXTURE_ROOT=${QSVT_TOOLS_TEST_BINARY_DIR}/forbidden-command-fixture"
		-D "SCANNER_SCRIPT=${CMAKE_CURRENT_SOURCE_DIR}/RejectForbiddenTestCMakeCommand.cmake"
		-P "${CMAKE_CURRENT_SOURCE_DIR}/forbidden_command_fixture/run.cmake"
)

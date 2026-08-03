string(CONCAT _include_directory_command "target_" "include_" "directories")
file(GLOB_RECURSE _test_cmake_sources CONFIGURE_DEPENDS
	"${CMAKE_SOURCE_DIR}/test/CMakeLists.txt"
	"${CMAKE_SOURCE_DIR}/test/*/CMakeLists.txt"
)

foreach(_test_cmake_source IN LISTS _test_cmake_sources)
	file(READ "${_test_cmake_source}" _test_cmake_contents)
	string(TOLOWER "${_test_cmake_contents}" _test_cmake_contents)
	string(FIND "${_test_cmake_contents}" "${_include_directory_command}" _command_offset)
	if(NOT _command_offset EQUAL -1)
		message(FATAL_ERROR
			"${_test_cmake_source} uses the forbidden test include-directory command"
		)
	endif()
endforeach()

function(_require_test_target target)
	if(NOT TARGET ${target})
		message(FATAL_ERROR "required test target ${target} is missing")
	endif()
endfunction()

function(_reject_test_target target)
	if(TARGET ${target})
		message(FATAL_ERROR "conditional test target ${target} exists unexpectedly")
	endif()
endfunction()

function(_require_exact_header_set target set_name)
	set(_expected_headers ${ARGN})
	get_target_property(_actual_headers ${target} "HEADER_SET_${set_name}")
	if(NOT _actual_headers)
		message(FATAL_ERROR
			"test access target ${target} is missing header set ${set_name}"
		)
	endif()
	list(SORT _actual_headers)
	list(SORT _expected_headers)
	if(NOT _actual_headers STREQUAL _expected_headers)
		message(FATAL_ERROR
			"test access target ${target} exposes an unexpected private-header set"
		)
	endif()
endfunction()

foreach(_required_target IN ITEMS
		qsvt_tools_test_support
		qsvt_circuit_test_access
		unit_tests_circuit_core
		circuit_numeric_environment_trap_test
		circuit_numeric_environment_x86_rounding_test
		unit_tests_matrix_sqrt
		unit_tests_encoding
		unit_tests_pauli
		circuit_projector_factory_admission_probe)
	_require_test_target(${_required_target})
endforeach()

_require_exact_header_set(
	qsvt_circuit_test_access
	qsvt_circuit_test_headers
	"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/circuit/content_identity_test_support.hpp"
	"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/circuit/freeze_inspector.hpp"
	"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/circuit/numeric_bounds.hpp"
	"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/circuit/numeric_environment.hpp"
	"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/circuit/projector_test_support.hpp"
	"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/circuit/stats_test_fixture.hpp"
)

if(quest_qsvt_ENABLE_QUEST)
	foreach(_required_target IN ITEMS
			qsvt_executor_test_access
			qsvt_transform_test_access
			qsvt_hadamard_test_access
			unit_tests_quest_executor
			quest_executor_public_header_test
			quest_executor_inactive_environment_test
			unit_tests_qsvt_transforms
			diagnostics_prevalidation_no_env
			unit_tests_qsvt
			unit_tests_compat
			unit_tests_hadamard
			hadamard_public_header_test
			hadamard_lifecycle_test)
		_require_test_target(${_required_target})
	endforeach()

	_require_exact_header_set(
		qsvt_executor_test_access
		qsvt_executor_test_headers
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
	_require_exact_header_set(
		qsvt_transform_test_access
		qsvt_transform_test_headers
		"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/isometry_projector.hpp"
		"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/native_api.hpp"
		"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/preparation_transaction.hpp"
		"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/prepared_transform_stages.hpp"
		"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/statevector.hpp"
		"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/transform_native.hpp"
		"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/transform_preparation.hpp"
		"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/transform_transaction.hpp"
		"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/diagnostic_estimator.hpp"
		"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/diagnostic_prepared_map.hpp"
		"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/diagnostic_random.hpp"
		"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/diagnostic_telemetry.hpp"
		"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/standard_premise_classifier.hpp"
		"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/transforms/projected_encoding_factory_access.hpp"
	)
	_require_exact_header_set(
		qsvt_hadamard_test_access
		qsvt_hadamard_test_headers
		"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/prepared_transform_stages.hpp"
	)

	if(quest_qsvt_ENABLE_BENCHMARKS)
		_require_test_target(circuit_benchmarks)
	else()
		_reject_test_target(circuit_benchmarks)
	endif()
else()
	foreach(_conditional_target IN ITEMS
			qsvt_executor_test_access
			qsvt_transform_test_access
			qsvt_hadamard_test_access
			unit_tests_quest_executor
			quest_executor_public_header_test
			quest_executor_inactive_environment_test
			unit_tests_qsvt_transforms
			diagnostics_prevalidation_no_env
			unit_tests_qsvt
			unit_tests_compat
			unit_tests_hadamard
			hadamard_public_header_test
			hadamard_lifecycle_test
			circuit_benchmarks)
		_reject_test_target(${_conditional_target})
	endforeach()
endif()

foreach(_runtime_target IN ITEMS
		unit_tests_circuit_core
		circuit_numeric_environment_trap_test
		circuit_numeric_environment_x86_rounding_test
		unit_tests_matrix_sqrt
		unit_tests_encoding
		unit_tests_pauli
		unit_tests_quest_executor
		quest_executor_public_header_test
		quest_executor_inactive_environment_test
		unit_tests_qsvt_transforms
		diagnostics_prevalidation_no_env
		unit_tests_hadamard
		hadamard_public_header_test
		hadamard_lifecycle_test
		circuit_benchmarks)
	if(TARGET ${_runtime_target})
		get_target_property(_runtime_directory
			${_runtime_target} RUNTIME_OUTPUT_DIRECTORY)
		if(NOT _runtime_directory STREQUAL "${QSVT_TOOLS_TEST_BINARY_DIR}")
			message(FATAL_ERROR
				"test target ${_runtime_target} does not preserve its runtime path"
			)
		endif()
	endif()
endforeach()

foreach(_public_production_target IN ITEMS
		qsvt_circuit_core
		qsvt_transforms
		qsvt_analysis
		qsvt_quest_executor
		qsvt_quest_diagnostics
		qsvt_hadamard)
	if(TARGET ${_public_production_target})
		get_target_property(_public_production_links
			${_public_production_target} INTERFACE_LINK_LIBRARIES)
		foreach(_access_target IN ITEMS
				qsvt_circuit_test_access
				qsvt_executor_test_access
				qsvt_transform_test_access
				qsvt_hadamard_test_access)
			if(_access_target IN_LIST _public_production_links)
				message(FATAL_ERROR
					"public production target ${_public_production_target} exposes private test access"
				)
			endif()
		endforeach()
	endif()
endforeach()

foreach(_public_smoke_target IN ITEMS
		quest_executor_public_header_test hadamard_public_header_test)
	if(TARGET ${_public_smoke_target})
		get_target_property(_public_smoke_links
			${_public_smoke_target} LINK_LIBRARIES)
		foreach(_access_target IN ITEMS
				qsvt_circuit_test_access
				qsvt_executor_test_access
				qsvt_transform_test_access
				qsvt_hadamard_test_access)
			if(_access_target IN_LIST _public_smoke_links)
				message(FATAL_ERROR
					"public-header smoke target ${_public_smoke_target} sees private test access"
				)
			endif()
		endforeach()
	endif()
endforeach()

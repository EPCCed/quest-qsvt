include("${CMAKE_CURRENT_LIST_DIR}/RejectForbiddenTestCMakeCommand.cmake")
qsvt_reject_forbidden_test_cmake_command("${CMAKE_SOURCE_DIR}/test")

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

function(_require_exact_private_access
		target set_name family expected_source_base expected_consumer_dir)
	set(_expected_relative_headers ${ARGN})
	set(_expected_staging_root
		"${QSVT_TOOLS_TEST_BINARY_DIR}/private-test-access/${family}")
	set(_expected_source_headers)
	set(_expected_staged_headers)
	foreach(_relative_header IN LISTS _expected_relative_headers)
		list(APPEND _expected_source_headers
			"${expected_source_base}/${_relative_header}")
		list(APPEND _expected_staged_headers
			"${_expected_staging_root}/${_relative_header}")
	endforeach()

	get_target_property(_source_base
		${target} QSVT_PRIVATE_TEST_SOURCE_BASE)
	get_target_property(_source_headers
		${target} QSVT_PRIVATE_TEST_SOURCE_MANIFEST)
	get_target_property(_staging_root
		${target} QSVT_PRIVATE_TEST_STAGING_ROOT)
	get_target_property(_consumer_dir
		${target} QSVT_PRIVATE_TEST_CONSUMER_SOURCE_DIR)
	get_target_property(_staged_headers ${target} "HEADER_SET_${set_name}")
	get_target_property(_header_base_dirs ${target} "HEADER_DIRS_${set_name}")
	if(NOT _staged_headers OR NOT _header_base_dirs)
		message(FATAL_ERROR
			"test access target ${target} is missing staged header set ${set_name}"
		)
	endif()

	if(NOT _source_base STREQUAL "${expected_source_base}" OR
		NOT _staging_root STREQUAL "${_expected_staging_root}" OR
		NOT _consumer_dir STREQUAL "${expected_consumer_dir}" OR
		NOT _header_base_dirs STREQUAL "${_expected_staging_root}")
		message(FATAL_ERROR
			"test access target ${target} has an unexpected effective access root"
		)
	endif()

	list(SORT _source_headers)
	list(SORT _expected_source_headers)
	list(SORT _staged_headers)
	list(SORT _expected_staged_headers)
	if(NOT _source_headers STREQUAL _expected_source_headers OR
		NOT _staged_headers STREQUAL _expected_staged_headers)
		message(FATAL_ERROR
			"test access target ${target} exposes an unexpected private-header manifest"
		)
	endif()

	file(GLOB_RECURSE _staged_tree_contents
		LIST_DIRECTORIES false "${_expected_staging_root}/*")
	list(SORT _staged_tree_contents)
	if(NOT _staged_tree_contents STREQUAL _expected_staged_headers)
		message(FATAL_ERROR
			"test access target ${target} staging tree differs from its exact manifest"
		)
	endif()

	file(GLOB _consumer_sources "${expected_consumer_dir}/*.cpp")
	foreach(_consumer_source IN LISTS _consumer_sources)
		file(READ "${_consumer_source}" _consumer_contents)
		string(REGEX MATCHALL
			"#[ \t]*include[ \t]*[<\"][^>\"]+[>\"]"
			_consumer_includes "${_consumer_contents}")
		foreach(_consumer_include IN LISTS _consumer_includes)
			string(REGEX REPLACE
				"#[ \t]*include[ \t]*[<\"]([^>\"]+)[>\"]"
				"\\1" _include_spelling "${_consumer_include}")
			set(_private_source
				"${expected_source_base}/${_include_spelling}")
			if(EXISTS "${_private_source}" AND
				NOT _private_source IN_LIST _expected_source_headers)
				message(FATAL_ERROR
					"${_consumer_source} directly includes unmanifested private header "
					"${_include_spelling} through ${target}")
			endif()
		endforeach()
	endforeach()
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

_require_exact_private_access(
	qsvt_circuit_test_access
	qsvt_circuit_test_headers
	circuit
	"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/circuit"
	"${QSVT_TOOLS_TEST_SOURCE_DIR}/circuit"
	arena.hpp
	circuit_access.hpp
	content_identity.hpp
	content_identity_test_support.hpp
	freeze_inspector.hpp
	frozen_graph.hpp
	numeric_bounds.hpp
	numeric_environment.hpp
	payload_factory_access.hpp
	projector_test_support.hpp
	stats_test_fixture.hpp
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

	_require_exact_private_access(
		qsvt_executor_test_access
		qsvt_executor_test_headers
		executor
		"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src"
		"${QSVT_TOOLS_TEST_SOURCE_DIR}/executor"
		backend/quest/detail/application_key.hpp
		backend/quest/detail/application_traits.hpp
		backend/quest/detail/apply_instruction.hpp
		backend/quest/detail/content_catalog.hpp
		backend/quest/detail/execution_context.hpp
		backend/quest/detail/instruction.hpp
		backend/quest/detail/instruction_validation.hpp
		backend/quest/detail/lowering.hpp
		backend/quest/detail/native_api.hpp
		backend/quest/detail/native_cache.hpp
		backend/quest/detail/native_execution.hpp
		backend/quest/detail/native_resource.hpp
		backend/quest/detail/numerical_proof.hpp
		backend/quest/detail/planning.hpp
		backend/quest/detail/preparation_transaction.hpp
		backend/quest/detail/prepared_stats.hpp
		backend/quest/detail/prepared_storage.hpp
		backend/quest/detail/projector_values.hpp
		backend/quest/detail/structured_scratch.hpp
		backend/quest/detail/transform_native.hpp
		backend/quest/detail/unitary_certificate.hpp
		backend/quest/detail/validation.hpp
		circuit/arena.hpp
		circuit/circuit_access.hpp
		circuit/content_identity.hpp
		circuit/execution_walk.hpp
		circuit/freeze_inspector.hpp
		circuit/frozen_graph.hpp
		circuit/numeric_environment.hpp
		circuit/payload_factory_access.hpp
		circuit/projector_test_support.hpp
		circuit/semantic_view.hpp
		circuit/stats_test_fixture.hpp
	)
	_require_exact_private_access(
		qsvt_transform_test_access
		qsvt_transform_test_headers
		transform
		"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src"
		"${QSVT_TOOLS_TEST_SOURCE_DIR}/transforms"
		backend/quest/detail/application_key.hpp
		backend/quest/detail/content_catalog.hpp
		backend/quest/detail/instruction.hpp
		backend/quest/detail/instruction_validation.hpp
		backend/quest/detail/isometry_projector.hpp
		backend/quest/detail/logical_projector.hpp
		backend/quest/detail/lowering.hpp
		backend/quest/detail/native_api.hpp
		backend/quest/detail/native_cache.hpp
		backend/quest/detail/native_execution.hpp
		backend/quest/detail/native_resource.hpp
		backend/quest/detail/numerical_proof.hpp
		backend/quest/detail/planning.hpp
		backend/quest/detail/preparation_transaction.hpp
		backend/quest/detail/prepared_storage.hpp
		backend/quest/detail/prepared_transform_stages.hpp
		backend/quest/detail/projector_values.hpp
		backend/quest/detail/statevector.hpp
		backend/quest/detail/structured_scratch.hpp
		backend/quest/detail/transform_native.hpp
		backend/quest/detail/transform_preparation.hpp
		backend/quest/detail/transform_transaction.hpp
		backend/quest/detail/unitary_certificate.hpp
		backend/quest/detail/validation.hpp
		backend/quest/diagnostic_estimator.hpp
		backend/quest/diagnostic_prepared_map.hpp
		backend/quest/diagnostic_random.hpp
		backend/quest/diagnostic_telemetry.hpp
		circuit/arena.hpp
		circuit/content_identity.hpp
		circuit/execution_walk.hpp
		circuit/frozen_graph.hpp
		circuit/numeric_environment.hpp
		circuit/semantic_view.hpp
		standard_premise_classifier.hpp
		transforms/projected_encoding_factory_access.hpp
	)
	_require_exact_private_access(
		qsvt_hadamard_test_access
		qsvt_hadamard_test_headers
		hadamard
		"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src"
		"${QSVT_TOOLS_TEST_SOURCE_DIR}/hadamard"
		backend/quest/detail/application_key.hpp
		backend/quest/detail/content_catalog.hpp
		backend/quest/detail/instruction.hpp
		backend/quest/detail/instruction_validation.hpp
		backend/quest/detail/isometry_projector.hpp
		backend/quest/detail/logical_projector.hpp
		backend/quest/detail/lowering.hpp
		backend/quest/detail/native_api.hpp
		backend/quest/detail/native_cache.hpp
		backend/quest/detail/native_execution.hpp
		backend/quest/detail/native_resource.hpp
		backend/quest/detail/numerical_proof.hpp
		backend/quest/detail/planning.hpp
		backend/quest/detail/preparation_transaction.hpp
		backend/quest/detail/prepared_storage.hpp
		backend/quest/detail/prepared_transform_stages.hpp
		backend/quest/detail/projector_values.hpp
		backend/quest/detail/structured_scratch.hpp
		backend/quest/detail/transform_native.hpp
		backend/quest/detail/transform_preparation.hpp
		backend/quest/detail/transform_transaction.hpp
		backend/quest/detail/unitary_certificate.hpp
		backend/quest/detail/validation.hpp
		circuit/arena.hpp
		circuit/content_identity.hpp
		circuit/execution_walk.hpp
		circuit/frozen_graph.hpp
		circuit/numeric_environment.hpp
		circuit/semantic_view.hpp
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

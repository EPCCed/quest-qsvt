set(QUEST_QSVT_DOCUMENTED_INSTALLED_TARGETS
	# Exported by cmake/PackageProject.cmake with the quest_qsvt:: namespace.
	quest_qsvt::quest_qsvt_options
	quest_qsvt::quest_qsvt_warnings
	quest_qsvt::qsvt_config
	quest_qsvt::utilities
	quest_qsvt::intervals
	quest_qsvt::qsp_phase_conventions
	quest_qsvt::qsp_utils
	quest_qsvt::qsp_solver
	quest_qsvt::circuit_core
	quest_qsvt::transforms
	quest_qsvt::analysis
	quest_qsvt::qsvt_tools
)

set(QUEST_QSVT_QUEST_ONLY_INSTALLED_TARGETS
	quest_qsvt::quest_executor
	quest_qsvt::quest_diagnostics
	quest_qsvt::hadamard
)

if(quest_qsvt_ENABLE_QUEST)
	list(APPEND QUEST_QSVT_DOCUMENTED_INSTALLED_TARGETS
		${QUEST_QSVT_QUEST_ONLY_INSTALLED_TARGETS}
	)
endif()

# These aliases describe build-tree-only integration seams. They are not part
# of the installed package export and must therefore use the distinct marker.
set(QUEST_QSVT_DOCUMENTED_BUILD_TARGETS
	quest_qsvt::qsp_tools
	quest_qsvt::io_manager
	quest_qsvt::block_encoding_io
	quest_qsvt::json_reader
	quest_qsvt::matrix_reader
	quest_qsvt::state_vector_io
)
set(QUEST_QSVT_QUEST_ONLY_BUILD_TARGETS
	quest_qsvt::convert
	quest_qsvt::cli_driver
	quest_qsvt::qsvt_driver
	quest_qsvt::hadamard_driver
)
if(quest_qsvt_ENABLE_QUEST)
	list(APPEND QUEST_QSVT_DOCUMENTED_BUILD_TARGETS
		${QUEST_QSVT_QUEST_ONLY_BUILD_TARGETS}
	)
endif()

# Keep the documentation inventory aligned with the explicit package export
# list. Public build-tree aliases are not sufficient evidence of installation.
# The root package list is declared after the test subtree, so resolve the
# directory-scoped aliases here and defer the comparison until the root
# directory has finished configuring.
function(_quest_qsvt_resolve_documented_target DOCUMENTED_TARGET OUTPUT)
	if(TARGET "${DOCUMENTED_TARGET}")
		get_target_property(_quest_qsvt_raw_target "${DOCUMENTED_TARGET}" ALIASED_TARGET)
	else()
		string(REGEX REPLACE "^quest_qsvt::" "" _quest_qsvt_raw_target "${DOCUMENTED_TARGET}")
		if(NOT TARGET "${_quest_qsvt_raw_target}")
			message(FATAL_ERROR "Documented target ${DOCUMENTED_TARGET} does not exist")
		endif()
	endif()
	set("${OUTPUT}" "${_quest_qsvt_raw_target}" PARENT_SCOPE)
endfunction()

set(_quest_qsvt_documented_installed_raw_targets)
foreach(_quest_qsvt_documented_target IN LISTS QUEST_QSVT_DOCUMENTED_INSTALLED_TARGETS)
	_quest_qsvt_resolve_documented_target(
		"${_quest_qsvt_documented_target}"
		_quest_qsvt_documented_raw_target
	)
	list(APPEND
		_quest_qsvt_documented_installed_raw_targets
		"${_quest_qsvt_documented_raw_target}"
	)
endforeach()
set(_quest_qsvt_documented_build_raw_targets)
foreach(_quest_qsvt_documented_target IN LISTS QUEST_QSVT_DOCUMENTED_BUILD_TARGETS)
	_quest_qsvt_resolve_documented_target(
		"${_quest_qsvt_documented_target}"
		_quest_qsvt_documented_raw_target
	)
	list(APPEND
		_quest_qsvt_documented_build_raw_targets
		"${_quest_qsvt_documented_raw_target}"
	)
endforeach()
set_property(
	GLOBAL PROPERTY QUEST_QSVT_DOCUMENTED_INSTALLED_RAW_TARGETS
	"${_quest_qsvt_documented_installed_raw_targets}"
)
set_property(
	GLOBAL PROPERTY QUEST_QSVT_DOCUMENTED_BUILD_RAW_TARGETS
	"${_quest_qsvt_documented_build_raw_targets}"
)

function(_quest_qsvt_verify_documented_target_inventory)
	if(NOT DEFINED quest_qsvt_package_targets)
		message(FATAL_ERROR "The quest_qsvt package export list is unavailable")
	endif()

	get_property(
		_quest_qsvt_documented_installed_raw_targets
		GLOBAL PROPERTY QUEST_QSVT_DOCUMENTED_INSTALLED_RAW_TARGETS
	)
	get_property(
		_quest_qsvt_documented_build_raw_targets
		GLOBAL PROPERTY QUEST_QSVT_DOCUMENTED_BUILD_RAW_TARGETS
	)

	set(_quest_qsvt_documented_package_targets ${quest_qsvt_package_targets})
	list(SORT _quest_qsvt_documented_installed_raw_targets)
	list(SORT _quest_qsvt_documented_package_targets)
	if(
		NOT "${_quest_qsvt_documented_installed_raw_targets}"
		STREQUAL "${_quest_qsvt_documented_package_targets}"
	)
		message(
			FATAL_ERROR
			"Documented installed targets do not match the quest_qsvt package export list:\n"
			"  documented: ${_quest_qsvt_documented_installed_raw_targets}\n"
			"  exported: ${_quest_qsvt_documented_package_targets}"
		)
	endif()
	foreach(
		_quest_qsvt_documented_raw_target
		IN LISTS _quest_qsvt_documented_build_raw_targets
	)
		if(_quest_qsvt_documented_raw_target IN_LIST quest_qsvt_package_targets)
			message(
				FATAL_ERROR
				"Documented build-tree target ${_quest_qsvt_documented_raw_target} is in "
				"the quest_qsvt package export list"
			)
		endif()
	endforeach()

	message(STATUS "Verified documentation target inventory against package exports")
endfunction()

if(quest_qsvt_ENABLE_INSTALL AND NOT CMAKE_SKIP_INSTALL_RULES)
	cmake_language(
		DEFER DIRECTORY "${CMAKE_SOURCE_DIR}"
		CALL _quest_qsvt_verify_documented_target_inventory
	)
endif()

set(QUEST_QSVT_DOCUMENTED_EXECUTABLES)
set(QUEST_QSVT_QUEST_ONLY_EXECUTABLES qsvt_bin hadamard_test_bin)
if(quest_qsvt_ENABLE_QUEST)
	list(APPEND QUEST_QSVT_DOCUMENTED_EXECUTABLES
		${QUEST_QSVT_QUEST_ONLY_EXECUTABLES}
	)
endif()

add_executable(
	documentation_example_circuit_core
	"${CMAKE_SOURCE_DIR}/docs/examples/circuit_core.cpp"
)
target_link_libraries(
	documentation_example_circuit_core
	PRIVATE quest_qsvt::circuit_core
)

add_executable(
	documentation_example_qsp_synthesis
	"${CMAKE_SOURCE_DIR}/docs/examples/qsp_synthesis.cpp"
)
target_link_libraries(
	documentation_example_qsp_synthesis
	PRIVATE quest_qsvt::transforms qsp_solver
)

add_executable(
	documentation_example_qsp_tolerance_search
	"${CMAKE_SOURCE_DIR}/docs/examples/qsp_tolerance_search.cpp"
)
target_link_libraries(
	documentation_example_qsp_tolerance_search
	PRIVATE qsp_utils
)
add_executable(
	documentation_example_qsp_analytic_filters
	"${CMAKE_SOURCE_DIR}/docs/examples/qsp_analytic_filters.cpp"
)
target_link_libraries(
	documentation_example_qsp_analytic_filters
	PRIVATE qsp_solver
)

add_executable(documentation_example_qsp_reciprocals
	"${CMAKE_SOURCE_DIR}/docs/examples/qsp_reciprocals.cpp")
target_link_libraries(documentation_example_qsp_reciprocals PRIVATE qsp_solver)

if(CMAKE_GENERATOR MATCHES "Ninja")
	set_property(
		TARGET documentation_example_qsp_synthesis
			   documentation_example_qsp_tolerance_search
			   documentation_example_qsp_analytic_filters
			   documentation_example_qsp_reciprocals
		PROPERTY JOB_POOL_COMPILE quest_qsp_template_tests
	)
endif()

if(quest_qsvt_ENABLE_QUEST)
	add_executable(
		documentation_example_quest_executor
		"${CMAKE_SOURCE_DIR}/docs/examples/quest_executor.cpp"
	)
	target_link_libraries(
		documentation_example_quest_executor
		PRIVATE quest_qsvt::quest_executor
	)
	add_executable(
		documentation_example_bell_state_quest
		"${CMAKE_SOURCE_DIR}/docs/examples/bell_state_quest.cpp"
	)
	target_link_libraries(
		documentation_example_bell_state_quest
		PRIVATE quest_qsvt::quest_executor
	)
endif()

function(_quest_qsvt_collect_documentation_example_sources DIRECTORY OUTPUT)
	set(_quest_qsvt_examples)
	get_property(_quest_qsvt_targets DIRECTORY "${DIRECTORY}" PROPERTY BUILDSYSTEM_TARGETS)
	foreach(_quest_qsvt_target IN LISTS _quest_qsvt_targets)
		get_target_property(_quest_qsvt_source_directory "${_quest_qsvt_target}" SOURCE_DIR)
		get_target_property(_quest_qsvt_sources "${_quest_qsvt_target}" SOURCES)
		foreach(_quest_qsvt_source IN LISTS _quest_qsvt_sources)
			if(_quest_qsvt_source MATCHES "^\\$<")
				continue()
			endif()
			if(IS_ABSOLUTE "${_quest_qsvt_source}")
				set(_quest_qsvt_absolute_source "${_quest_qsvt_source}")
			else()
				get_filename_component(
					_quest_qsvt_absolute_source
					"${_quest_qsvt_source_directory}/${_quest_qsvt_source}"
					ABSOLUTE
				)
			endif()
			file(RELATIVE_PATH _quest_qsvt_relative_source "${CMAKE_SOURCE_DIR}" "${_quest_qsvt_absolute_source}")
			if(_quest_qsvt_relative_source MATCHES "^docs/examples/.+\\.cpp$")
				list(APPEND _quest_qsvt_examples "${_quest_qsvt_relative_source}")
			endif()
		endforeach()
	endforeach()

	get_property(_quest_qsvt_subdirectories DIRECTORY "${DIRECTORY}" PROPERTY SUBDIRECTORIES)
	foreach(_quest_qsvt_subdirectory IN LISTS _quest_qsvt_subdirectories)
		_quest_qsvt_collect_documentation_example_sources(
			"${_quest_qsvt_subdirectory}"
			_quest_qsvt_child_examples
		)
		list(APPEND _quest_qsvt_examples ${_quest_qsvt_child_examples})
	endforeach()

	list(REMOVE_DUPLICATES _quest_qsvt_examples)
	set("${OUTPUT}" "${_quest_qsvt_examples}" PARENT_SCOPE)
endfunction()

_quest_qsvt_collect_documentation_example_sources(
	"${CMAKE_SOURCE_DIR}"
	QUEST_QSVT_DOCUMENTED_EXAMPLE_SOURCES
)

set(_quest_qsvt_documentation_arguments --root "${CMAKE_SOURCE_DIR}")
foreach(_quest_qsvt_target IN LISTS QUEST_QSVT_DOCUMENTED_INSTALLED_TARGETS)
	list(APPEND _quest_qsvt_documentation_arguments --target "${_quest_qsvt_target}")
endforeach()
foreach(_quest_qsvt_target IN LISTS QUEST_QSVT_DOCUMENTED_BUILD_TARGETS)
	list(APPEND _quest_qsvt_documentation_arguments --build-target "${_quest_qsvt_target}")
endforeach()
foreach(_quest_qsvt_executable IN LISTS QUEST_QSVT_DOCUMENTED_EXECUTABLES)
	list(APPEND _quest_qsvt_documentation_arguments --executable "${_quest_qsvt_executable}")
endforeach()
list(APPEND _quest_qsvt_documentation_arguments --compiled-examples-configured)
foreach(_quest_qsvt_example IN LISTS QUEST_QSVT_DOCUMENTED_EXAMPLE_SOURCES)
	list(APPEND _quest_qsvt_documentation_arguments --compiled-example "${_quest_qsvt_example}")
endforeach()
if(NOT quest_qsvt_ENABLE_QUEST)
	foreach(_quest_qsvt_target IN LISTS QUEST_QSVT_QUEST_ONLY_INSTALLED_TARGETS)
		list(APPEND _quest_qsvt_documentation_arguments --optional-target "${_quest_qsvt_target}")
	endforeach()
	foreach(_quest_qsvt_target IN LISTS QUEST_QSVT_QUEST_ONLY_BUILD_TARGETS)
		list(APPEND _quest_qsvt_documentation_arguments --optional-build-target "${_quest_qsvt_target}")
	endforeach()
	foreach(_quest_qsvt_executable IN LISTS QUEST_QSVT_QUEST_ONLY_EXECUTABLES)
		list(APPEND _quest_qsvt_documentation_arguments --optional-executable "${_quest_qsvt_executable}")
	endforeach()
	list(APPEND _quest_qsvt_documentation_arguments
		--optional-compiled-example docs/examples/quest_executor.cpp
		--optional-compiled-example docs/examples/bell_state_quest.cpp
	)
endif()

add_test(
	NAME documentation.contract
	COMMAND ${Python3_EXECUTABLE}
		"${CMAKE_CURRENT_SOURCE_DIR}/validate_documentation.py"
		${_quest_qsvt_documentation_arguments}
)
set_tests_properties(documentation.contract PROPERTIES LABELS documentation)

add_test(
	NAME documentation.doxygen_output_validator
	COMMAND ${Python3_EXECUTABLE}
		"${CMAKE_CURRENT_SOURCE_DIR}/doxygen_output_tests.py"
)
set_tests_properties(
	documentation.doxygen_output_validator
	PROPERTIES LABELS documentation
)

add_test(
	NAME documentation.figure_renderer_validator
	COMMAND ${Python3_EXECUTABLE}
		"${CMAKE_CURRENT_SOURCE_DIR}/figure_renderer_tests.py"
)
set_tests_properties(
	documentation.figure_renderer_validator
	PROPERTIES LABELS documentation
)

add_test(
	NAME documentation.doxygen_canonical_paths
	COMMAND ${CMAKE_COMMAND}
		-D "PROJECT_SOURCE_DIR=${CMAKE_SOURCE_DIR}"
		-D "TEST_ROOT=${CMAKE_CURRENT_BINARY_DIR}/doxygen-canonical-paths"
		-P "${CMAKE_SOURCE_DIR}/cmake/TestDoxygenCanonicalPaths.cmake"
)
set_tests_properties(
	documentation.doxygen_canonical_paths
	PROPERTIES
		LABELS documentation
		SKIP_RETURN_CODE 77
)

add_custom_target(
	documentation_checks
	COMMAND ${Python3_EXECUTABLE}
		"${CMAKE_CURRENT_SOURCE_DIR}/validate_documentation.py"
		${_quest_qsvt_documentation_arguments}
	WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
	COMMENT "Checking active Markdown documentation contracts"
	VERBATIM
)

if(quest_qsvt_ENABLE_DOCS)
	add_custom_target(
		documentation_doxygen_output_checks
		COMMAND ${Python3_EXECUTABLE}
			"${CMAKE_CURRENT_SOURCE_DIR}/verify_doxygen_output.py"
			--html "${CMAKE_BINARY_DIR}/docs/html"
		DEPENDS quest-qsvt-docs
		WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
		COMMENT "Checking rendered Doxygen output contracts"
		VERBATIM
	)
	add_dependencies(documentation_checks documentation_doxygen_output_checks)
endif()

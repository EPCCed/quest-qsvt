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
	quest_qsvt::qsp_tools
	quest_qsvt::circuit_core
	quest_qsvt::transforms
	quest_qsvt::analysis
	quest_qsvt::qsvt_tools
)

if(quest_qsvt_ENABLE_QUEST)
	list(APPEND QUEST_QSVT_DOCUMENTED_INSTALLED_TARGETS
		quest_qsvt::quest_executor
		quest_qsvt::quest_diagnostics
		quest_qsvt::hadamard
	)
endif()

# These aliases describe build-tree-only integration seams. They are not part
# of the installed package export and must therefore use the distinct marker.
set(QUEST_QSVT_DOCUMENTED_BUILD_TARGETS
	quest_qsvt::io_manager
	quest_qsvt::block_encoding_io
	quest_qsvt::json_reader
	quest_qsvt::matrix_reader
	quest_qsvt::state_vector_io
)
if(quest_qsvt_ENABLE_QUEST)
	list(APPEND QUEST_QSVT_DOCUMENTED_BUILD_TARGETS quest_qsvt::convert)
endif()

set(QUEST_QSVT_DOCUMENTED_EXECUTABLES)
if(quest_qsvt_ENABLE_QUEST)
	list(APPEND QUEST_QSVT_DOCUMENTED_EXECUTABLES qsvt_bin hadamard_test_bin)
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

add_test(
	NAME documentation.contract
	COMMAND ${Python3_EXECUTABLE}
		"${CMAKE_CURRENT_SOURCE_DIR}/validate_documentation.py"
		${_quest_qsvt_documentation_arguments}
)
set_tests_properties(documentation.contract PROPERTIES LABELS documentation)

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

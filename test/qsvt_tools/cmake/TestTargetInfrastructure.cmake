find_package(Threads REQUIRED)

set(QSVT_TOOLS_TEST_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
set(QSVT_TOOLS_TEST_BINARY_DIR "${CMAKE_CURRENT_BINARY_DIR}")

function(qsvt_test_pin_runtime_output target)
	set_target_properties(
		${target}
		PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${QSVT_TOOLS_TEST_BINARY_DIR}"
	)
endfunction()

function(qsvt_add_private_test_access
		target file_set family source_base consumer_source_dir)
	set(relative_headers ${ARGN})
	set(staging_root
		"${QSVT_TOOLS_TEST_BINARY_DIR}/private-test-access/${family}")
	file(REMOVE_RECURSE "${staging_root}")

	set(source_manifest)
	set(staged_manifest)
	foreach(relative_header IN LISTS relative_headers)
		set(source_header "${source_base}/${relative_header}")
		if(NOT EXISTS "${source_header}")
			message(FATAL_ERROR
				"private test-access header does not exist: ${source_header}")
		endif()
		set(staged_header "${staging_root}/${relative_header}")
		get_filename_component(staged_directory "${staged_header}" DIRECTORY)
		file(MAKE_DIRECTORY "${staged_directory}")
		configure_file("${source_header}" "${staged_header}" COPYONLY)
		list(APPEND source_manifest "${source_header}")
		list(APPEND staged_manifest "${staged_header}")
	endforeach()

	# An explicit manifest must include every production-private header reached
	# by the admitted headers, including conditionally compiled dependencies.
	foreach(source_header IN LISTS source_manifest)
		file(READ "${source_header}" source_contents)
		string(REGEX MATCHALL
			"#[ \t]*include[ \t]*[<\"][^>\"]+[>\"]"
			include_directives "${source_contents}")
		get_filename_component(source_directory "${source_header}" DIRECTORY)
		foreach(include_directive IN LISTS include_directives)
			string(REGEX REPLACE
				"#[ \t]*include[ \t]*[<\"]([^>\"]+)[>\"]"
				"\\1" include_spelling "${include_directive}")
			set(private_dependency "${source_base}/${include_spelling}")
			if(NOT EXISTS "${private_dependency}")
				set(private_dependency
					"${source_directory}/${include_spelling}")
			endif()
			if(EXISTS "${private_dependency}")
				get_filename_component(private_dependency
					"${private_dependency}" ABSOLUTE)
				if(NOT private_dependency IN_LIST source_manifest)
					message(FATAL_ERROR
						"${target} omits private dependency ${private_dependency} "
						"required by ${source_header}")
				endif()
			endif()
		endforeach()
	endforeach()

	add_library(${target} INTERFACE)
	target_sources(
		${target}
		INTERFACE
			FILE_SET ${file_set}
			TYPE HEADERS
			BASE_DIRS "${staging_root}"
			FILES ${staged_manifest}
	)
	set_target_properties(
		${target}
		PROPERTIES
			QSVT_PRIVATE_TEST_SOURCE_BASE "${source_base}"
			QSVT_PRIVATE_TEST_SOURCE_MANIFEST "${source_manifest}"
			QSVT_PRIVATE_TEST_STAGING_ROOT "${staging_root}"
			QSVT_PRIVATE_TEST_CONSUMER_SOURCE_DIR "${consumer_source_dir}"
	)
endfunction()

foreach(required_target IN ITEMS circuit_core transforms analysis qsvt_tools)
	if(NOT TARGET "quest_qsvt::${required_target}")
		message(FATAL_ERROR "missing public target quest_qsvt::${required_target}")
	endif()
endforeach()

if(OpenMP_C_FOUND OR TARGET OpenMP::OpenMP_C)
	message(FATAL_ERROR
		"quest-qsvt must discover only the OpenMP CXX component")
endif()

if(OpenMP_CXX_FOUND)
	get_target_property(
		qsvt_transform_public_links
		qsvt_transforms
		INTERFACE_LINK_LIBRARIES
	)
	if(NOT OpenMP::OpenMP_CXX IN_LIST qsvt_transform_public_links)
		message(FATAL_ERROR
			"qsvt_transforms must publicly propagate OpenMP for pauli_decomposer.hpp")
	endif()

	get_target_property(qsp_utils_direct_links qsp_utils LINK_LIBRARIES)
	get_target_property(qsp_utils_public_links qsp_utils INTERFACE_LINK_LIBRARIES)
	if(NOT OpenMP::OpenMP_CXX IN_LIST qsp_utils_direct_links)
		message(FATAL_ERROR
			"qsp_utils must privately enable OpenMP for indexed disc-norm tasks")
	endif()
	if(OpenMP::OpenMP_CXX IN_LIST qsp_utils_public_links)
		message(FATAL_ERROR
			"qsp_utils must not propagate OpenMP compile flags to public consumers")
	endif()

	foreach(non_openmp_target IN ITEMS
			utilities
			qsp_solver
			qsp_tools
			json_reader
			matrix_reader
			qsvt_bin
			hadamard_test_bin)
		if(TARGET ${non_openmp_target})
			get_target_property(
				non_openmp_public_links
				${non_openmp_target}
				INTERFACE_LINK_LIBRARIES
			)
			get_target_property(
				non_openmp_direct_links
				${non_openmp_target}
				LINK_LIBRARIES
			)
			if(OpenMP::OpenMP_CXX IN_LIST non_openmp_public_links OR
				OpenMP::OpenMP_CXX IN_LIST non_openmp_direct_links)
				message(FATAL_ERROR
					"${non_openmp_target} must not link OpenMP directly")
			endif()
		endif()
	endforeach()
endif()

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
	if(qsvt_tools IN_LIST hadamard_public_links)
		message(FATAL_ERROR
			"qsvt_hadamard must not expose aggregate target qsvt_tools")
	endif()
endif()

add_public_header_checks(
	TARGET qsvt_circuit_core
	FILE_SET qsvt_headers
	CHECK_TARGET public_header_checks
)
add_public_header_checks(
	TARGET qsvt_analysis
	FILE_SET qsvt_headers
	CHECK_TARGET public_header_checks
)
if(quest_qsvt_ENABLE_QUEST)
	foreach(public_target IN ITEMS
			qsvt_quest_executor qsvt_quest_diagnostics qsvt_hadamard)
		add_public_header_checks(
			TARGET ${public_target}
			FILE_SET qsvt_headers
			CHECK_TARGET public_header_checks
		)
	endforeach()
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

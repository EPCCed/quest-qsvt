find_package(Threads REQUIRED)

set(QSVT_TOOLS_TEST_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
set(QSVT_TOOLS_TEST_BINARY_DIR "${CMAKE_CURRENT_BINARY_DIR}")

function(qsvt_test_pin_runtime_output target)
	set_target_properties(
		${target}
		PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${QSVT_TOOLS_TEST_BINARY_DIR}"
	)
endfunction()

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

add_subdirectory(support)
add_subdirectory(circuit)
add_subdirectory(encoding)
add_subdirectory(pauli)

if(quest_qsvt_ENABLE_QUEST)
	add_subdirectory(executor)
	add_subdirectory(transforms)
	add_subdirectory(hadamard)
	if(quest_qsvt_ENABLE_BENCHMARKS)
		add_subdirectory(benchmarks)
	endif()
endif()

add_subdirectory(cmake)
include(cmake/TestLayoutContract.cmake)

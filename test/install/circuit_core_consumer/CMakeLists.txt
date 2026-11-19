cmake_minimum_required(VERSION 3.28)
list(APPEND CMAKE_PROJECT_TOP_LEVEL_INCLUDES
	"${CMAKE_CURRENT_LIST_DIR}/reject_quest_discovery.cmake")
project(quest_qsvt_core_consumer LANGUAGES CXX)

# These fixtures contain ordinary translation units only. Disable CMake's
# automatic C++ module scan so wrapped compilers do not invoke an unwrapped
# clang-scan-deps helper with a different system include search path.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

find_package(quest_qsvt CONFIG REQUIRED)

if(NOT TARGET HPX::hpx)
	message(FATAL_ERROR
		"quest_qsvt must propagate its required HPX dependency to consumers")
endif()

foreach(
	required_target
	IN ITEMS circuit_core transforms analysis qsp_solver qsvt_tools
)
	if(NOT TARGET "quest_qsvt::${required_target}")
		message(FATAL_ERROR "missing installed target quest_qsvt::${required_target}")
	endif()
endforeach()
foreach(quest_target IN ITEMS quest_executor quest_diagnostics hadamard)
	if(TARGET "quest_qsvt::${quest_target}")
		message(FATAL_ERROR
			"core-only package unexpectedly exports quest_qsvt::${quest_target}")
	endif()
endforeach()
if(quest_qsvt_WITH_QUEST)
	message(FATAL_ERROR "core-only package incorrectly reports QuEST support")
endif()

add_executable(core_consumer main.cpp)
target_link_libraries(core_consumer PRIVATE quest_qsvt::circuit_core)

add_executable(core_aggregate_consumer main.cpp)
target_link_libraries(core_aggregate_consumer PRIVATE quest_qsvt::qsvt_tools)

set(
	QUEST_QSVT_DOCUMENTATION_EXAMPLES_DIR
	"${CMAKE_CURRENT_LIST_DIR}/../../../docs/examples"
	CACHE PATH
	"Path to the checked documentation examples"
)
add_executable(
	documentation_example_circuit_core
	"${QUEST_QSVT_DOCUMENTATION_EXAMPLES_DIR}/circuit_core.cpp"
)
target_link_libraries(
	documentation_example_circuit_core
	PRIVATE quest_qsvt::circuit_core
)
add_executable(
	documentation_example_qsp_synthesis
	"${QUEST_QSVT_DOCUMENTATION_EXAMPLES_DIR}/qsp_synthesis.cpp"
)
target_link_libraries(
	documentation_example_qsp_synthesis
	PRIVATE quest_qsvt::transforms quest_qsvt::qsp_solver
)

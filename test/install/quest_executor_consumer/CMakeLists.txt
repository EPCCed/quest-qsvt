cmake_minimum_required(VERSION 3.28)
project(quest_qsvt_executor_consumer LANGUAGES C CXX)

# These fixtures contain ordinary translation units only. Disable CMake's
# automatic C++ module scan so wrapped compilers do not invoke an unwrapped
# clang-scan-deps helper with a different system include search path.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

find_package(quest_qsvt CONFIG REQUIRED)

if(NOT TARGET HPX::hpx)
	message(FATAL_ERROR
		"quest_qsvt must propagate its required HPX dependency to consumers")
endif()

foreach(required_target IN ITEMS
		circuit_core transforms analysis qsvt_tools
		quest_executor quest_diagnostics hadamard)
	if(NOT TARGET "quest_qsvt::${required_target}")
		message(FATAL_ERROR "missing installed target quest_qsvt::${required_target}")
	endif()
endforeach()
if(NOT quest_qsvt_WITH_QUEST)
	message(FATAL_ERROR "QuEST-enabled package does not report QuEST support")
endif()

add_executable(quest_executor_consumer main.cpp)
target_link_libraries(
	quest_executor_consumer
	PRIVATE quest_qsvt::quest_executor
)

set(
	QUEST_QSVT_DOCUMENTATION_EXAMPLES_DIR
	"${CMAKE_CURRENT_LIST_DIR}/../../../docs/examples"
	CACHE PATH
	"Path to the checked documentation examples"
)
add_executable(
	documentation_example_quest_executor
	"${QUEST_QSVT_DOCUMENTATION_EXAMPLES_DIR}/quest_executor.cpp"
)
target_link_libraries(
	documentation_example_quest_executor
	PRIVATE quest_qsvt::quest_executor
)

add_executable(
	documentation_example_bell_state_quest
	"${QUEST_QSVT_DOCUMENTATION_EXAMPLES_DIR}/bell_state_quest.cpp"
)
target_link_libraries(
	documentation_example_bell_state_quest
	PRIVATE quest_qsvt::quest_executor
)

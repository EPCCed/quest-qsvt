cmake_minimum_required(VERSION 3.28)
project(quest_qsvt_executor_consumer LANGUAGES C CXX)

find_package(quest_qsvt CONFIG REQUIRED)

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

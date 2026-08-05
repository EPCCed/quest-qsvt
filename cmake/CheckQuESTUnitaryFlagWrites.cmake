if(NOT DEFINED PROJECT_SOURCE_DIR)
	message(FATAL_ERROR "PROJECT_SOURCE_DIR is required")
endif()

if(NOT DEFINED Python3_EXECUTABLE OR NOT EXISTS "${Python3_EXECUTABLE}")
	find_package(Python3 COMPONENTS Interpreter REQUIRED)
endif()

execute_process(
	COMMAND "${Python3_EXECUTABLE}"
		"${CMAKE_CURRENT_LIST_DIR}/check_quest_unitary_flag_writes.py"
		--source-root "${PROJECT_SOURCE_DIR}/src/qsvt_tools"
	RESULT_VARIABLE result
	OUTPUT_VARIABLE output
	ERROR_VARIABLE error
)
if(NOT result EQUAL 0)
	message(FATAL_ERROR
		"QuEST unitary-flag audit failed:\n${output}${error}")
endif()
string(STRIP "${output}" output)
message(STATUS "${output}")

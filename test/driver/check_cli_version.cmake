if(NOT DEFINED CLI_EXECUTABLE OR NOT DEFINED EXPECTED_VERSION)
	message(FATAL_ERROR "CLI_EXECUTABLE and EXPECTED_VERSION are required")
endif()

execute_process(
	COMMAND "${CLI_EXECUTABLE}" --version
	RESULT_VARIABLE cli_result
	OUTPUT_VARIABLE cli_output
	ERROR_VARIABLE cli_error
)
if(NOT cli_result EQUAL 0)
	message(FATAL_ERROR "${CLI_EXECUTABLE} --version failed: ${cli_error}")
endif()

string(REPLACE "\r\n" "\n" cli_output "${cli_output}")
if(NOT cli_output STREQUAL "${EXPECTED_VERSION}\n")
	message(FATAL_ERROR
		"unexpected --version output: expected '${EXPECTED_VERSION}\\n', got '${cli_output}'"
	)
endif()
if(NOT cli_error STREQUAL "")
	message(FATAL_ERROR "unexpected --version stderr: ${cli_error}")
endif()

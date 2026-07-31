set(build_command
	"${CMAKE_COMMAND}"
	--build "${BINARY_DIR}"
	--target "${TARGET}"
)
if(CONFIG)
	list(APPEND build_command --config "${CONFIG}")
endif()

execute_process(
	COMMAND ${build_command}
	RESULT_VARIABLE result
	OUTPUT_VARIABLE standard_output
	ERROR_VARIABLE standard_error
)
set(output "${standard_output}\n${standard_error}")
if(result EQUAL 0)
	message(FATAL_ERROR
		"negative compile target ${TARGET} compiled without the required rejection")
endif()

string(FIND "${output}" "${EXPECTED_DIAGNOSTIC}" diagnostic_position)
if(diagnostic_position EQUAL -1)
	message(FATAL_ERROR
		"compile-failure target ${TARGET} failed without the expected diagnostic "
		"'${EXPECTED_DIAGNOSTIC}':\n${output}")
endif()

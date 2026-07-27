file(REMOVE_RECURSE "${BINARY_DIR}")
execute_process(
	COMMAND "${CMAKE_COMMAND}"
		-S "${SOURCE_DIR}"
		-B "${BINARY_DIR}"
		-D "QUEST_QSVT_SOURCE_DIR=${QUEST_QSVT_SOURCE_DIR}"
		-D "FIXTURE_MODE=${FIXTURE_MODE}"
	RESULT_VARIABLE result
	OUTPUT_VARIABLE standard_output
	ERROR_VARIABLE standard_error
)
set(output "${standard_output}\n${standard_error}")
if(FIXTURE_MODE STREQUAL "compatible")
	if(NOT result EQUAL 0)
		message(FATAL_ERROR
			"compatibility-guard fixture failed to configure:\n${output}")
	endif()
	return()
endif()
if(result EQUAL 0)
	message(FATAL_ERROR
		"mixed-family ${FIXTURE_MODE} fixture configured successfully; expected rejection")
endif()
set(expected_diagnostic "circuit IR family isolation violation")
if(NOT output MATCHES "${expected_diagnostic}")
	message(FATAL_ERROR
		"mixed-family fixture failed without '${expected_diagnostic}':\n${output}")
endif()

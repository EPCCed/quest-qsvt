file(REMOVE_RECURSE "${BINARY_DIR}")
execute_process(
	COMMAND "${CMAKE_COMMAND}"
		-S "${SOURCE_DIR}"
		-B "${BINARY_DIR}"
		-D "QUEST_QSVT_SOURCE_DIR=${QUEST_QSVT_SOURCE_DIR}"
	RESULT_VARIABLE result
	OUTPUT_VARIABLE standard_output
	ERROR_VARIABLE standard_error
)
set(output "${standard_output}\n${standard_error}")
if(result EQUAL 0)
	message(FATAL_ERROR
		"interval-disabled fixture configured successfully; expected rejection")
endif()
foreach(expected_fragment
		"quest_qsvt_ENABLE_INTERVALS=OFF is unsupported"
		"qsp_utils"
		"qsvt_transforms"
		"public dependency"
		"qsp_utils/transforms component split")
	string(FIND "${output}" "${expected_fragment}" fragment_position)
	if(fragment_position EQUAL -1)
		message(FATAL_ERROR
			"interval-disabled fixture failed without '${expected_fragment}':\n${output}")
	endif()
endforeach()
string(FIND "${output}" "Target \"qsp_utils\" links to" dangling_position)
if(NOT dangling_position EQUAL -1)
	message(FATAL_ERROR
		"interval-disabled fixture reached the dangling-target diagnostic:\n${output}")
endif()

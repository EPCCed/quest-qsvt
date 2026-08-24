file(REMOVE_RECURSE "${BINARY_DIR}")
execute_process(
	COMMAND "${CMAKE_COMMAND}"
		-S "${SOURCE_DIR}"
		-B "${BINARY_DIR}"
		-D "QUEST_QSVT_SOURCE_DIR=${QUEST_QSVT_SOURCE_DIR}"
		-D "quest_qsvt_FFT_BACKEND=INVALID"
	RESULT_VARIABLE result
	OUTPUT_VARIABLE standard_output
	ERROR_VARIABLE standard_error
)
set(output "${standard_output}\n${standard_error}")
if(result EQUAL 0)
	message(FATAL_ERROR
		"invalid FFT backend fixture configured successfully; expected rejection")
endif()

foreach(expected_fragment
		"quest_qsvt_FFT_BACKEND"
		"INVALID"
		"POCKETFFT"
		"FFTW")
	string(FIND "${output}" "${expected_fragment}" fragment_position)
	if(fragment_position EQUAL -1)
		message(FATAL_ERROR
			"invalid FFT backend fixture failed without '${expected_fragment}':\n${output}")
	endif()
endforeach()

cmake_minimum_required(VERSION 3.25)

foreach(required IN ITEMS QSVT_BIN MATRIX RHS QSP STATE_OUTPUT SOLUTION_OUTPUT DEGREE)
	if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
		message(FATAL_ERROR "Missing required ${required} argument")
	endif()
endforeach()

execute_process(
	COMMAND "${QSVT_BIN}" solve
		--matrix "${MATRIX}" --qsp "${QSP}" --rhs-state-file "${RHS}"
		--state-output "${STATE_OUTPUT}" --solution-output "${SOLUTION_OUTPUT}"
		--transform-scale 0.5 --method classic --qsp-workers 1 --quiet
	RESULT_VARIABLE result
	OUTPUT_VARIABLE stdout
	ERROR_VARIABLE stderr
)
string(CONCAT output "${stdout}" "\n" "${stderr}")

if(DEGREE EQUAL 1)
	if(NOT "${result}" STREQUAL "0"
			OR NOT EXISTS "${STATE_OUTPUT}" OR NOT EXISTS "${SOLUTION_OUTPUT}")
		message(FATAL_ERROR "Odd-degree solve failed (${result}):\n${output}")
	endif()
elseif(DEGREE EQUAL 0 OR DEGREE EQUAL 2)
	if(NOT "${result}" STREQUAL "1")
		message(FATAL_ERROR "Even-degree solve must exit 1, got '${result}':\n${output}")
	endif()
	if(NOT output MATCHES "Solve workflow requires odd-degree classic reciprocal phases")
		message(FATAL_ERROR "Missing useful solve parity error:\n${output}")
	endif()
	if(EXISTS "${STATE_OUTPUT}" OR EXISTS "${SOLUTION_OUTPUT}")
		message(FATAL_ERROR "Rejected solve published an output file")
	endif()

	# Both even responses remain available through the embedded workflow.
	execute_process(
		COMMAND "${QSVT_BIN}" embedded
			--matrix "${MATRIX}" --qsp "${QSP}" --data-state-file "${RHS}"
			--state-output "${STATE_OUTPUT}" --postselection none
			--method classic --qsp-workers 1 --quiet
		RESULT_VARIABLE embedded_result
		OUTPUT_VARIABLE embedded_stdout
		ERROR_VARIABLE embedded_stderr
	)
	if(NOT "${embedded_result}" STREQUAL "0" OR NOT EXISTS "${STATE_OUTPUT}")
		message(FATAL_ERROR
			"Even-degree embedded control failed (${embedded_result}):\n"
			"${embedded_stdout}\n${embedded_stderr}")
	endif()
else()
	message(FATAL_ERROR "Unsupported fixture degree '${DEGREE}'")
endif()

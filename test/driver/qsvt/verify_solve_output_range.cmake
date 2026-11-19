cmake_minimum_required(VERSION 3.25)

foreach(required IN ITEMS QSVT_BIN MATRIX RHS QSP STATE_OUTPUT SOLUTION_OUTPUT
		TRANSFORM_SCALE PHYSICAL STATE EXPECT_SUCCESS)
	if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
		message(FATAL_ERROR "Missing required ${required} argument")
	endif()
endforeach()

set(output_arguments)
if(PHYSICAL)
	list(APPEND output_arguments --solution-output "${SOLUTION_OUTPUT}")
endif()
if(STATE)
	list(APPEND output_arguments --state-output "${STATE_OUTPUT}")
endif()
execute_process(
	COMMAND "${QSVT_BIN}" solve
		--matrix "${MATRIX}" --qsp "${QSP}" --rhs-state-file "${RHS}"
		${output_arguments} --transform-scale "${TRANSFORM_SCALE}"
		--method classic --qsp-workers 1 --quiet
	RESULT_VARIABLE result
	OUTPUT_VARIABLE stdout
	ERROR_VARIABLE stderr
)
string(CONCAT output "${stdout}" "\n" "${stderr}")

if(EXPECT_SUCCESS)
	if(NOT "${result}" STREQUAL "0")
		message(FATAL_ERROR "Solve output request failed (${result}):\n${output}")
	endif()
	if(PHYSICAL AND NOT EXISTS "${SOLUTION_OUTPUT}")
		message(FATAL_ERROR "Successful solve did not write requested physical output")
	endif()
	if(STATE AND NOT EXISTS "${STATE_OUTPUT}")
		message(FATAL_ERROR "Successful solve did not write requested state output")
	endif()
	if(NOT PHYSICAL AND EXISTS "${SOLUTION_OUTPUT}")
		message(FATAL_ERROR "State-only solve wrote an unrequested physical output")
	endif()
	if(NOT STATE AND EXISTS "${STATE_OUTPUT}")
		message(FATAL_ERROR "Physical-only solve wrote an unrequested state output")
	endif()
else()
	if(NOT "${result}" STREQUAL "1")
		message(FATAL_ERROR "Physical range failure must exit 1, got '${result}':\n${output}")
	endif()
	if(NOT output MATCHES "Physical solution is outside the representable floating-point range")
		message(FATAL_ERROR "Missing physical range error:\n${output}")
	endif()
	if(EXISTS "${STATE_OUTPUT}" OR EXISTS "${SOLUTION_OUTPUT}")
		message(FATAL_ERROR "Rejected physical request published an output file")
	endif()
endif()

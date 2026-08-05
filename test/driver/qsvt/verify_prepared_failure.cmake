cmake_minimum_required(VERSION 3.25)

foreach(required IN ITEMS QSVT_BIN MATRIX QSP STATE METHOD)
	if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
		message(FATAL_ERROR "Missing required ${required} argument")
	endif()
endforeach()

set(command
	"${QSVT_BIN}"
	embedded
	--matrix "${MATRIX}"
	--qsp "${QSP}"
	--state-file "${STATE}"
	--method "${METHOD}"
	--quiet
)
if(METHOD STREQUAL "generalized")
	list(APPEND command
		--generalized-strategy multiplication
		--postselection odd
	)
elseif(NOT METHOD STREQUAL "classic")
	message(FATAL_ERROR "Unsupported lifecycle method '${METHOD}'")
endif()

execute_process(
	COMMAND ${command}
	RESULT_VARIABLE result
	OUTPUT_VARIABLE stdout
	ERROR_VARIABLE stderr
)

if(NOT "${result}" STREQUAL "1")
	message(FATAL_ERROR
		"Expected a clean post-prepare exit code 1, got '${result}'.\n"
		"stdout:\n${stdout}\n"
		"stderr:\n${stderr}"
	)
endif()

string(CONCAT output "${stdout}" "\n" "${stderr}")
if(NOT output MATCHES "has 2 amplitudes but register requires")
	message(FATAL_ERROR
		"The driver did not reach the post-prepare state-size rejection.\n"
		"stdout:\n${stdout}\n"
		"stderr:\n${stderr}"
	)
endif()

foreach(required IN ITEMS QSVT_BIN MATRIX QSP PROFILE_OUTPUT)
	if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
		message(FATAL_ERROR "Missing required variable ${required}")
	endif()
endforeach()

file(REMOVE "${PROFILE_OUTPUT}")
execute_process(
	COMMAND
		"${QSVT_BIN}"
		--caliper-config event-trace
		--profile-output "${PROFILE_OUTPUT}"
		--qsp-workers 1
		embedded
		--matrix "${MATRIX}"
		--qsp "${QSP}"
		--init-state plus
		--method classic
	RESULT_VARIABLE status
	OUTPUT_VARIABLE stdout
	ERROR_VARIABLE stderr
)

if(NOT status EQUAL 0)
	message(FATAL_ERROR
		"Profiled qsvt_bin failed with ${status}:\n${stdout}\n${stderr}")
endif()
if(NOT EXISTS "${PROFILE_OUTPUT}")
	message(FATAL_ERROR "Profiled qsvt_bin did not create ${PROFILE_OUTPUT}")
endif()
file(SIZE "${PROFILE_OUTPUT}" profile_size)
if(profile_size LESS_EQUAL 0)
	message(FATAL_ERROR "Profile artifact is empty: ${PROFILE_OUTPUT}")
endif()

set(log "${stdout}\n${stderr}")
if(NOT log MATCHES "Wrote QSP profile to")
	message(FATAL_ERROR "Profile completion evidence was not logged:\n${log}")
endif()
if(NOT log MATCHES "sha256=[0-9a-f]+")
	message(FATAL_ERROR "Profile hash evidence was not logged:\n${log}")
endif()

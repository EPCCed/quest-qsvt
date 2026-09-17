foreach(required IN ITEMS QSVT_BIN MATRIX QSP PROFILE_OUTPUT)
	if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
		message(FATAL_ERROR "Missing required variable ${required}")
	endif()
endforeach()

function(require_pair_rejection label)
	execute_process(
		COMMAND
			"${QSVT_BIN}"
			${ARGN}
			embedded
			--matrix "${MATRIX}"
			--qsp "${QSP}"
			--init-state plus
			--method classic
		RESULT_VARIABLE status
		OUTPUT_VARIABLE stdout
		ERROR_VARIABLE stderr
	)
	if(status EQUAL 0)
		message(FATAL_ERROR "${label} unexpectedly succeeded")
	endif()
	set(log "${stdout}\n${stderr}")
	if(NOT log MATCHES
			"--caliper-config and --profile-output must be provided together")
		message(FATAL_ERROR "${label} failed for the wrong reason:\n${log}")
	endif()
endfunction()

require_pair_rejection("configuration-only profile request"
	--caliper-config event-trace)
require_pair_rejection("output-only profile request"
	--profile-output "${PROFILE_OUTPUT}")

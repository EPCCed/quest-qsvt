cmake_minimum_required(VERSION 3.25)

foreach(required IN ITEMS
    MPIEXEC_EXECUTABLE MPIEXEC_NUMPROC_FLAG QSVT_BIN MATRIX QSP)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "Missing required ${required} argument")
  endif()
endforeach()

set(command
  "${MPIEXEC_EXECUTABLE}"
  "${MPIEXEC_NUMPROC_FLAG}"
  2
)
if(DEFINED MPIEXEC_PREFLAGS AND NOT "${MPIEXEC_PREFLAGS}" STREQUAL "")
  list(APPEND command ${MPIEXEC_PREFLAGS})
endif()
list(APPEND command "${QSVT_BIN}")
if(DEFINED MPIEXEC_POSTFLAGS AND NOT "${MPIEXEC_POSTFLAGS}" STREQUAL "")
  list(APPEND command ${MPIEXEC_POSTFLAGS})
endif()
list(APPEND command
  --qsp-workers 2
  embedded
  --matrix "${MATRIX}"
  --qsp "${QSP}"
  --init-state plus
  --method classic
)

execute_process(
  COMMAND ${command}
  RESULT_VARIABLE result
  OUTPUT_VARIABLE stdout
  ERROR_VARIABLE stderr
)

if("${result}" STREQUAL "0")
  message(FATAL_ERROR
    "Distributed execution unexpectedly accepted two QSP workers.\n"
    "stdout:\n${stdout}\n"
    "stderr:\n${stderr}"
  )
endif()

string(CONCAT output "${stdout}" "\n" "${stderr}")
set(expected
  "Parallel QSP synthesis is unavailable with distributed QuEST execution")
string(REGEX MATCHALL "${expected}" matches "${output}")
list(LENGTH matches match_count)
if(NOT match_count EQUAL 1)
  message(FATAL_ERROR
    "Expected exactly one root-rank worker-policy diagnostic, got ${match_count}.\n"
    "stdout:\n${stdout}\n"
    "stderr:\n${stderr}"
  )
endif()

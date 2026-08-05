set(QUEST_QSVT_DOCUMENTED_TARGETS
	quest_qsvt::utilities
	quest_qsvt::intervals
	quest_qsvt::qsp_phase_conventions
	qsp_utils
	qsp_solver
	quest_qsvt::qsp_tools
	quest_qsvt::circuit_core
	quest_qsvt::transforms
	quest_qsvt::analysis
	quest_qsvt::qsvt_tools
)

if(quest_qsvt_ENABLE_QUEST)
	list(APPEND QUEST_QSVT_DOCUMENTED_TARGETS
		quest_qsvt::quest_executor
		quest_qsvt::quest_diagnostics
		quest_qsvt::hadamard
	)
endif()

set(QUEST_QSVT_DOCUMENTED_EXECUTABLES)
if(quest_qsvt_ENABLE_QUEST)
	list(APPEND QUEST_QSVT_DOCUMENTED_EXECUTABLES qsvt_bin hadamard_test_bin)
endif()

set(_quest_qsvt_documentation_arguments --root "${CMAKE_SOURCE_DIR}")
foreach(_quest_qsvt_target IN LISTS QUEST_QSVT_DOCUMENTED_TARGETS)
	list(APPEND _quest_qsvt_documentation_arguments --target "${_quest_qsvt_target}")
endforeach()
foreach(_quest_qsvt_executable IN LISTS QUEST_QSVT_DOCUMENTED_EXECUTABLES)
	list(APPEND _quest_qsvt_documentation_arguments --executable "${_quest_qsvt_executable}")
endforeach()

add_test(
	NAME documentation.contract
	COMMAND ${Python3_EXECUTABLE}
		"${CMAKE_CURRENT_SOURCE_DIR}/validate_documentation.py"
		${_quest_qsvt_documentation_arguments}
)
set_tests_properties(documentation.contract PROPERTIES LABELS documentation)

add_custom_target(
	documentation_checks
	COMMAND ${Python3_EXECUTABLE}
		"${CMAKE_CURRENT_SOURCE_DIR}/validate_documentation.py"
		${_quest_qsvt_documentation_arguments}
	WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
	COMMENT "Checking active Markdown documentation contracts"
	VERBATIM
)

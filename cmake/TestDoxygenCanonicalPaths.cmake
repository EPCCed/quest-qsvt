if(NOT DEFINED PROJECT_SOURCE_DIR)
	message(FATAL_ERROR "PROJECT_SOURCE_DIR is required")
endif()
if(NOT DEFINED TEST_ROOT)
	message(FATAL_ERROR "TEST_ROOT is required")
endif()

include("${PROJECT_SOURCE_DIR}/cmake/Doxygen.cmake")

file(REMOVE_RECURSE "${TEST_ROOT}")
file(MAKE_DIRECTORY "${TEST_ROOT}/real")
file(WRITE "${TEST_ROOT}/real/page.md" "# Canonical path fixture\n")
file(
	CREATE_LINK "${TEST_ROOT}/real" "${TEST_ROOT}/alias"
	SYMBOLIC
	RESULT _quest_qsvt_link_result
)
if(NOT "${_quest_qsvt_link_result}" STREQUAL "0")
	message(STATUS "Symbolic-link creation unavailable: ${_quest_qsvt_link_result}")
	file(REMOVE_RECURSE "${TEST_ROOT}")
	cmake_language(EXIT 77)
endif()

_quest_qsvt_canonicalize_existing_paths(
	_quest_qsvt_canonical_paths
	"${TEST_ROOT}/real/page.md"
	"${TEST_ROOT}/alias/page.md"
)
list(GET _quest_qsvt_canonical_paths 0 _quest_qsvt_real_path)
list(GET _quest_qsvt_canonical_paths 1 _quest_qsvt_alias_path)
if(NOT "${_quest_qsvt_real_path}" STREQUAL "${_quest_qsvt_alias_path}")
	message(
		FATAL_ERROR
		"Canonical paths differ:\n"
		"  real: ${_quest_qsvt_real_path}\n"
		"  alias: ${_quest_qsvt_alias_path}"
	)
endif()

file(REMOVE_RECURSE "${TEST_ROOT}")

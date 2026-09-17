if(NOT DEFINED QUEST_QSVT_SOURCE_DIR)
	message(FATAL_ERROR "QUEST_QSVT_SOURCE_DIR is required")
endif()
if(NOT DEFINED BINARY_DIR)
	message(FATAL_ERROR "BINARY_DIR is required")
endif()

set(_quest_qsvt_active_cmake_files
	"${QUEST_QSVT_SOURCE_DIR}/CMakeLists.txt"
	"${QUEST_QSVT_SOURCE_DIR}/ProjectOptions.cmake"
	"${QUEST_QSVT_SOURCE_DIR}/CMakePresets.json"
	"${QUEST_QSVT_SOURCE_DIR}/cmake/Doxygen.cmake"
	"${QUEST_QSVT_SOURCE_DIR}/cmake/PackageProject.cmake"
)
file(GLOB_RECURSE _quest_qsvt_nested_cmake_files
	"${QUEST_QSVT_SOURCE_DIR}/src/CMakeLists.txt"
	"${QUEST_QSVT_SOURCE_DIR}/src/*/CMakeLists.txt"
	"${QUEST_QSVT_SOURCE_DIR}/src/*/*/CMakeLists.txt"
	"${QUEST_QSVT_SOURCE_DIR}/test/CMakeLists.txt"
	"${QUEST_QSVT_SOURCE_DIR}/test/*/CMakeLists.txt"
	"${QUEST_QSVT_SOURCE_DIR}/test/*/*/CMakeLists.txt"
)
list(APPEND _quest_qsvt_active_cmake_files ${_quest_qsvt_nested_cmake_files})

foreach(_quest_qsvt_file IN LISTS _quest_qsvt_active_cmake_files)
	file(READ "${_quest_qsvt_file}" _quest_qsvt_contents)
	if(_quest_qsvt_contents MATCHES
		"CPMAddPackage|FetchContent_(Declare|MakeAvailable)|cmake/CPM\\.cmake|vcpkg\\.cmake|extern/(autodiff|h5pp)")
		message(FATAL_ERROR
			"dependency fetching or vendored-prefix reference remains in ${_quest_qsvt_file}")
	endif()
endforeach()

file(REMOVE_RECURSE "${BINARY_DIR}")
execute_process(
	COMMAND "${CMAKE_COMMAND}"
		-S "${QUEST_QSVT_SOURCE_DIR}"
		-B "${BINARY_DIR}"
		-Dquest_qsvt_FETCH_DEPS=ON
	RESULT_VARIABLE _quest_qsvt_result
	OUTPUT_VARIABLE _quest_qsvt_stdout
	ERROR_VARIABLE _quest_qsvt_stderr
)
if(_quest_qsvt_result EQUAL 0)
	message(FATAL_ERROR
		"legacy quest_qsvt_FETCH_DEPS=ON unexpectedly configured successfully")
endif()
set(_quest_qsvt_output "${_quest_qsvt_stdout}\n${_quest_qsvt_stderr}")
if(NOT _quest_qsvt_output MATCHES "quest_qsvt_FETCH_DEPS has been removed"
		OR NOT _quest_qsvt_output MATCHES "system[ \n]+packages")
	message(FATAL_ERROR
		"legacy fetch option failed without the migration diagnostic:\n${_quest_qsvt_output}")
endif()

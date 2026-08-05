file(REMOVE_RECURSE "${FIXTURE_ROOT}")
file(MAKE_DIRECTORY "${FIXTURE_ROOT}/nested/deeper")
string(CONCAT forbidden_command "TaRgEt_" "InClUdE_" "DiReCtOrIeS")
file(WRITE "${FIXTURE_ROOT}/CMakeLists.txt"
	"cmake_minimum_required(VERSION 3.30)\n")
file(WRITE "${FIXTURE_ROOT}/nested/deeper/PrivateAccess.cmake"
	"${forbidden_command}(fixture PRIVATE ignored)\n")

execute_process(
	COMMAND "${CMAKE_COMMAND}"
		-D "QSVT_TEST_CMAKE_SOURCE_ROOT=${FIXTURE_ROOT}"
		-P "${SCANNER_SCRIPT}"
	RESULT_VARIABLE result
	OUTPUT_VARIABLE standard_output
	ERROR_VARIABLE standard_error
)
set(output "${standard_output}\n${standard_error}")
if(result EQUAL 0)
	message(FATAL_ERROR
		"nested test-side CMake command was not rejected")
endif()
foreach(expected_fragment IN ITEMS
		"PrivateAccess.cmake"
		"forbidden test include-directory command")
	string(FIND "${output}" "${expected_fragment}" fragment_position)
	if(fragment_position EQUAL -1)
		message(FATAL_ERROR
			"nested-command scanner failed without '${expected_fragment}':\n${output}")
	endif()
endforeach()

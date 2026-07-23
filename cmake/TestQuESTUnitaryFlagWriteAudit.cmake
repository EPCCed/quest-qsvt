if(NOT DEFINED PROJECT_SOURCE_DIR)
	message(FATAL_ERROR "PROJECT_SOURCE_DIR is required")
endif()

set(audit_script
	"${PROJECT_SOURCE_DIR}/cmake/CheckQuESTUnitaryFlagWrites.cmake")
set(fixture_dir
	"${PROJECT_SOURCE_DIR}/cmake/quest_unitary_flag_audit_fixtures")
set(audit_python_argument)
if(DEFINED Python3_EXECUTABLE AND EXISTS "${Python3_EXECUTABLE}")
	list(APPEND audit_python_argument
		-D "Python3_EXECUTABLE=${Python3_EXECUTABLE}")
endif()
if(DEFINED BINARY_DIR)
	set(work_root "${BINARY_DIR}")
else()
	set(work_root
		"${PROJECT_SOURCE_DIR}/out/build/quest-unitary-flag-audit-fixtures")
endif()

function(write_attack_source root attack)
	set(source_root "${root}/src/qsvt_tools/src/backend/quest")
	file(MAKE_DIRECTORY "${source_root}")
	file(WRITE "${source_root}/native_api.cpp"
		"UnitaryFlagIdentity capture_flag(CompMatr const& matrix) {\n"
		"  return UnitaryFlagIdentity{matrix.isApproxUnitary};\n"
		"}\n"
		"void invalidate_comp_unitary(CompMatr& matrix) {\n"
		"  assert(matrix.isApproxUnitary != nullptr);\n"
		"  *matrix.isApproxUnitary = -1;\n"
		"}\n"
		"${attack}\n")
	file(WRITE "${source_root}/unitary_certificate.cpp"
		"void mark_comp_unitary(CompMatr& matrix) {\n"
		"  assert(matrix.isApproxUnitary != nullptr);\n"
		"  *matrix.isApproxUnitary = 1;\n"
		"}\n"
		"void validate(CertifiedCompMatrRef matrix) {\n"
		"  if (matrix.matrix_->isApproxUnitary == nullptr) return;\n"
		"  if (QuestNativeApi{}.comp_unitary_flag_identity(*matrix.matrix_) !=\n"
		"      matrix.flag_identity_) return;\n"
		"  auto const flag_state = *matrix.matrix_->isApproxUnitary;\n"
		"}\n")
endfunction()

function(write_fixture_source root fixture)
	file(READ "${fixture_dir}/${fixture}.cpp" attack)
	write_attack_source("${root}" "${attack}")
endfunction()

foreach(fixture
		indexed
		reference
		pointer
		split
		helper_return
		mutation_call
		macro
		compound
		line_spliced)
	set(root "${work_root}/${fixture}")
	file(REMOVE_RECURSE "${root}")
	write_fixture_source("${root}" "${fixture}")
	execute_process(
		COMMAND "${CMAKE_COMMAND}" -D "PROJECT_SOURCE_DIR=${root}"
			${audit_python_argument}
			-P "${audit_script}"
		RESULT_VARIABLE result
		OUTPUT_VARIABLE output
		ERROR_VARIABLE error
	)
	if(result EQUAL 0)
		message(FATAL_ERROR
			"unitary-flag audit accepted forbidden ${fixture} fixture:\n"
			"${output}\n${error}")
	endif()
endforeach()

string(ASCII 92 backslash)
string(ASCII 13 carriage_return)
foreach(fixture line_spliced_crlf line_spliced_cr)
	set(root "${work_root}/${fixture}")
	file(REMOVE_RECURSE "${root}")
	if(fixture STREQUAL "line_spliced_crlf")
		set(line_ending "${carriage_return}\n")
	else()
		set(line_ending "${carriage_return}")
	endif()
	string(CONCAT attack
		"void line_spliced_write(CompMatr& matrix) {\n"
		"  *matrix.isApproxUni${backslash}${line_ending}tary = 0;\n"
		"}\n")
	write_attack_source("${root}" "${attack}")
	execute_process(
		COMMAND "${CMAKE_COMMAND}" -D "PROJECT_SOURCE_DIR=${root}"
			${audit_python_argument}
			-P "${audit_script}"
		RESULT_VARIABLE result
		OUTPUT_VARIABLE output
		ERROR_VARIABLE error
	)
	if(result EQUAL 0)
		message(FATAL_ERROR
			"unitary-flag audit accepted forbidden ${fixture} fixture:\n"
			"${output}\n${error}")
	endif()
endforeach()

set(root "${work_root}/comments_literals")
file(REMOVE_RECURSE "${root}")
write_fixture_source("${root}" "comments_literals")
execute_process(
	COMMAND "${CMAKE_COMMAND}" -D "PROJECT_SOURCE_DIR=${root}"
		${audit_python_argument}
		-P "${audit_script}"
	RESULT_VARIABLE result
	OUTPUT_VARIABLE output
	ERROR_VARIABLE error
)
if(NOT result EQUAL 0)
	message(FATAL_ERROR
		"unitary-flag audit treated comments/literals as writes:\n"
		"${output}\n${error}")
endif()

message(STATUS "Verified adversarial QuEST unitary-flag audit fixtures")

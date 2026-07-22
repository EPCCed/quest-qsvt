if(NOT DEFINED PROJECT_SOURCE_DIR)
	message(FATAL_ERROR "PROJECT_SOURCE_DIR is required")
endif()

set(source_root "${PROJECT_SOURCE_DIR}/src/qsvt_tools")
file(GLOB_RECURSE candidate_files
	"${source_root}/*.cpp"
	"${source_root}/*.hpp"
)

set(total_assignments 0)
foreach(path IN LISTS candidate_files)
	file(READ "${path}" source)
	# Strip comments before counting so commented examples cannot satisfy or
	# violate the pinned write contract.
	string(REGEX REPLACE "/\\*([^*]|\\*+[^*/])*\\*+/" "" source "${source}")
	string(REGEX REPLACE "//[^\n\r]*" "" source "${source}")

	string(FIND "${source}" "isApproxUnitary" has_flag)
	if(NOT has_flag EQUAL -1)
		if(path MATCHES "\\.hpp$")
			message(FATAL_ERROR
				"mutable QuEST unitary-flag access escaped into header: ${path}")
		endif()
		if(NOT path STREQUAL "${source_root}/src/backend/quest/native_api.cpp"
				AND NOT path STREQUAL
				"${source_root}/src/backend/quest/unitary_certificate.cpp")
			message(FATAL_ERROR
				"unexpected QuEST unitary-flag access: ${path}")
		endif()
	endif()

	string(REGEX MATCHALL
		"isApproxUnitary[ \t\r\n]*=[ \t\r\n]*[^=]"
		assignments "${source}")
	list(LENGTH assignments assignment_count)
	math(EXPR total_assignments "${total_assignments} + ${assignment_count}")

	string(REGEX MATCH
		"(\\+\\+|--)[^;\n\r]*isApproxUnitary|isApproxUnitary[^;\n\r]*(\\+\\+|--|\\+=|-=|\\*=|/=|%=|&=|\\|=|\\^=)"
		compound_write "${source}")
	if(compound_write)
		message(FATAL_ERROR "compound QuEST unitary-flag write in ${path}")
	endif()

	# A mutable alias could hide later assignments from the direct-field count.
	string(REGEX MATCH
		"(auto|int)[^;\n\r]*\\*[^;\n\r]*=[^;\n\r]*isApproxUnitary"
		mutable_alias "${source}")
	if(mutable_alias)
		message(FATAL_ERROR "mutable QuEST unitary-flag alias in ${path}")
	endif()
endforeach()

if(NOT total_assignments EQUAL 2)
	message(FATAL_ERROR
		"expected exactly two QuEST unitary-flag assignments, found ${total_assignments}")
endif()

file(READ
	"${source_root}/src/backend/quest/native_api.cpp"
	invalidation_source)
set(invalidation_write "*matrix.isApproxUnitary = -1;")
string(FIND "${invalidation_source}" "${invalidation_write}" invalidation_pos)
string(REPLACE "${invalidation_write}" "" invalidation_remainder
	"${invalidation_source}")
string(FIND "${invalidation_remainder}" "${invalidation_write}"
	second_invalidation_pos)
if(invalidation_pos EQUAL -1 OR NOT second_invalidation_pos EQUAL -1)
	message(FATAL_ERROR
		"invalidate_comp_unitary must contain the sole '= -1' flag write")
endif()

file(READ
	"${source_root}/src/backend/quest/unitary_certificate.cpp"
	certificate_source)
set(certificate_write "*matrix.isApproxUnitary = 1;")
string(FIND "${certificate_source}" "${certificate_write}" certificate_pos)
string(REPLACE "${certificate_write}" "" certificate_remainder
	"${certificate_source}")
string(FIND "${certificate_remainder}" "${certificate_write}"
	second_certificate_pos)
if(certificate_pos EQUAL -1 OR NOT second_certificate_pos EQUAL -1)
	message(FATAL_ERROR
		"mark_comp_unitary must contain the sole '= 1' flag write")
endif()

message(STATUS
	"Verified exactly two QuEST unitary-flag writes: invalidate=-1, certify=1")

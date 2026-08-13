if(NOT EXISTS "${VERSION_FILE}")
	message(FATAL_ERROR "Missing package version file: ${VERSION_FILE}")
endif()

function(check_version request expected_compatible expected_exact)
	set(PACKAGE_FIND_VERSION "${request}")
	string(REPLACE "." ";" _components "${request}")
	list(GET _components 0 PACKAGE_FIND_VERSION_MAJOR)
	list(GET _components 1 PACKAGE_FIND_VERSION_MINOR)
	list(GET _components 2 PACKAGE_FIND_VERSION_PATCH)
	unset(PACKAGE_FIND_VERSION_RANGE)
	unset(PACKAGE_VERSION_COMPATIBLE)
	unset(PACKAGE_VERSION_EXACT)
	include("${VERSION_FILE}")
	if(NOT "${PACKAGE_VERSION_COMPATIBLE}" STREQUAL "${expected_compatible}")
		message(FATAL_ERROR
			"Request ${request}: compatible=${PACKAGE_VERSION_COMPATIBLE}, expected ${expected_compatible}"
		)
	endif()
	if(NOT "${PACKAGE_VERSION_EXACT}" STREQUAL "${expected_exact}")
		message(FATAL_ERROR
			"Request ${request}: exact=${PACKAGE_VERSION_EXACT}, expected ${expected_exact}"
		)
	endif()
endfunction()

check_version("0.3.0" "FALSE" "")
check_version("0.4.0" "TRUE" "TRUE")
check_version("0.4.1" "FALSE" "")
check_version("0.5.0" "FALSE" "")

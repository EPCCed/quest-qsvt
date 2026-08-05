function(qsvt_reject_forbidden_test_cmake_command source_root)
	string(CONCAT include_directory_command "target_" "include_" "directories")
	if(CMAKE_SCRIPT_MODE_FILE)
		file(GLOB_RECURSE test_cmake_sources
			LIST_DIRECTORIES false
			"${source_root}/CMakeLists.txt"
			"${source_root}/*.cmake"
		)
	else()
		file(GLOB_RECURSE test_cmake_sources
			CONFIGURE_DEPENDS
			LIST_DIRECTORIES false
			"${source_root}/CMakeLists.txt"
			"${source_root}/*.cmake"
		)
	endif()

	foreach(test_cmake_source IN LISTS test_cmake_sources)
		file(READ "${test_cmake_source}" test_cmake_contents)
		string(TOLOWER "${test_cmake_contents}" test_cmake_contents)
		string(FIND "${test_cmake_contents}"
			"${include_directory_command}" command_offset)
		if(NOT command_offset EQUAL -1)
			message(FATAL_ERROR
				"${test_cmake_source} uses the forbidden test include-directory command"
			)
		endif()
	endforeach()
endfunction()

if(DEFINED QSVT_TEST_CMAKE_SOURCE_ROOT)
	qsvt_reject_forbidden_test_cmake_command(
		"${QSVT_TEST_CMAKE_SOURCE_ROOT}")
endif()

cmake_minimum_required(VERSION 3.25...3.30)

# Only set the cxx_standard if it is not set by someone else
if (NOT DEFINED CMAKE_CXX_STANDARD)
	set(CMAKE_CXX_STANDARD 23)
endif ()
set(CMAKE_CXX_EXTENSIONS OFF)

# Set the project name and language
project(
		rr_qsvt
		VERSION 0.0.1.0
		DESCRIPTION ""
		HOMEPAGE_URL "%%myurl%%"
		LANGUAGES CXX C
)

include(cmake/PreventInSourceBuilds.cmake)
include(ProjectOptions.cmake)

rr_qsvt_setup_options()
rr_qsvt_global_options()
rr_qsvt_local_options()
rr_qsvt_find_dependencies()

# don't know if this should be set globally from here or not...
set(CMAKE_CXX_VISIBILITY_PRESET hidden)

find_package(Git)
if (Git_FOUND)
	message("Git found: ${GIT_EXECUTABLE}")
	execute_process(
			COMMAND ${GIT_EXECUTABLE} log -1 --format=%H
			WORKING_DIRECTORY ${CMAKE_CURRENT_LIST_DIR}
			OUTPUT_VARIABLE GIT_SHA
			OUTPUT_STRIP_TRAILING_WHITESPACE
	)
else ()
	set(GIT_SHA "Unknown" CACHE STRING "SHA this build was generated from")
endif ()
string(SUBSTRING "${GIT_SHA}" 0 8 GIT_SHORT_SHA)

target_compile_features(rr_qsvt_options INTERFACE cxx_std_${CMAKE_CXX_STANDARD})
if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
	target_compile_options(rr_qsvt_options INTERFACE -fmodules-ts)
endif ()

add_library(rr_qsvt::rr_qsvt_options ALIAS rr_qsvt_options)
add_library(rr_qsvt::rr_qsvt_warnings ALIAS rr_qsvt_warnings)

# configure files based on CMake configuration options
add_subdirectory(configured_files)

# Adding the src:
add_subdirectory(src)

# Don't even look at tests if we're not top level
if (NOT PROJECT_IS_TOP_LEVEL)
	return()
endif ()

# Adding the tests:
if (BUILD_TESTING)
	include(CTest)
	message(AUTHOR_WARNING "Building Tests")
	add_subdirectory(test)
endif ()

if (CMAKE_SKIP_INSTALL_RULES)
	return()
endif ()

include(cmake/PackageProject.cmake)

rr_qsvt_package_project(
		TARGETS qsvt_bin
		qsp_tools
		qsvt_tools
		quest
		utilities
		rr_qsvt_options
		rr_qsvt_warnings
)

set(CPACK_PACKAGE_FILE_NAME
		"${CMAKE_PROJECT_NAME}-${CMAKE_PROJECT_VERSION}-${GIT_SHORT_SHA}-${CMAKE_SYSTEM_NAME}-${CMAKE_BUILD_TYPE}-${CMAKE_CXX_COMPILER_ID}-${CMAKE_CXX_COMPILER_VERSION}"
)

include(CPack)

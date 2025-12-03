cmake_minimum_required(VERSION 3.28..4.1.0)

# Only set the cxx_standard if it is not set by someone else
if(NOT DEFINED CMAKE_CXX_STANDARD)
	set(CMAKE_CXX_STANDARD 23)
endif()
set(CMAKE_CXX_EXTENSIONS OFF)
cmake_policy(SET CMP0167 NEW)

# Set the project name and language
project(
	quest_qsvt
	VERSION 0.2.0
	DESCRIPTION "QSVT and QSP with QuEST"
	HOMEPAGE_URL "https://github.com/eessmann/quest-qsvt"
	LANGUAGES CXX C Fortran
)

enable_language(Fortran OPTIONAL)

set(CMAKE_INSTALL_RPATH_USE_LINK_PATH ON)
include(cmake/PreventInSourceBuilds.cmake)
include(cmake/CPM.cmake)
include(ProjectOptions.cmake)

quest_qsvt_setup_options()
quest_qsvt_global_options()
quest_qsvt_local_options()
quest_qsvt_find_dependencies()

# don't know if this should be set globally from here or not...
set(CMAKE_CXX_VISIBILITY_PRESET hidden)

find_package(Git)
if(Git_FOUND)
	message("Git found: ${GIT_EXECUTABLE}")
	execute_process(
		COMMAND ${GIT_EXECUTABLE} log -1 --format=%H
		WORKING_DIRECTORY ${CMAKE_CURRENT_LIST_DIR}
		OUTPUT_VARIABLE GIT_SHA
		OUTPUT_STRIP_TRAILING_WHITESPACE
	)
else()
	set(GIT_SHA
			"Unknown"
			CACHE STRING "SHA this build was generated from"
	)
endif()
string(
	SUBSTRING "${GIT_SHA}"
						0
						8
						GIT_SHORT_SHA
)

target_compile_features(quest_qsvt_options INTERFACE cxx_std_${CMAKE_CXX_STANDARD})

add_library(quest_qsvt::quest_qsvt_options ALIAS quest_qsvt_options)
add_library(quest_qsvt::quest_qsvt_warnings ALIAS quest_qsvt_warnings)

# configure files based on CMake configuration options
add_subdirectory(configured_files)
add_subdirectory(extern)

# Adding the src:
add_subdirectory(src)

# Don't even look at tests if we're not top level
if(NOT PROJECT_IS_TOP_LEVEL)
	return()
endif()

# Adding the tests:
if(BUILD_TESTING)
	include(CTest)
	message(AUTHOR_WARNING "Building Tests")
	add_subdirectory(test)
endif()

if(CMAKE_SKIP_INSTALL_RULES)
	return()
endif()

if(quest_qsvt_ENABLE_INSTALL)
	include(cmake/PackageProject.cmake)

	set(quest_qsvt_export_targets
		qsvt_bin
			qsvt_driver
			io_manager
			json_reader
			matrix_reader
			h5_reader
			reader_common
			state_vector_io
		qsp_utils
		qsp_solver
		qsp_tools
		qsvt_tools
		qsvt_c_api
		utilities
		qsvt_config
		convert
		quest_qsvt_options
		quest_qsvt_warnings
		# Dependencies
		fmt-header-only
		spdlog_header_only
	)

	if(TARGET qsvt_fortran_api)
		list(APPEND quest_qsvt_export_targets qsvt_fortran_api)
	endif()

	quest_qsvt_package_project(TARGETS ${quest_qsvt_export_targets})

	set(CPACK_PACKAGE_FILE_NAME
			"${CMAKE_PROJECT_NAME}-${CMAKE_PROJECT_VERSION}-${GIT_SHORT_SHA}-${CMAKE_SYSTEM_NAME}-${CMAKE_BUILD_TYPE}-${CMAKE_CXX_COMPILER_ID}-${CMAKE_CXX_COMPILER_VERSION}"
	)

	include(CPack)
endif()

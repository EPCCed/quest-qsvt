cmake_minimum_required(VERSION 3.28..4.1.0)

set(CMAKE_EXPERIMENTAL_CXX_IMPORT_STD 451f2fe2-a8a2-47c3-bc32-94786d8fc91b)
set(CMAKE_EXPERIMENTAL_EXPORT_PACKAGE_DEPENDENCIES 1942b4fa-b2c5-4546-9385-83f254070067)
set(CMAKE_EXPERIMENTAL_MAPPED_PACKAGE_INFO ababa1b5-7099-495f-a9cd-e22d38f274f2)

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
	LANGUAGES CXX C
)

set(CMAKE_CXX_MODULE_STD ON)

include(GNUInstallDirs)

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
	set(CPACK_PACKAGE_FILE_NAME
			"${CMAKE_PROJECT_NAME}-${CMAKE_PROJECT_VERSION}-${GIT_SHORT_SHA}-${CMAKE_SYSTEM_NAME}-${CMAKE_BUILD_TYPE}-${CMAKE_CXX_COMPILER_ID}-${CMAKE_CXX_COMPILER_VERSION}"
	)

	install(
		TARGETS
			qsvt_bin
			hadamard_test_bin
		RUNTIME DESTINATION
			"${CMAKE_INSTALL_BINDIR}"
	)

	install(
		FILES
			"${CMAKE_CURRENT_SOURCE_DIR}/data/pennylane/inverse/inverse.h5"
		DESTINATION
			"${CMAKE_INSTALL_DATADIR}/quest_qsvt/pennylane/inverse"
	)

	include(CPack)
endif()

cmake_minimum_required(VERSION 3.28..4.1.0)

# Only set the cxx_standard if it is not set by someone else
if(NOT DEFINED CMAKE_CXX_STANDARD)
	set(CMAKE_CXX_STANDARD 23)
endif()
set(CMAKE_CXX_EXTENSIONS OFF)
# This project has no C++ module sources. Avoid injecting compiler module flags
# into ordinary translation units through CMake's automatic dependency scan.
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
if(POLICY CMP0167)
	cmake_policy(SET CMP0167 NEW)
endif()
set(CMAKE_C_STANDARD 23)

# Set the project name and language
project(
	quest_qsvt
	VERSION 0.4.0
	DESCRIPTION "QSVT and QSP with QuEST"
	HOMEPAGE_URL "https://github.com/eessmann/quest-qsvt"
	LANGUAGES CXX C
)

include(GNUInstallDirs)

set(CMAKE_INSTALL_RPATH_USE_LINK_PATH ON)
include(cmake/PreventInSourceBuilds.cmake)
include(ProjectOptions.cmake)

quest_qsvt_setup_options()
quest_qsvt_global_options()
quest_qsvt_local_options()
quest_qsvt_find_dependencies()

# Limit concurrent compilation of template-heavy QSP pipeline and test TUs.
if(CMAKE_GENERATOR MATCHES "Ninja")
	set_property(
		GLOBAL APPEND PROPERTY JOB_POOLS
			"quest_qsvt_heavy_compile=${quest_qsvt_TEMPLATE_TEST_COMPILE_JOBS}"
	)
endif()

if(quest_qsvt_ENABLE_SPLIT_DWARF AND NOT APPLE)
	add_compile_options(
		"$<$<AND:$<CONFIG:Debug,RelWithDebInfo>,$<COMPILE_LANG_AND_ID:CXX,GNU,Clang>>:-gsplit-dwarf>"
		"$<$<AND:$<CONFIG:Debug,RelWithDebInfo>,$<COMPILE_LANG_AND_ID:C,GNU,Clang>>:-gsplit-dwarf>"
	)
endif()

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

# Adding the src:
add_subdirectory(src)

# Public targets now exist, so Doxygen can receive their configured public
# header sets rather than scanning broad source roots.
if(quest_qsvt_ENABLE_DOCS)
	include(cmake/Doxygen.cmake)
	quest_qsvt_enable_doxygen("awesome")
endif()

# Don't even look at tests or examples if we're not top level
if(NOT PROJECT_IS_TOP_LEVEL)
	return()
endif()

option(quest_qsvt_BUILD_EXAMPLES "Build the example programs in docs/examples" OFF)
if(quest_qsvt_BUILD_EXAMPLES)
	add_subdirectory(docs/examples)
endif()

# Adding the tests:
include(CTest)
if(BUILD_TESTING)
	add_subdirectory(test)
endif()

if(CMAKE_SKIP_INSTALL_RULES)
	return()
endif()

if(quest_qsvt_ENABLE_INSTALL)
	set(CPACK_PACKAGE_FILE_NAME
			"${CMAKE_PROJECT_NAME}-${CMAKE_PROJECT_VERSION}-${GIT_SHORT_SHA}-${CMAKE_SYSTEM_NAME}-${CMAKE_BUILD_TYPE}-${CMAKE_CXX_COMPILER_ID}-${CMAKE_CXX_COMPILER_VERSION}"
	)
	include(cmake/PackageProject.cmake)
	set(quest_qsvt_package_targets
		quest_qsvt_options
		quest_qsvt_warnings
		qsvt_config
		utilities
		intervals
		qsp_phase_conventions
		qsp_utils
		qsp_solver
		qsvt_circuit_core
		qsvt_transforms
		qsvt_analysis
		qsvt_tools
	)
	if(quest_qsvt_ENABLE_QUEST)
		list(APPEND quest_qsvt_package_targets
			qsvt_quest_executor
			qsvt_quest_diagnostics
			qsvt_hadamard
		)
	endif()
	# Pre-1.0 minor releases may contain documented source migrations. Do not
	# advertise 0.4 as a compatible implementation of a consumer's 0.3 request.
	quest_qsvt_package_project(
		TARGETS ${quest_qsvt_package_targets}
		COMPATIBILITY SameMinorVersion
	)

	if(quest_qsvt_ENABLE_QUEST)
		install(
			TARGETS
				qsvt_bin
				hadamard_test_bin
			RUNTIME DESTINATION
				"${CMAKE_INSTALL_BINDIR}"
		)
	endif()

	install(
		FILES
			"${CMAKE_CURRENT_SOURCE_DIR}/data/pennylane/inverse/inverse.h5"
		DESTINATION
			"${CMAKE_INSTALL_DATADIR}/quest_qsvt/pennylane/inverse"
	)

	include(CPack)
endif()

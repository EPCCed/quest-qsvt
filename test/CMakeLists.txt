find_package(Catch2 3.8 CONFIG REQUIRED)
include(Catch)

if(quest_qsvt_REDUCE_DEBUG_INFO)
	add_compile_options(
		"$<$<AND:$<CONFIG:Debug,RelWithDebInfo>,$<COMPILE_LANG_AND_ID:CXX,GNU>>:-g1>"
		"$<$<AND:$<CONFIG:Debug,RelWithDebInfo>,$<COMPILE_LANG_AND_ID:CXX,Clang,AppleClang>>:-gline-tables-only>"
	)
endif()

# Header-only helpers shared by every suite (temporary directories, random
# data, oracle fixtures).
add_library(quest_test_support INTERFACE)
target_include_directories(quest_test_support INTERFACE support)
target_link_libraries(quest_test_support INTERFACE Eigen3::Eigen glaze::glaze)

if(quest_qsvt_ENABLE_QUEST)
	# Catch2 main that initializes and finalizes the QuEST environment.
	add_library(quest_test_main OBJECT quest_catch_main.cpp)
	target_link_libraries(quest_test_main PUBLIC QuEST::QuEST Catch2::Catch2)
	if(MPI_FOUND)
		target_link_libraries(quest_test_main PUBLIC MPI::MPI_CXX)
	endif()
endif()

# quest_qsvt_add_test(<name> SOURCES <file>... [LIBRARIES <target>...]
#                     [QUEST] [HEAVY])
#
# Builds one Catch2 test program and registers its test cases with CTest.
# QUEST links the QuEST-environment main; HEAVY places the template-heavy
# translation units in the shared bounded compile pool.
function(quest_qsvt_add_test name)
	cmake_parse_arguments(PARSE_ARGV 1 arg "QUEST;HEAVY" "" "SOURCES;LIBRARIES")
	add_executable(${name} ${arg_SOURCES})
	if(arg_QUEST)
		set(main quest_test_main)
	else()
		set(main Catch2::Catch2WithMain)
	endif()
	target_link_libraries(
		${name}
		PRIVATE quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
				quest_test_support ${main} ${arg_LIBRARIES}
	)
	if(arg_HEAVY AND CMAKE_GENERATOR MATCHES "Ninja")
		set_property(TARGET ${name} PROPERTY JOB_POOL_COMPILE quest_qsvt_heavy_compile)
	endif()
	catch_discover_tests(${name} TEST_PREFIX "${name}." DISCOVERY_MODE PRE_TEST)
endfunction()

add_subdirectory(utils)
add_subdirectory(intervals)
add_subdirectory(qsp_tools)
add_subdirectory(qsvt_tools)
if(quest_qsvt_ENABLE_QUEST)
	add_subdirectory(driver)
endif()

option(quest_qsvt_ENABLE_IO_TESTS "Build the HDF5 and JSON reader tests" OFF)
if(quest_qsvt_ENABLE_IO_TESTS)
	add_subdirectory(io)
endif()

# Maintainer targets that regenerate committed test and catalog data.
find_package(Python3 3.12 COMPONENTS Interpreter)
if(Python3_FOUND)
	add_custom_target(
		qsp_oracle_regen
		COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/data/gen_qsp_oracles.py"
		WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
		COMMENT "Regenerating committed QSP oracle fixtures"
		VERBATIM
	)
	add_custom_target(
		pennylane_inverse_catalog_regen
		COMMAND
			"${Python3_EXECUTABLE}"
			"${CMAKE_CURRENT_SOURCE_DIR}/data/gen_pennylane_inverse_catalog.py"
		WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
		COMMENT "Regenerating the Pennylane inverse catalog from inverse.h5"
		VERBATIM
	)
endif()

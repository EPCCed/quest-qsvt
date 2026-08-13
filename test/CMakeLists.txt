cmake_minimum_required(VERSION 3.30)

project(CmakeConfigPackageTests LANGUAGES CXX)

# ---- Test as standalone project the exported config package ----

if(PROJECT_IS_TOP_LEVEL OR TEST_INSTALLED_VERSION)
	enable_testing()

	find_package(quest_qsvt CONFIG REQUIRED) # for intro, project_options, ...

	if(NOT TARGET quest_qsvt_options)
		message(FATAL_ERROR "Required config package not found!")
		return() # be strictly paranoid for Template Janitor github action! CK
	endif()
endif()

# ---- Dependencies ----
find_package(
	Catch2
	3
	CONFIG
	REQUIRED
)

include(Catch)

set(QUEST_QSVT_VENV_DIR "${CMAKE_SOURCE_DIR}/.venv")
set(Python3_FIND_VIRTUALENV FIRST)

if(WIN32)
	set(_quest_qsvt_venv_python_candidates
		"${QUEST_QSVT_VENV_DIR}/Scripts/python.exe"
		"${QUEST_QSVT_VENV_DIR}/python.exe"
	)
else()
	set(_quest_qsvt_venv_python_candidates
		"${QUEST_QSVT_VENV_DIR}/bin/python"
	)
endif()

foreach(_quest_qsvt_venv_python IN LISTS _quest_qsvt_venv_python_candidates)
	if(EXISTS "${_quest_qsvt_venv_python}")
		set(ENV{VIRTUAL_ENV} "${QUEST_QSVT_VENV_DIR}")
		set(Python3_EXECUTABLE "${_quest_qsvt_venv_python}" CACHE FILEPATH
			"Preferred Python interpreter for quest_qsvt" FORCE)
		break()
	endif()
endforeach()

find_package(
	Python3
	COMPONENTS Interpreter
	REQUIRED
)

if(quest_qsvt_ENABLE_INSTALL AND NOT CMAKE_SKIP_INSTALL_RULES)
	add_test(
		NAME package.version_0_4_respects_minor_source_compatibility
		COMMAND "${CMAKE_COMMAND}"
			-D "VERSION_FILE=${CMAKE_BINARY_DIR}/quest_qsvtConfigVersion.cmake"
			-P "${CMAKE_CURRENT_SOURCE_DIR}/check_package_version_compatibility.cmake"
	)
endif()
find_program(UV_EXECUTABLE NAMES uv)
if(UV_EXECUTABLE)
	set(UV_CACHE_DIR "${CMAKE_BINARY_DIR}/.cache/uv")
	set(UV_PROJECT_RUN_COMMAND
		${CMAKE_COMMAND} -E env UV_CACHE_DIR=${UV_CACHE_DIR}
		${UV_EXECUTABLE} run --project "${CMAKE_SOURCE_DIR}" --locked
	)
	set(PYTHON_TOOL_RUN_COMMAND ${UV_PROJECT_RUN_COMMAND} python)
	add_test(
		NAME tooling.uv_project_dependencies.available_from_build_directory
		COMMAND ${UV_PROJECT_RUN_COMMAND} python -c "import h5py, numpy, scipy"
	)
	set_tests_properties(
		tooling.uv_project_dependencies.available_from_build_directory
		PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
	)
else()
	set(PYTHON_TOOL_RUN_COMMAND ${Python3_EXECUTABLE})
endif()

# Provide a simple smoke test to make sure that the CLI works and can display a --help message add_test(NAME
# cli.has_help COMMAND intro --help)

if(quest_qsvt_ENABLE_QUEST)
add_library(quest_test_runner EXCLUDE_FROM_ALL )
target_sources(quest_test_runner PRIVATE catch_main.cpp)
target_link_libraries(quest_test_runner PUBLIC QuEST::QuEST)
target_link_libraries(quest_test_runner PUBLIC Catch2::Catch2)
if(MPI_FOUND)
	target_link_libraries(quest_test_runner PUBLIC MPI::MPI_CXX)
endif()
endif()

add_library(quest_test_support INTERFACE)
add_library(quest_qsvt::quest_test_support ALIAS quest_test_support)
target_link_libraries(quest_test_support INTERFACE Boost::uuid)
target_sources(
	quest_test_support
	INTERFACE
		FILE_SET test_support_headers
		TYPE HEADERS
		BASE_DIRS support
		FILES support/test_helpers.hpp support/qsp_oracles.hpp
)

add_executable(unit_tests_temp_directory support/unit_tests_temp_directory.cpp)
target_link_libraries(
	unit_tests_temp_directory
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					quest_qsvt::quest_test_support
					Eigen3::Eigen
)
catch_discover_tests(
	unit_tests_temp_directory
	TEST_PREFIX
	"unittests.temp_directory."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.temp_directory."
	OUTPUT_SUFFIX
	.xml
)

add_subdirectory(utils)
add_subdirectory(qsp_tools)
add_subdirectory(qsvt_tools)
add_subdirectory(public_headers)
add_subdirectory(documentation)
if(quest_qsvt_ENABLE_INTERVALS)
	add_subdirectory(intervals)
endif()
option(quest_qsvt_ENABLE_IO_TESTS "Enable the file reading unit tests" OFF)

add_custom_target(test_fixtures)
if(quest_qsvt_ENABLE_QUEST)
set(TEST_FIXTURE_DIR "${CMAKE_CURRENT_BINARY_DIR}/fixtures")
set(CLI_FIXTURE_DIR "${TEST_FIXTURE_DIR}/cli")
set(COMMITTED_CLI_FIXTURE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/data/cli")
if(EXISTS "${COMMITTED_CLI_FIXTURE_DIR}/half_x.json"
		AND EXISTS "${COMMITTED_CLI_FIXTURE_DIR}/basis_2_0.h5"
		AND EXISTS "${COMMITTED_CLI_FIXTURE_DIR}/identity_2.h5")
	set(QSVT_DRIVER_CLI_FIXTURE_DIR "${COMMITTED_CLI_FIXTURE_DIR}")
	add_custom_target(cli_fixtures)
else()
	set(CLI_FIXTURE_OUTPUTS
		"${CLI_FIXTURE_DIR}/half_x.json"
		"${CLI_FIXTURE_DIR}/basis_2_0.h5"
		"${CLI_FIXTURE_DIR}/identity_2.h5"
	)
	add_custom_command(
		OUTPUT ${CLI_FIXTURE_OUTPUTS}
		COMMAND ${CMAKE_COMMAND} -E make_directory "${CLI_FIXTURE_DIR}"
		COMMAND ${PYTHON_TOOL_RUN_COMMAND}
			"${CMAKE_CURRENT_SOURCE_DIR}/data/gen_cli_fixtures.py" "${CLI_FIXTURE_DIR}"
		DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/data/gen_cli_fixtures.py"
		COMMENT "Generating CLI test fixtures"
		VERBATIM
	)
	add_custom_target(cli_fixtures ALL DEPENDS ${CLI_FIXTURE_OUTPUTS})
	set(QSVT_DRIVER_CLI_FIXTURE_DIR "${CLI_FIXTURE_DIR}")
endif()
set(QSVT_DRIVER_CLI_FIXTURE_DIR "${QSVT_DRIVER_CLI_FIXTURE_DIR}" CACHE INTERNAL
	"Directory containing CLI driver fixtures")

add_dependencies(test_fixtures cli_fixtures)
add_subdirectory(driver)

add_test(
	NAME install_tree.includes_pennylane_inverse_dataset
	COMMAND
		${PYTHON_TOOL_RUN_COMMAND}
		${CMAKE_CURRENT_SOURCE_DIR}/data/check_installed_data.py
		--build-dir ${CMAKE_BINARY_DIR}
		--prefix ${CMAKE_CURRENT_BINARY_DIR}/install-check
		--libdir ${CMAKE_INSTALL_LIBDIR}
		--autodiff-consumer-source
			${CMAKE_CURRENT_SOURCE_DIR}/install/autodiff_consumer
)
endif()

if(quest_qsvt_ENABLE_IO_TESTS)
	set(TEST_FIXTURE_DIR "${CMAKE_CURRENT_BINARY_DIR}/fixtures")
	# Where compiled tests will look for fixtures
	# ---- H5 fixtures (single stamp output)
	set(H5_STAMP "${TEST_FIXTURE_DIR}/h5.stamp")
	add_custom_command(
		OUTPUT "${H5_STAMP}"
		COMMAND ${CMAKE_COMMAND} -E make_directory "${TEST_FIXTURE_DIR}"
		COMMAND ${PYTHON_TOOL_RUN_COMMAND}
			"${CMAKE_CURRENT_SOURCE_DIR}/data/gen_h5_fixtures.py" "${TEST_FIXTURE_DIR}"
		COMMAND ${CMAKE_COMMAND} -E touch "${H5_STAMP}"
		DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/data/gen_h5_fixtures.py"
		COMMENT "Generating HDF5 test fixtures"
		VERBATIM
	)
	add_custom_target(h5_fixtures ALL DEPENDS "${H5_STAMP}")

	# Meta target both tests depend on
	add_dependencies(test_fixtures h5_fixtures)

	add_subdirectory(io)
endif()

if(quest_qsvt_ENABLE_QUEST)
add_executable(quest_test)
target_sources(quest_test PRIVATE quest_test.cpp)
target_link_libraries(quest_test PRIVATE quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options QuEST::QuEST)
target_link_libraries(quest_test PRIVATE range-v3::range-v3)
target_link_libraries(quest_test PRIVATE fmt::fmt-header-only)
target_link_libraries(quest_test PRIVATE spdlog::spdlog_header_only)
target_link_libraries(quest_test PRIVATE Eigen3::Eigen)
if(MPI_FOUND)
	target_link_libraries(quest_test PRIVATE MPI::MPI_CXX)
endif()
endif()

add_executable(poly_examples EXCLUDE_FROM_ALL)
target_sources(poly_examples PRIVATE poly_examples.cpp)
target_link_libraries(
	poly_examples
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Eigen3::Eigen
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					range-v3::range-v3
					quest_qsvt::utilities
					quest_qsvt::qsp_tools
					quest_qsvt::qsvt_config
)

add_executable(json_tests EXCLUDE_FROM_ALL)
target_sources(json_tests PRIVATE json_test.cpp)
target_link_libraries(
	json_tests
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Eigen3::Eigen
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					range-v3::range-v3
					quest_qsvt::qsvt_config
					glaze::glaze
					quest_qsvt::quest_test_support
					json_reader
)

if(UV_EXECUTABLE)
	add_custom_target(
		qsp_oracle_validate
		COMMAND
			${UV_PROJECT_RUN_COMMAND}
			--extra qsp-oracles python
			${CMAKE_CURRENT_SOURCE_DIR}/data/check_qsp_oracles.py
		WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
		COMMENT "Validating committed QSP oracle fixtures with project-managed uv dependencies"
		VERBATIM
	)

	add_custom_target(
		qsp_oracle_regen
		COMMAND
			${UV_PROJECT_RUN_COMMAND}
			--extra qsp-oracles python
			${CMAKE_CURRENT_SOURCE_DIR}/data/gen_qsp_oracles.py
		WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
		COMMENT "Regenerating committed QSP oracle fixtures with project-managed uv dependencies"
		VERBATIM
	)
endif()

find_program(H5LS_EXECUTABLE NAMES h5ls)
find_program(H5DUMP_EXECUTABLE NAMES h5dump)
if(H5LS_EXECUTABLE AND H5DUMP_EXECUTABLE)
	set(PENNYLANE_CATALOG_PYTHON_COMMAND ${Python3_EXECUTABLE})
else()
	set(PENNYLANE_CATALOG_PYTHON_COMMAND ${PYTHON_TOOL_RUN_COMMAND})
endif()

add_custom_target(
	pennylane_inverse_catalog_validate
	COMMAND
		${PENNYLANE_CATALOG_PYTHON_COMMAND}
		${CMAKE_CURRENT_SOURCE_DIR}/data/check_pennylane_inverse_catalog.py
	WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
	COMMENT "Validating committed Pennylane inverse catalog against inverse.h5"
	VERBATIM
)

add_custom_target(
	pennylane_inverse_catalog_regen
	COMMAND
		${PENNYLANE_CATALOG_PYTHON_COMMAND}
		${CMAKE_CURRENT_SOURCE_DIR}/data/gen_pennylane_inverse_catalog.py
	WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
	COMMENT "Regenerating committed Pennylane inverse catalog from inverse.h5"
	VERBATIM
)

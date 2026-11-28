cmake_minimum_required(VERSION 3.28)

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
	3.8
	CONFIG
	REQUIRED
)

include(Catch)

option(
	quest_qsvt_ENABLE_CAMPAIGN_TESTS
	"Build and register developer campaign contract tests"
	OFF
)

if(quest_qsvt_REDUCE_DEBUG_INFO)
	add_compile_options(
		"$<$<AND:$<CONFIG:Debug,RelWithDebInfo>,$<COMPILE_LANG_AND_ID:CXX,GNU>>:-g1>"
		"$<$<AND:$<CONFIG:Debug,RelWithDebInfo>,$<COMPILE_LANG_AND_ID:CXX,Clang,AppleClang>>:-gline-tables-only>"
	)
endif()

find_package(
	Python3 3.12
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
add_test(
	NAME tooling.python_dependencies.available_from_build_directory
	COMMAND "${Python3_EXECUTABLE}" -c "import h5py, numpy, scipy"
)
set_tests_properties(
	tooling.python_dependencies.available_from_build_directory
	PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
)
add_test(
	NAME tooling.oracle_comparison
	COMMAND "${Python3_EXECUTABLE}"
		"${CMAKE_CURRENT_SOURCE_DIR}/data/test_oracle_comparison.py"
)
add_test(
	NAME tooling.inverse_catalog_formatter
	COMMAND "${Python3_EXECUTABLE}"
		"${CMAKE_CURRENT_SOURCE_DIR}/data/test_inverse_catalog_formatter.py"
)

if(quest_qsvt_ENABLE_CAMPAIGN_TESTS)
	add_test(
		NAME tooling.nlft_dependency_provenance
		COMMAND "${Python3_EXECUTABLE}" -m unittest test_dependency_provenance.py
	)
	set_tests_properties(
		tooling.nlft_dependency_provenance
		PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/qsp_tools/benchmarks"
	)
	add_test(
		NAME tooling.nlft_native_build_contract
		COMMAND "${Python3_EXECUTABLE}" -m unittest
			test_native_build_contract.py test_materialize_native_build_stamp.py
	)
	set_tests_properties(
		tooling.nlft_native_build_contract
		PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/qsp_tools/benchmarks"
	)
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
target_link_libraries(quest_test_support INTERFACE Boost::headers)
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
		COMMAND "${Python3_EXECUTABLE}"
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
endif()

if(quest_qsvt_ENABLE_INSTALL AND NOT CMAKE_SKIP_INSTALL_RULES)
	add_test(
		NAME install_tree.data_validator
		COMMAND "${Python3_EXECUTABLE}"
			"${CMAKE_CURRENT_SOURCE_DIR}/data/test_installed_data_contract.py"
	)
	if(quest_qsvt_ENABLE_QUEST)
		set(_quest_qsvt_installed_consumer
			"${CMAKE_CURRENT_SOURCE_DIR}/install/quest_executor_consumer")
	else()
		set(_quest_qsvt_installed_consumer
			"${CMAKE_CURRENT_SOURCE_DIR}/install/circuit_core_consumer")
	endif()
	add_test(
		NAME install_tree.consumer_and_data_contract
		COMMAND
			"${Python3_EXECUTABLE}"
			${CMAKE_CURRENT_SOURCE_DIR}/data/check_installed_data.py
			--build-dir ${CMAKE_BINARY_DIR}
			--prefix ${CMAKE_CURRENT_BINARY_DIR}/install-check
			--cmake-command "${CMAKE_COMMAND}"
			--generator "${CMAKE_GENERATOR}"
			--make-program "${CMAKE_MAKE_PROGRAM}"
			--config "$<CONFIG>"
			--c-compiler "${CMAKE_C_COMPILER}"
			--cxx-compiler "${CMAKE_CXX_COMPILER}"
			--dependency-prefix-path "${CMAKE_PREFIX_PATH}"
			--consumer-source "${_quest_qsvt_installed_consumer}"
			--consumer-source "${CMAKE_CURRENT_SOURCE_DIR}/install/qsp_graph_consumer"
			--consumer-source "${CMAKE_CURRENT_SOURCE_DIR}/install/qsp_fft_consumer"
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
		COMMAND "${Python3_EXECUTABLE}"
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

add_custom_target(
	qsp_oracle_validate
	COMMAND "${Python3_EXECUTABLE}"
		${CMAKE_CURRENT_SOURCE_DIR}/data/check_qsp_oracles.py
	WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
	COMMENT "Validating committed QSP oracle fixtures"
	VERBATIM
)

add_custom_target(
	qsp_oracle_regen
	COMMAND "${Python3_EXECUTABLE}"
		${CMAKE_CURRENT_SOURCE_DIR}/data/gen_qsp_oracles.py
	WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
	COMMENT "Regenerating committed QSP oracle fixtures"
	VERBATIM
)

add_custom_target(
	pennylane_inverse_catalog_validate
	COMMAND
		"${Python3_EXECUTABLE}"
		${CMAKE_CURRENT_SOURCE_DIR}/data/check_pennylane_inverse_catalog.py
	WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
	COMMENT "Validating committed Pennylane inverse catalog against inverse.h5"
	VERBATIM
)

add_custom_target(
	pennylane_inverse_catalog_regen
	COMMAND
		"${Python3_EXECUTABLE}"
		${CMAKE_CURRENT_SOURCE_DIR}/data/gen_pennylane_inverse_catalog.py
	WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
	COMMENT "Regenerating committed Pennylane inverse catalog from inverse.h5"
	VERBATIM
)

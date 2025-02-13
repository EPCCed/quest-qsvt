cmake_minimum_required(VERSION 3.15...3.30)

project(CmakeConfigPackageTests LANGUAGES CXX)

# ---- Test as standalone project the exported config package ----

if (PROJECT_IS_TOP_LEVEL OR TEST_INSTALLED_VERSION)
	enable_testing()

	find_package(rr_qsvt CONFIG REQUIRED) # for intro, project_options, ...

	if (NOT TARGET rr_qsvt_options)
		message(FATAL_ERROR "Required config package not found!")
		return() # be strictly paranoid for Template Janitor github action! CK
	endif ()
endif ()

# ---- Dependencies ----
find_package(Catch2 3 CONFIG REQUIRED)

include(Catch)

# Provide a simple smoke test to make sure that the CLI works and can display a --help message
#add_test(NAME cli.has_help COMMAND intro --help)

# Provide a test to verify that the version being reported from the application
# matches the version given to CMake. This will be important once you package
# your program. Real world shows that this is the kind of simple mistake that is easy
# to make, but also easy to test for.
#add_test(NAME cli.version_matches COMMAND intro --version)
#set_tests_properties(cli.version_matches PROPERTIES PASS_REGULAR_EXPRESSION "${PROJECT_VERSION}")

add_executable(tests)
target_sources(tests PRIVATE tests.cpp)
target_link_libraries(
		tests
		PRIVATE
		rr_qsvt::rr_qsvt_warnings
		rr_qsvt::rr_qsvt_options
		rr_qsvt::qsp_tools
		rr_qsvt::qsvt_tools
		rr_qsvt::quest
		Catch2::Catch2WithMain
)

# automatically discover tests that are defined in catch based test files you can modify the unittests. Set TEST_PREFIX
# to whatever you want, or use different for different binaries
catch_discover_tests(
		tests
		TEST_PREFIX
		"unittests."
		REPORTER
		XML
		OUTPUT_DIR
		.
		OUTPUT_PREFIX
		"unittests."
		OUTPUT_SUFFIX
		.xml
)

add_executable(quest_test)
target_sources(quest_test PRIVATE quest_test.cpp)
target_link_libraries(
		quest_test
		PRIVATE
		rr_qsvt::rr_qsvt_warnings
		rr_qsvt::rr_qsvt_options
		rr_qsvt::quest
)
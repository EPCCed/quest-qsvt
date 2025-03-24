cmake_minimum_required(VERSION 3.30)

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

add_library(quest_test_runner)
target_sources(quest_test_runner PRIVATE catch_main.cpp)
target_link_libraries(quest_test_runner PUBLIC QuEST::QuEST)
target_link_libraries(quest_test_runner PUBLIC Catch2::Catch2)

add_subdirectory(utils)
add_subdirectory(qsp_tools)
add_subdirectory(qsvt_tools)

add_executable(quest_test)
target_sources(quest_test PRIVATE quest_test.cpp)
target_link_libraries(
		quest_test
		PRIVATE
		rr_qsvt::rr_qsvt_warnings
		rr_qsvt::rr_qsvt_options
		QuEST::QuEST
)
target_link_libraries(quest_test PRIVATE fmt::fmt-header-only)
target_link_libraries(quest_test PRIVATE spdlog::spdlog_header_only)
target_link_libraries(quest_test PRIVATE Eigen3::Eigen)


add_executable(fft_test)
target_sources(fft_test PRIVATE fft_test.cpp)
target_link_libraries(
		fft_test
		PRIVATE
		rr_qsvt::rr_qsvt_warnings
		rr_qsvt::rr_qsvt_options
		Catch2::Catch2WithMain
		Eigen3::Eigen
		fmt::fmt-header-only
		spdlog::spdlog_header_only
		rr_qsvt::utilities
		rr_qsvt::qsvt_config
)
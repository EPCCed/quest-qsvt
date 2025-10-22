cmake_minimum_required(VERSION 3.30)

project(CmakeConfigPackageTests LANGUAGES CXX)

# ---- Test as standalone project the exported config package ----

if (PROJECT_IS_TOP_LEVEL OR TEST_INSTALLED_VERSION)
    enable_testing()

    find_package(quest_qsvt CONFIG REQUIRED) # for intro, project_options, ...

    if (NOT TARGET quest_qsvt_options)
        message(FATAL_ERROR "Required config package not found!")
        return() # be strictly paranoid for Template Janitor github action! CK
    endif ()
endif ()

# ---- Dependencies ----
find_package(Catch2 3 CONFIG REQUIRED)

include(Catch)

# Provide a simple smoke test to make sure that the CLI works and can display a --help message
#add_test(NAME cli.has_help COMMAND intro --help)

add_library(quest_test_runner EXCLUDE_FROM_ALL)
target_sources(quest_test_runner PRIVATE catch_main.cpp)
target_link_libraries(quest_test_runner PUBLIC QuEST::QuEST)
target_link_libraries(quest_test_runner PUBLIC Catch2::Catch2)

add_subdirectory(utils)
add_subdirectory(qsp_tools)
add_subdirectory(qsvt_tools)
option(quest_qsvt_ENABLE_IO_TESTS "Enable the file reading unit tests" OFF)

if (quest_qsvt_ENABLE_IO_TESTS)
    # Python3 for fixture generation
    set(ENV{VIRTUAL_ENV} "${CMAKE_SOURCE_DIR}/.venv")
    ## change the context of the search
    set(Python3_FIND_VIRTUALENV FIRST)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)

    # Where compiled tests will look for fixtures
    set(TEST_FIXTURE_DIR "${CMAKE_CURRENT_BINARY_DIR}/fixtures")

    # ---- NPZ fixtures (single stamp output)
    set(NPZ_STAMP "${TEST_FIXTURE_DIR}/npz.stamp")
    add_custom_command(
            OUTPUT "${NPZ_STAMP}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${TEST_FIXTURE_DIR}"
            COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/data/gen_npz_fixtures.py" "${TEST_FIXTURE_DIR}"
            COMMAND ${CMAKE_COMMAND} -E touch "${NPZ_STAMP}"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/data/gen_npz_fixtures.py"
            COMMENT "Generating NPZ test fixtures"
            VERBATIM
    )
    add_custom_target(npz_fixtures ALL DEPENDS "${NPZ_STAMP}")

    # ---- H5 fixtures (single stamp output)
    set(H5_STAMP "${TEST_FIXTURE_DIR}/h5.stamp")
    add_custom_command(
            OUTPUT "${H5_STAMP}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${TEST_FIXTURE_DIR}"
            COMMAND ${Python3_EXECUTABLE} "${CMAKE_CURRENT_SOURCE_DIR}/data/gen_h5_fixtures.py" "${TEST_FIXTURE_DIR}"
            COMMAND ${CMAKE_COMMAND} -E touch "${H5_STAMP}"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/data/gen_h5_fixtures.py"
            COMMENT "Generating HDF5 test fixtures"
            VERBATIM
    )
    add_custom_target(h5_fixtures ALL DEPENDS "${H5_STAMP}")

    # Meta target both tests depend on
    add_custom_target(test_fixtures DEPENDS npz_fixtures h5_fixtures)

    add_subdirectory(io)
endif ()

add_executable(quest_test)
target_sources(quest_test PRIVATE quest_test.cpp)
target_link_libraries(
        quest_test
        PRIVATE
        quest_qsvt::quest_qsvt_warnings
        quest_qsvt::quest_qsvt_options
        QuEST::QuEST
)
target_link_libraries(quest_test PRIVATE range-v3::range-v3)
target_link_libraries(quest_test PRIVATE fmt::fmt-header-only)
target_link_libraries(quest_test PRIVATE spdlog::spdlog_header_only)
target_link_libraries(quest_test PRIVATE Eigen3::Eigen)


add_executable(fft_test EXCLUDE_FROM_ALL)
target_sources(fft_test PRIVATE fft_test.cpp)
target_link_libraries(
        fft_test
        PRIVATE
        quest_qsvt::quest_qsvt_warnings
        quest_qsvt::quest_qsvt_options
        Catch2::Catch2WithMain
        Eigen3::Eigen
        fmt::fmt-header-only
        spdlog::spdlog_header_only
        range-v3::range-v3
        quest_qsvt::utilities
        quest_qsvt::qsvt_config
)

add_executable(poly_examples EXCLUDE_FROM_ALL)
target_sources(poly_examples PRIVATE poly_examples.cpp)
target_link_libraries(
        poly_examples
        PRIVATE
        quest_qsvt::quest_qsvt_warnings
        quest_qsvt::quest_qsvt_options
        Eigen3::Eigen
        fmt::fmt-header-only
        spdlog::spdlog_header_only
        range-v3::range-v3
        quest_qsvt::utilities
        quest_qsvt::qsp_tools
        quest_qsvt::qsvt_config
)

add_executable(numpy_test EXCLUDE_FROM_ALL)
target_sources(numpy_test PRIVATE numpy_test.cpp)
target_link_libraries(
        numpy_test
        PRIVATE
        quest_qsvt::quest_qsvt_warnings
        quest_qsvt::quest_qsvt_options
        Catch2::Catch2WithMain
        Eigen3::Eigen
        fmt::fmt-header-only
        spdlog::spdlog_header_only
        range-v3::range-v3
        quest_qsvt::utilities
        quest_qsvt::qsvt_config
        quest_qsvt::matrix_loader
        h5pp::h5pp
)
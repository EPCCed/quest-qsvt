# --- Tests (HDF5)
add_executable(unit_tests_h5_loader unit_tests_h5_loader.cpp)
target_link_libraries(unit_tests_h5_loader PRIVATE
        quest_qsvt::quest_qsvt_warnings
        quest_qsvt::quest_qsvt_options
        Catch2::Catch2WithMain
        fmt::fmt-header-only
        spdlog::spdlog_header_only
        Eigen3::Eigen
        range-v3::range-v3
        h5pp::h5pp           # or your HDF5 library target(s)
)
target_link_libraries(unit_tests_h5_loader PRIVATE h5_loader loader_common)
target_compile_definitions(unit_tests_h5_loader PRIVATE H5_FIXTURE_DIR="${TEST_FIXTURE_DIR}")
add_dependencies(unit_tests_h5_loader test_fixtures)


catch_discover_tests(
        unit_tests_h5_loader
        TEST_PREFIX
        "unittests.h5_loader."
        REPORTER
        XML
        OUTPUT_DIR
        .
        OUTPUT_PREFIX
        "unittests.h5_loader."
        OUTPUT_SUFFIX
        .xml
)

add_executable(unit_tests_json_reader unit_tests_json_reader.cpp)
target_link_libraries(unit_tests_json_reader PRIVATE
        quest_qsvt::quest_qsvt_warnings
        quest_qsvt::quest_qsvt_options
        Catch2::Catch2WithMain
        glaze::glaze
        json_reader
)

catch_discover_tests(
        unit_tests_json_reader
        TEST_PREFIX
        "unittests.json_reader."
        REPORTER
        XML
        OUTPUT_DIR
        .
        OUTPUT_PREFIX
        "unittests.json_reader."
        OUTPUT_SUFFIX
        .xml
)

add_executable(unit_tests_state_vector_io unit_tests_state_vector_io.cpp)
target_link_libraries(unit_tests_state_vector_io PRIVATE
        quest_qsvt::quest_qsvt_warnings
        quest_qsvt::quest_qsvt_options
        Catch2::Catch2WithMain
        fmt::fmt-header-only
        spdlog::spdlog_header_only
        Eigen3::Eigen
        h5pp::h5pp
        state_vector_io
)

catch_discover_tests(
        unit_tests_state_vector_io
        TEST_PREFIX
        "unittests.state_vector_io."
        REPORTER
        XML
        OUTPUT_DIR
        .
        OUTPUT_PREFIX
        "unittests.state_vector_io."
        OUTPUT_SUFFIX
        .xml
)

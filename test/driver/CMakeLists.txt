add_executable(unit_tests_qsvt_driver unit_tests_qsvt_driver.cpp)
target_link_libraries(unit_tests_qsvt_driver PRIVATE
        quest_qsvt::quest_qsvt_warnings
        quest_qsvt::quest_qsvt_options
        Catch2::Catch2WithMain
        Eigen3::Eigen
        qsvt_driver
)

catch_discover_tests(
        unit_tests_qsvt_driver
        TEST_PREFIX
        "unittests.qsvt_driver."
        REPORTER
        XML
        OUTPUT_DIR
        .
        OUTPUT_PREFIX
        "unittests.qsvt_driver."
        OUTPUT_SUFFIX
        .xml
)

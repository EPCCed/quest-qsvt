add_executable(unit_tests_utils)
target_sources(unit_tests_utils PRIVATE unit_tests_utils.cpp)
target_link_libraries(
		unit_tests_utils
		PRIVATE
		rr_qsvt::rr_qsvt_warnings
		rr_qsvt::rr_qsvt_options
		Catch2::Catch2WithMain
		Eigen3::Eigen
		fmt::fmt
		spdlog::spdlog
		rr_qsvt::utilities
		rr_qsvt::qsvt_config
)

# automatically discover tests that are defined in catch based test files you can modify the unittests. Set TEST_PREFIX
# to whatever you want, or use different for different binaries
catch_discover_tests(
		unit_tests_utils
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
add_executable(unit_tests_remez)
target_sources(unit_tests_remez PRIVATE unit_tests_remez.cpp)
target_link_libraries(
		unit_tests_remez
		PRIVATE
		quest_qsvt::quest_qsvt_warnings
		quest_qsvt::quest_qsvt_options
		Catch2::Catch2WithMain
		fmt::fmt
		Eigen3::Eigen
		spdlog::spdlog
		range-v3::range-v3
		quest_qsvt::qsvt_config
		quest_qsvt::utilities
		quest_qsvt::qsp_tools
)


# automatically discover tests that are defined in catch based test files you can modify the unittests. Set TEST_PREFIX
# to whatever you want, or use different for different binaries
catch_discover_tests(
		unit_tests_remez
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


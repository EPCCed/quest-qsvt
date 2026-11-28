add_executable(unit_tests_matrix_sqrt)
target_sources(unit_tests_matrix_sqrt PRIVATE matrix_square_root_tests.cpp)
target_link_libraries(
	unit_tests_matrix_sqrt
	PRIVATE
		quest_qsvt::quest_qsvt_warnings
		quest_qsvt::quest_qsvt_options
		Catch2::Catch2WithMain
		quest_qsvt::quest_test_support
		range-v3::range-v3
		Eigen3::Eigen
		fmt::fmt-header-only
		spdlog::spdlog_header_only
		quest_qsvt::transforms
		quest_qsvt::qsvt_config
		quest_qsvt::utilities
)
qsvt_test_pin_runtime_output(unit_tests_matrix_sqrt)
if(CMAKE_GENERATOR MATCHES "Ninja")
	set_property(
		TARGET unit_tests_matrix_sqrt PROPERTY JOB_POOL_COMPILE quest_qsp_template_tests
	)
endif()
catch_discover_tests(
	unit_tests_matrix_sqrt
	TEST_PREFIX "unittests.matrix_sqrt."
	REPORTER XML
	OUTPUT_DIR "${QSVT_TOOLS_TEST_BINARY_DIR}"
	OUTPUT_PREFIX "unittests.matrix_sqrt."
	OUTPUT_SUFFIX .xml
)

add_executable(unit_tests_encoding)
target_sources(
	unit_tests_encoding
	PRIVATE block_encoding_tests.cpp projected_unitary_encoding_tests.cpp
)
target_link_libraries(
	unit_tests_encoding
	PRIVATE
		quest_qsvt::quest_qsvt_warnings
		quest_qsvt::quest_qsvt_options
		Catch2::Catch2WithMain
		range-v3::range-v3
		Eigen3::Eigen
		fmt::fmt-header-only
		spdlog::spdlog_header_only
		quest_qsvt::transforms
		quest_qsvt::utilities
		quest_qsvt::qsvt_config
)
qsvt_test_pin_runtime_output(unit_tests_encoding)
if(CMAKE_GENERATOR MATCHES "Ninja")
	set_property(
		TARGET unit_tests_encoding PROPERTY JOB_POOL_COMPILE quest_qsp_template_tests
	)
endif()
catch_discover_tests(
	unit_tests_encoding
	TEST_PREFIX "unittests.encoding."
	REPORTER XML
	OUTPUT_DIR "${QSVT_TOOLS_TEST_BINARY_DIR}"
	OUTPUT_PREFIX "unittests.encoding."
	OUTPUT_SUFFIX .xml
)

add_executable(unit_tests_matrix_sqrt)
target_sources(unit_tests_matrix_sqrt PRIVATE unit_tests_matrix_sqrt.cpp)
target_link_libraries(
		unit_tests_matrix_sqrt
		PRIVATE
		rr_qsvt::rr_qsvt_warnings
		rr_qsvt::rr_qsvt_options
		Catch2::Catch2WithMain
		Eigen3::Eigen
		spdlog::spdlog
		rr_qsvt::qsvt_tools
		rr_qsvt::qsvt_config
		rr_qsvt::utilities
)


# automatically discover tests that are defined in catch based test files you can modify the unittests. Set TEST_PREFIX
# to whatever you want, or use different for different binaries
catch_discover_tests(
		unit_tests_matrix_sqrt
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

#####################################################################

add_executable(unit_tests_encoding)
target_sources(unit_tests_encoding PRIVATE unit_tests_encoding.cpp)
target_link_libraries(
		unit_tests_encoding
		PRIVATE
		rr_qsvt::rr_qsvt_warnings
		rr_qsvt::rr_qsvt_options
		Catch2::Catch2WithMain
		Eigen3::Eigen
		spdlog::spdlog
		rr_qsvt::qsvt_tools
		rr_qsvt::utilities
		rr_qsvt::qsvt_config
		QuEST::QuEST
)

# automatically discover tests that are defined in catch based test files you can modify the unittests. Set TEST_PREFIX
# to whatever you want, or use different for different binaries
catch_discover_tests(
		unit_tests_encoding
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

#####################################################################


add_executable(unit_tests_qsvt)
target_sources(unit_tests_qsvt PRIVATE unit_tests_qsvt.cpp)
target_link_libraries(
		unit_tests_qsvt
		PRIVATE
		rr_qsvt::rr_qsvt_warnings
		rr_qsvt::rr_qsvt_options
		quest_test_runner
		Eigen3::Eigen
		spdlog::spdlog
		rr_qsvt::qsvt_tools
		rr_qsvt::utilities
		rr_qsvt::qsvt_config
		QuEST::QuEST
)

# automatically discover tests that are defined in catch based test files you can modify the unittests. Set TEST_PREFIX
# to whatever you want, or use different for different binaries
catch_discover_tests(
		unit_tests_qsvt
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


add_executable(unit_tests_pauli)
target_sources(unit_tests_pauli PRIVATE unit_tests_pauli.cpp)
target_link_libraries(
		unit_tests_pauli
		PRIVATE
		rr_qsvt::rr_qsvt_warnings
		rr_qsvt::rr_qsvt_options
		Catch2::Catch2WithMain
		Eigen3::Eigen
		spdlog::spdlog
		rr_qsvt::qsvt_tools
		rr_qsvt::utilities
		rr_qsvt::qsvt_config
		QuEST::QuEST
		OpenMP::OpenMP_CXX
)

# automatically discover tests that are defined in catch based test files you can modify the unittests. Set TEST_PREFIX
# to whatever you want, or use different for different binaries
catch_discover_tests(
		unit_tests_pauli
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

add_executable(unit_tests_compat)
target_sources(unit_tests_compat PRIVATE unit_tests_compatibility.cpp)
target_link_libraries(
		unit_tests_compat
		PRIVATE
		rr_qsvt::rr_qsvt_warnings
		rr_qsvt::rr_qsvt_options
		quest_test_runner
		Eigen3::Eigen
		spdlog::spdlog
		rr_qsvt::qsvt_tools
		rr_qsvt::utilities
		rr_qsvt::qsvt_config
		QuEST::QuEST
		OpenMP::OpenMP_CXX
)

# automatically discover tests that are defined in catch based test files you can modify the unittests. Set TEST_PREFIX
# to whatever you want, or use different for different binaries
catch_discover_tests(
		unit_tests_compat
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
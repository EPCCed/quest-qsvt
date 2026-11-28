add_executable(unit_tests_nlft)
target_sources(
	unit_tests_nlft
	PRIVATE diagnostic_tests.cpp
			inverse_tests.cpp
			public_transform_tests.cpp
			public_transform_float_tests.cpp
			public_transform_long_double_tests.cpp
			test_support.hpp
)
if(quest_qsvt_ENABLE_CAMPAIGN_TESTS)
	target_sources(unit_tests_nlft PRIVATE benchmark_fixture_tests.cpp)
endif()
target_sources(
	unit_tests_nlft
	PRIVATE
		FILE_SET nlft_test_headers
		TYPE HEADERS
		BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/.."
		FILES "${CMAKE_CURRENT_SOURCE_DIR}/../nlft_bench_models.hpp"
			  "${CMAKE_CURRENT_SOURCE_DIR}/../nlft_inverse_benchmark_fixture.hpp"
			  "${CMAKE_CURRENT_SOURCE_DIR}/../random_poly_helpers.hpp"
)
target_link_libraries(
	unit_tests_nlft
	PRIVATE quest_qsvt::quest_qsvt_warnings
			quest_qsvt::quest_qsvt_options
			Catch2::Catch2WithMain
			Eigen3::Eigen
			fmt::fmt-header-only
			spdlog::spdlog_header_only
			range-v3::range-v3
			HPX::hpx
			quest_qsvt::qsvt_config
			quest_qsvt::utilities
			quest_qsvt::qsp_tools
			quest_qsvt::transforms
)
qsp_limit_template_test_compilation(unit_tests_nlft)
set_target_properties(
	unit_tests_nlft
	PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/.."
)
catch_discover_tests(
	unit_tests_nlft
	TEST_PREFIX
	"unittests.nlft."
	REPORTER
	XML
	WORKING_DIRECTORY
	"${CMAKE_CURRENT_BINARY_DIR}/.."
	OUTPUT_DIR
	"${CMAKE_CURRENT_BINARY_DIR}/.."
	OUTPUT_PREFIX
	"unittests.nlft."
	OUTPUT_SUFFIX
	.xml
)

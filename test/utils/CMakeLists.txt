add_executable(unit_tests_utils)
target_sources(unit_tests_utils PRIVATE unit_tests_utils.cpp)
target_link_libraries(
	unit_tests_utils
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					Eigen3::Eigen
					range-v3::range-v3
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					quest_qsvt::utilities
					quest_qsvt::qsvt_config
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

if(quest_qsvt_ENABLE_QUEST)
add_executable(unit_tests_conversion)
target_sources(unit_tests_conversion PRIVATE unit_test_conversion.cpp)
target_link_libraries(
	unit_tests_conversion
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					quest_test_runner
					quest_qsvt::quest_test_support
					Eigen3::Eigen
					range-v3::range-v3
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					quest_qsvt::utilities
					quest_qsvt::qsvt_config
						quest_qsvt::convert
						QuEST::QuEST
	)
if(MPI_FOUND)
	target_link_libraries(unit_tests_conversion PRIVATE MPI::MPI_CXX)
endif()

# automatically discover tests that are defined in catch based test files you can modify the unittests. Set TEST_PREFIX
# to whatever you want, or use different for different binaries
catch_discover_tests(
	unit_tests_conversion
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
endif()

add_executable(unit_test_dct)
target_sources(unit_test_dct PRIVATE unit_test_dct.cpp)
target_link_libraries(
	unit_test_dct
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					quest_qsvt::quest_test_support
					Eigen3::Eigen
					range-v3::range-v3
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					quest_qsvt::utilities
					quest_qsvt::qsvt_config
)

# automatically discover tests that are defined in catch based test files
catch_discover_tests(
	unit_test_dct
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

find_package(CLI11 CONFIG REQUIRED)

add_library(qsp_test_support)
target_sources(
	qsp_test_support
	PUBLIC
		FILE_SET qsp_test_modules
		TYPE CXX_MODULES
		BASE_DIRS .
		FILES critical_test_helpers.ixx
		      poly_norm_test_helpers.ixx
		      random_poly_helpers.ixx
		      chebyshev_test_helpers.ixx
		      nlft_bench_models.ixx
		      nlft_bench_io.ixx
)
target_link_libraries(
	qsp_test_support
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
	PUBLIC Catch2::Catch2
				 Eigen3::Eigen
				 fmt::fmt-header-only
				 spdlog::spdlog_header_only
				 range-v3::range-v3
				 glaze::glaze
				 quest_qsvt::qsvt_config
				 quest_qsvt::utilities
				 quest_qsvt::qsp_tools
)
if(TARGET quest_qsvt::intervals)
	target_link_libraries(qsp_test_support PUBLIC quest_qsvt::intervals)
endif()

add_executable(unit_tests_remez)
target_sources(unit_tests_remez PRIVATE unit_tests_remez.cpp)
target_link_libraries(
	unit_tests_remez
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					Eigen3::Eigen
					fmt::fmt-header-only
					spdlog::spdlog_header_only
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
	"unittests.remez"
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.remez"
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_critical)
target_sources(
	unit_tests_critical
	PRIVATE critical_finder_tests.cpp
	        critical_interval_newton_tests.cpp
)
target_link_libraries(
	unit_tests_critical
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					Eigen3::Eigen
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					range-v3::range-v3
					quest_qsvt::qsvt_config
					quest_qsvt::utilities
					quest_qsvt::qsp_tools
					qsp_test_support
)

# automatically discover tests that are defined in catch based test files you can modify the unittests. Set TEST_PREFIX
# to whatever you want, or use different for different binaries
catch_discover_tests(
	unit_tests_critical
	TEST_PREFIX
	"unittests.critical."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.critical."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_golden_search)
target_sources(unit_tests_golden_search PRIVATE unit_tests_golden_search.cpp)
target_link_libraries(
	unit_tests_golden_search
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					Eigen3::Eigen
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					range-v3::range-v3
					quest_qsvt::qsvt_config
					quest_qsvt::utilities
					quest_qsvt::qsp_tools
)

catch_discover_tests(
	unit_tests_golden_search
	TEST_PREFIX
	"unittests.golden."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.golden."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_qsp_solvers)
target_sources(unit_tests_qsp_solvers PRIVATE unit_tests_qsp_solvers.cpp)
target_link_libraries(
	unit_tests_qsp_solvers
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					Eigen3::Eigen
					fmt::fmt-header-only
					glaze::glaze
					quest_qsvt::json_reader
					quest_qsvt::quest_test_support
					spdlog::spdlog_header_only
					range-v3::range-v3
					quest_qsvt::qsvt_config
					quest_qsvt::utilities
					quest_qsvt::qsp_tools
)

catch_discover_tests(
	unit_tests_qsp_solvers
	TEST_PREFIX
	"unittests.qsp_solvers."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.qsp_solvers."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_poly)
target_sources(
	unit_tests_poly
	PRIVATE unit_tests_poly.cpp
	        poly_disc_norm_tests.cpp
	        poly_interval_norm_tests.cpp
	        poly_laurent_norm_tests.cpp
)
target_link_libraries(
	unit_tests_poly
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Boost::boost
					Catch2::Catch2WithMain
					Eigen3::Eigen
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					range-v3::range-v3
					quest_qsvt::qsvt_config
					quest_qsvt::utilities
					quest_qsvt::qsp_tools
					qsp_test_support
)

catch_discover_tests(
	unit_tests_poly
	TEST_PREFIX
	"unittests.poly."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.poly."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_chebyshev)
target_sources(
	unit_tests_chebyshev
	PRIVATE chebyshev_conversion_tests.cpp
	        chebyshev_eval_tests.cpp
	        chebyshev_roundtrip_tests.cpp
)
target_link_libraries(
	unit_tests_chebyshev
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					Eigen3::Eigen
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					range-v3::range-v3
					quest_qsvt::qsvt_config
					quest_qsvt::utilities
					quest_qsvt::qsp_tools
					qsp_test_support
)

catch_discover_tests(
	unit_tests_chebyshev
	TEST_PREFIX
	"unittests.chebyshev."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.chebyshev."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_nlft)
target_sources(unit_tests_nlft PRIVATE unit_tests_nlft.cpp)
target_link_libraries(
	unit_tests_nlft
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					Eigen3::Eigen
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					range-v3::range-v3
					quest_qsvt::qsvt_config
					quest_qsvt::utilities
					quest_qsvt::qsp_tools
					qsp_test_support
)

catch_discover_tests(
	unit_tests_nlft
	TEST_PREFIX
	"unittests.nlft."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.nlft."
	OUTPUT_SUFFIX
	.xml
)

add_executable(nlft_bench_harness)
target_sources(
	nlft_bench_harness
	PRIVATE nlft_bench_harness.cpp
)
target_link_libraries(
	nlft_bench_harness
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					CLI11::CLI11
					Eigen3::Eigen
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					range-v3::range-v3
					glaze::glaze
					quest_qsvt::qsvt_config
					quest_qsvt::utilities
					quest_qsvt::qsp_tools
					qsp_test_support
)

add_executable(unit_tests_weiss)
target_sources(unit_tests_weiss PRIVATE unit_tests_weiss.cpp)
target_link_libraries(
	unit_tests_weiss
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					quest_qsvt::quest_test_support
					Eigen3::Eigen
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					range-v3::range-v3
					quest_qsvt::qsvt_config
					quest_qsvt::utilities
					quest_qsvt::qsp_tools
					qsp_test_support
)

catch_discover_tests(
	unit_tests_weiss
	TEST_PREFIX
	"unittests.weiss."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.weiss."
	OUTPUT_SUFFIX
	.xml
)

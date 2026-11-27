add_executable(unit_tests_nlft_bench_campaign EXCLUDE_FROM_ALL)
if(quest_qsvt_ENABLE_CAMPAIGN_TESTS)
	set_target_properties(unit_tests_nlft_bench_campaign PROPERTIES EXCLUDE_FROM_ALL FALSE)
endif()

target_sources(
	unit_tests_nlft_bench_campaign
	PRIVATE
		contract_executor_oracle_tests.cpp
		exchange_input_tests.cpp
		rows_lifecycle_process_tests.cpp
		solver_correctness_tests.cpp
		control_response_tests.cpp
		execution_failure_tests.cpp
		test_cases.inc.hpp
		../../nlft_bench_contract_header_check.cpp
		../../nlft_bench_exchange_header_check.cpp
		../../nlft_bench_executor_header_check.cpp
		../../nlft_bench_hash_header_check.cpp
		../../nlft_bench_file_io_header_check.cpp
		../../nlft_bench_input_bundle_header_check.cpp
		../../nlft_bench_measurement_header_check.cpp
		../../nlft_bench_oracle_header_check.cpp
		../../nlft_bench_process_header_check.cpp
		../../nlft_bench_schema_io_header_check.cpp
)

target_sources(
	unit_tests_nlft_bench_campaign
	PRIVATE
		FILE_SET nlft_bench_campaign_test_headers
		TYPE HEADERS
		BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/../.."
		FILES
			"${CMAKE_CURRENT_SOURCE_DIR}/../../nlft_bench_campaign.hpp"
			"${CMAKE_CURRENT_SOURCE_DIR}/../../nlft_bench_contract.hpp"
			"${CMAKE_CURRENT_SOURCE_DIR}/../../nlft_bench_exchange.hpp"
			"${CMAKE_CURRENT_SOURCE_DIR}/../../nlft_bench_executor.hpp"
			"${CMAKE_CURRENT_SOURCE_DIR}/../../nlft_bench_hash.hpp"
			"${CMAKE_CURRENT_SOURCE_DIR}/../../nlft_bench_file_io.hpp"
			"${CMAKE_CURRENT_SOURCE_DIR}/../../nlft_bench_input_bundle.hpp"
			"${CMAKE_CURRENT_SOURCE_DIR}/../../nlft_bench_measurement.hpp"
			"${CMAKE_CURRENT_SOURCE_DIR}/../../nlft_bench_oracle.hpp"
			"${CMAKE_CURRENT_SOURCE_DIR}/../../nlft_bench_process.hpp"
			"${CMAKE_CURRENT_SOURCE_DIR}/../../nlft_bench_models.hpp"
			"${CMAKE_CURRENT_SOURCE_DIR}/../../nlft_bench_io.hpp"
)

# The campaign uses the header-only GQSVT control-admission value but remains a
# native QSP/NLFT build. Expose that one public header without inheriting the
# QSVT transform target's unrelated OpenMP compile route.
target_sources(
	unit_tests_nlft_bench_campaign
	PRIVATE
		FILE_SET qsvt_control_admission_header
		TYPE HEADERS
		BASE_DIRS "${CMAKE_SOURCE_DIR}/src/qsvt_tools/include"
		FILES "${CMAKE_SOURCE_DIR}/src/qsvt_tools/include/gqsvt_controls.hpp"
)

target_link_libraries(
	unit_tests_nlft_bench_campaign
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					quest_qsvt::quest_test_support
					Eigen3::Eigen
					fmt::fmt-header-only
					spdlog::spdlog_header_only
					range-v3::range-v3
					glaze::glaze
					HPX::hpx
					quest_qsvt::qsvt_config
					quest_qsvt::utilities
					quest_qsvt::qsp_tools
)

target_compile_definitions(
	unit_tests_nlft_bench_campaign
	PRIVATE "QUEST_QSVT_BENCH_HPX_VERSION=\"${HPX_VERSION_STRING}\""
)

qsp_limit_template_test_compilation(unit_tests_nlft_bench_campaign)

set_target_properties(
	unit_tests_nlft_bench_campaign
	PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/../.."
)

if(quest_qsvt_ENABLE_CAMPAIGN_TESTS)
	catch_discover_tests(
		unit_tests_nlft_bench_campaign
		TEST_PREFIX
		"unittests.nlft_bench_campaign."
		REPORTER
		XML
		WORKING_DIRECTORY
		"${CMAKE_CURRENT_BINARY_DIR}/../.."
		OUTPUT_DIR
		"${CMAKE_CURRENT_BINARY_DIR}/../.."
		OUTPUT_PREFIX
		"unittests.nlft_bench_campaign."
		OUTPUT_SUFFIX
		.xml
	)
endif()

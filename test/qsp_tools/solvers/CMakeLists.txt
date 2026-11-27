get_filename_component(qsp_solvers_test_binary_dir
	"${CMAKE_CURRENT_BINARY_DIR}" DIRECTORY)

add_executable(unit_tests_approximation_review barycentric_mapping_tests.cpp)
target_link_libraries(unit_tests_approximation_review
	PRIVATE quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
		Catch2::Catch2WithMain qsp_solver qsp_utils)
qsp_limit_template_test_compilation(unit_tests_approximation_review)
catch_discover_tests(unit_tests_approximation_review
	TEST_PREFIX "unittests.approximation_review.")

add_executable(qsp_barycentric_mapping_outputs EXCLUDE_FROM_ALL
	barycentric_mapping_outputs.cpp)
target_link_libraries(qsp_barycentric_mapping_outputs
	PRIVATE quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options qsp_utils)
qsp_limit_template_test_compilation(qsp_barycentric_mapping_outputs)

add_executable(unit_tests_approximation_retention
	certified_remez_retention_sequenced_tests.cpp
	certified_remez_retention_scheduled_tests.cpp
	operator_only_composition_tests.cpp)
target_link_libraries(unit_tests_approximation_retention
	PRIVATE quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
		Catch2::Catch2WithMain qsp_solver qsp_utils)
qsp_limit_template_test_compilation(unit_tests_approximation_retention)
catch_discover_tests(unit_tests_approximation_retention
	TEST_PREFIX "unittests.approximation_retention.")

add_executable(unit_tests_approximation_barycentric)
target_sources(unit_tests_approximation_barycentric
	PRIVATE barycentric_construction_tests.cpp barycentric_retention_tests.cpp
		barycentric_boundary_tests.cpp barycentric_synthesis_tests.cpp)
target_link_libraries(unit_tests_approximation_barycentric
	PRIVATE quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
		Catch2::Catch2WithMain qsp_solver qsp_utils)
qsp_limit_template_test_compilation(unit_tests_approximation_barycentric)
catch_discover_tests(unit_tests_approximation_barycentric
	TEST_PREFIX "unittests.approximation_barycentric.")

# Focused actual production outputs for the independent Wolfram worksheet.
add_executable(qsp_barycentric_outputs EXCLUDE_FROM_ALL barycentric_actual_output.cpp)
target_link_libraries(qsp_barycentric_outputs
	PRIVATE quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options qsp_utils)
qsp_limit_template_test_compilation(qsp_barycentric_outputs)

add_executable(unit_tests_qsp_solvers)
target_sources(
	unit_tests_qsp_solvers
	PRIVATE
		approximation_composition_tests.cpp
		classic_oracle_tests.cpp
		classic_pipeline_tests.cpp
		classic_request_test_support.cpp
		contractivity_structure_tests.cpp
		control_catalog_tests.cpp
		control_lifetime_zero_tests.cpp
		control_pipeline_tests.cpp
		control_request_test_support.cpp
		convention_error_promotion_tests.cpp
		convention_oracle_tests.cpp
		function_admission_retention_tests.cpp
		function_admitted_reuse_tests.cpp
		function_retention_policy_tests.cpp
		function_retention_tests.cpp
		inverse_catalog_resource_tests.cpp
		inverse_request_test_support.cpp
		lowering_norm_resource_tests.cpp
		phase_certificate_evidence_tests.cpp
		pipeline_validation_tests.cpp
		preparation_resource_tests.cpp
		public_contract_tests.cpp
		reflection_completion_evidence_tests.cpp
		remez_request_evidence_tests.cpp
		request_validation_resource_tests.cpp
		retained_search_submission_tests.cpp
		retained_strategy_submission_tests.cpp
		solver_test_support.cpp
		solver_test_support.hpp
)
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
qsp_limit_template_test_compilation(unit_tests_qsp_solvers)
set_target_properties(
	unit_tests_qsp_solvers
	PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${qsp_solvers_test_binary_dir}"
)

catch_discover_tests(
	unit_tests_qsp_solvers
	TEST_PREFIX
	"unittests.qsp_solvers."
	REPORTER
	XML
	OUTPUT_DIR
	"${qsp_solvers_test_binary_dir}"
	OUTPUT_PREFIX
	"unittests.qsp_solvers."
	OUTPUT_SUFFIX
	.xml
	WORKING_DIRECTORY
	"${qsp_solvers_test_binary_dir}"
)

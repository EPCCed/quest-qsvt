add_executable(unit_tests_approximation_integration approximation_integration_tests.cpp)
target_link_libraries(unit_tests_approximation_integration PRIVATE
	quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
	Catch2::Catch2WithMain qsp_solver qsp_utils)
qsp_limit_template_test_compilation(unit_tests_approximation_integration)
catch_discover_tests(unit_tests_approximation_integration
	TEST_PREFIX "unittests.approximation_integration.")

add_executable(unit_tests_approximation_reciprocal)
target_sources(unit_tests_approximation_reciprocal
	PRIVATE reciprocal_construction_tests.cpp
		../solvers/reciprocal_composition_tests.cpp)
target_link_libraries(unit_tests_approximation_reciprocal
	PRIVATE quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
		Catch2::Catch2WithMain qsp_solver qsp_utils)
qsp_limit_template_test_compilation(unit_tests_approximation_reciprocal)
catch_discover_tests(unit_tests_approximation_reciprocal
	TEST_PREFIX "unittests.approximation_reciprocal.")

# Actual production coefficients for the independent primary-formula worksheet.
add_executable(qsp_reciprocal_outputs EXCLUDE_FROM_ALL reciprocal_outputs.cpp)
target_link_libraries(qsp_reciprocal_outputs
	PRIVATE quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
		qsp_solver qsp_utils)
qsp_limit_template_test_compilation(qsp_reciprocal_outputs)

add_executable(unit_tests_approximation_constrained
	constrained_tests.cpp constrained_retention_tests.cpp constrained_boundary_tests.cpp)
target_link_libraries(
	unit_tests_approximation_constrained
	PRIVATE quest_qsvt::quest_qsvt_warnings
			quest_qsvt::quest_qsvt_options
			Catch2::Catch2WithMain
			qsp_solver qsp_utils
)
qsp_limit_template_test_compilation(unit_tests_approximation_constrained)
set_target_properties(
	unit_tests_approximation_constrained
	PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/.."
)
catch_discover_tests(
	unit_tests_approximation_constrained
	TEST_PREFIX "unittests.approximation_constrained."
	REPORTER XML
	OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/.."
	OUTPUT_PREFIX "unittests.approximation_constrained."
	OUTPUT_SUFFIX .xml
)

add_executable(constrained_actual_output EXCLUDE_FROM_ALL constrained_actual_output.cpp)
target_link_libraries(constrained_actual_output PRIVATE
	quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options qsp_utils)
qsp_limit_template_test_compilation(constrained_actual_output)
set_target_properties(constrained_actual_output PROPERTIES
	RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/..")

add_executable(unit_tests_remez_domain_map domain_map_tests.cpp)
target_link_libraries(unit_tests_remez_domain_map PRIVATE
	quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
	Catch2::Catch2WithMain qsp_utils)
qsp_limit_template_test_compilation(unit_tests_remez_domain_map)
set_target_properties(unit_tests_remez_domain_map PROPERTIES
	RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/..")
catch_discover_tests(unit_tests_remez_domain_map
	TEST_PREFIX "unittests.remez_domain_map."
	WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/..")

add_executable(unit_tests_remez)
target_sources(
	unit_tests_remez
	PRIVATE best_retention_tests.cpp
			exchange_tests.cpp
			fixed_degree_tests.cpp
			retry_precision_tests.cpp
			retry_strategy_tests.cpp
			strategy_contract_tests.cpp
			strategy_precision_contract_tests.cpp
			strategy_test_support.hpp
			search_allocation_tests.cpp
			search_history_tests.cpp
			search_resource_tests.cpp
			tolerance_search_tests.cpp
			invariant_callable_tests.cpp
			mapping_certification_tests.cpp
			resource_fenv_tests.cpp
			test_cases.inc.hpp
)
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
qsp_limit_template_test_compilation(unit_tests_remez)
set_target_properties(
	unit_tests_remez
	PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/.."
)
catch_discover_tests(
	unit_tests_remez
	TEST_PREFIX
	"unittests.remez"
	REPORTER
	XML
	WORKING_DIRECTORY
	"${CMAKE_CURRENT_BINARY_DIR}/.."
	OUTPUT_DIR
	"${CMAKE_CURRENT_BINARY_DIR}/.."
	OUTPUT_PREFIX
	"unittests.remez"
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_approximation_filters
	analytic_filter_tests.cpp
	../solvers/analytic_filter_composition_tests.cpp
)
target_link_libraries(unit_tests_approximation_filters
	PRIVATE quest_qsvt::quest_qsvt_warnings
		quest_qsvt::quest_qsvt_options
		Catch2::Catch2WithMain
		qsp_solver
)
qsp_limit_template_test_compilation(unit_tests_approximation_filters)
set_target_properties(unit_tests_approximation_filters
	PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/.."
)
catch_discover_tests(unit_tests_approximation_filters
	TEST_PREFIX "unittests.approximation_filters."
	REPORTER XML
	WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/.."
	OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/.."
	OUTPUT_PREFIX "unittests.approximation_filters."
	OUTPUT_SUFFIX .xml
)

# Focused actual production outputs for the independent Wolfram worksheet.
# This executable performs no benchmark or performance measurement.
add_executable(qsp_analytic_filter_outputs EXCLUDE_FROM_ALL analytic_filter_outputs.cpp)
target_link_libraries(qsp_analytic_filter_outputs
	PRIVATE quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
		qsp_solver
)
qsp_limit_template_test_compilation(qsp_analytic_filter_outputs)
set_target_properties(qsp_analytic_filter_outputs
	PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/.."
)

add_executable(unit_tests_approximation_interpolation
	interpolation_tests.cpp interpolation_synthesis_tests.cpp)
target_link_libraries(unit_tests_approximation_interpolation PRIVATE
	quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
	Catch2::Catch2WithMain qsp_solver qsp_utils)
qsp_limit_template_test_compilation(unit_tests_approximation_interpolation)
set_target_properties(unit_tests_approximation_interpolation PROPERTIES
	RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/..")
catch_discover_tests(unit_tests_approximation_interpolation
	TEST_PREFIX "unittests.interpolation."
	WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/..")

add_executable(interpolation_actual_output EXCLUDE_FROM_ALL
	interpolation_actual_output.cpp)
target_link_libraries(interpolation_actual_output PRIVATE
	quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
	qsp_utils)
qsp_limit_template_test_compilation(interpolation_actual_output)
set_target_properties(interpolation_actual_output PROPERTIES
	RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/..")

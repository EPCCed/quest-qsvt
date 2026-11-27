get_filename_component(
	qsp_polynomial_test_binary_dir
	"${CMAKE_CURRENT_BINARY_DIR}"
	DIRECTORY
)

add_executable(unit_tests_poly)
target_sources(
	unit_tests_poly
	PRIVATE
		"${CMAKE_CURRENT_SOURCE_DIR}/../unit_tests_poly.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/../polynomial_foundation_tests.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/../poly_disc_norm_tests.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/../poly_interval_norm_tests.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/../poly_laurent_norm_tests.cpp"
		foundation_contract_tests.cpp
		foundation_analytic_tests.cpp
		foundation_basis_preparation_tests.cpp
		foundation_tail_tests.cpp
		foundation_resource_tests.cpp
		foundation_robustness_tests.cpp
		foundation_test_support.hpp
)

add_executable(unit_tests_approximation_hamiltonian
	hamiltonian_approximation_tests.cpp hamiltonian_synthesis_tests.cpp
	hamiltonian_strategy_tests.cpp)
target_link_libraries(unit_tests_approximation_hamiltonian PRIVATE
	quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
	Catch2::Catch2WithMain qsp_solver qsp_utils)
qsp_limit_template_test_compilation(unit_tests_approximation_hamiltonian)
set_target_properties(unit_tests_approximation_hamiltonian PROPERTIES
	RUNTIME_OUTPUT_DIRECTORY "${qsp_polynomial_test_binary_dir}")
catch_discover_tests(unit_tests_approximation_hamiltonian
	TEST_PREFIX "unittests.hamiltonian_approximation."
	WORKING_DIRECTORY "${qsp_polynomial_test_binary_dir}")

add_executable(hamiltonian_actual_output EXCLUDE_FROM_ALL hamiltonian_actual_output.cpp)
target_link_libraries(hamiltonian_actual_output PRIVATE
	quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options qsp_solver qsp_utils)
qsp_limit_template_test_compilation(hamiltonian_actual_output)
set_target_properties(hamiltonian_actual_output PROPERTIES
	RUNTIME_OUTPUT_DIRECTORY "${qsp_polynomial_test_binary_dir}")
target_sources(
	unit_tests_poly
	PRIVATE
		FILE_SET poly_norm_test_headers
		TYPE HEADERS
		BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/.."
		FILES "${CMAKE_CURRENT_SOURCE_DIR}/../poly_norm_test_helpers.hpp"
)
target_link_libraries(
	unit_tests_poly
	PRIVATE quest_qsvt::quest_qsvt_warnings
			quest_qsvt::quest_qsvt_options
			Boost::headers
			Catch2::Catch2WithMain
			Eigen3::Eigen
			fmt::fmt-header-only
			spdlog::spdlog_header_only
			range-v3::range-v3
			quest_qsvt::qsvt_config
			quest_qsvt::utilities
			quest_qsvt::qsp_tools
)
qsp_limit_template_test_compilation(unit_tests_poly)
set_target_properties(
	unit_tests_poly
	PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${qsp_polynomial_test_binary_dir}"
)
catch_discover_tests(
	unit_tests_poly
	TEST_PREFIX
	"unittests.poly."
	REPORTER
	XML
	WORKING_DIRECTORY
	"${qsp_polynomial_test_binary_dir}"
	OUTPUT_DIR
	"${qsp_polynomial_test_binary_dir}"
	OUTPUT_PREFIX
	"unittests.poly."
	OUTPUT_SUFFIX
	.xml
)

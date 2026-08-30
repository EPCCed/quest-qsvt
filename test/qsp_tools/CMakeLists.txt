find_package(CLI11 CONFIG REQUIRED)

function(qsp_add_test_headers target set_name)
	target_sources(
		${target}
		PRIVATE
			FILE_SET ${set_name}
			TYPE HEADERS
			BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}"
			FILES ${ARGN}
	)
endfunction()

set(qsp_fft_backend_route_sources
	fft_backend_consumer_first.cpp
	fft_backend_polynomial_basis.cpp
	fft_backend_polynomial.cpp
	fft_backend_dct.cpp
	fft_backend_nlft.cpp
	fft_backend_weiss.cpp
	fft_backend_qsp_utils.cpp
	fft_backend_qsp.cpp
)

add_executable(unit_tests_fft_backend)
target_sources(
	unit_tests_fft_backend
	PRIVATE fft_lifecycle_concurrency_tests.cpp unit_tests_fft_backend.cpp
			${qsp_fft_backend_route_sources}
)
qsp_add_test_headers(
	unit_tests_fft_backend
	fft_backend_test_headers
	fft_backend_test_prelude.hpp
	fft_backend_test_support.hpp
)
target_link_libraries(
	unit_tests_fft_backend
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					quest_qsvt::qsp_tools
)
catch_discover_tests(
	unit_tests_fft_backend
	TEST_PREFIX
	"unittests.fft_backend."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.fft_backend."
	OUTPUT_SUFFIX
	.xml
)

add_library(fft_backend_header_order_probes OBJECT EXCLUDE_FROM_ALL
	fft_backend_polynomial_basis.cpp
	fft_backend_polynomial.cpp
	fft_backend_dct.cpp
	fft_backend_nlft.cpp
	fft_backend_weiss.cpp
	fft_backend_qsp_utils.cpp
	fft_backend_qsp.cpp
)
target_compile_definitions(
	fft_backend_header_order_probes
	PRIVATE QUEST_QSVT_FFT_HEADER_ORDER_PROBE=1
)
target_link_libraries(
	fft_backend_header_order_probes
	PRIVATE quest_qsvt::quest_qsvt_warnings
				quest_qsvt::quest_qsvt_options
				quest_qsvt::qsp_tools
)
add_dependencies(unit_tests_fft_backend fft_backend_header_order_probes)

function(add_fft_backend_compile_failure_test name definition diagnostic)
	set(target "fft_backend_${name}_probe")
	add_library(
		${target} OBJECT EXCLUDE_FROM_ALL fft_backend_conflict_probe.cpp
	)
	target_compile_definitions(${target} PRIVATE "${definition}")
	target_link_libraries(
		${target}
		PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					quest_qsvt::qsvt_config
	)
	add_test(
		NAME "cmake.compile_failure.fft_backend.${name}"
		COMMAND "${CMAKE_COMMAND}"
			-D "BINARY_DIR=${CMAKE_BINARY_DIR}"
			-D "CONFIG=$<CONFIG>"
			-D "TARGET=${target}"
			-D "EXPECTED_DIAGNOSTIC=${diagnostic}"
			-P
				"${CMAKE_CURRENT_SOURCE_DIR}/../qsvt_tools/cmake/compile_failure_fixture/run.cmake"
	)
endfunction()

if(quest_qsvt_FFT_BACKEND STREQUAL "POCKETFFT")
	set(qsp_fft_opposite_definition EIGEN_FFTW_DEFAULT)
else()
	set(qsp_fft_opposite_definition EIGEN_POCKETFFT_DEFAULT)
endif()
add_fft_backend_compile_failure_test(
	opposite "${qsp_fft_opposite_definition}" "conflicting Eigen FFT backend"
)
add_fft_backend_compile_failure_test(
	mkl EIGEN_MKL_DEFAULT "conflicting Eigen FFT backend"
)
add_fft_backend_compile_failure_test(
	ducc EIGEN_DUCCFFT_DEFAULT "conflicting Eigen FFT backend"
)

add_library(qsp_fft_config_header_test_access INTERFACE)
target_sources(
	qsp_fft_config_header_test_access
	INTERFACE
		FILE_SET generated_fft_config_header
		TYPE HEADERS
		BASE_DIRS "${CMAKE_BINARY_DIR}/configured_files/include"
		FILES "${CMAKE_BINARY_DIR}/configured_files/include/config/eigen.hpp"
)
add_library(fft_backend_selection_too_late_probe OBJECT EXCLUDE_FROM_ALL
	fft_backend_selection_too_late_probe.cpp)
target_link_libraries(
	fft_backend_selection_too_late_probe
	PRIVATE quest_qsvt::quest_qsvt_warnings
				quest_qsvt::quest_qsvt_options
				qsp_fft_config_header_test_access
				Eigen3::Eigen
)
add_test(
	NAME cmake.compile_failure.fft_backend.selection_too_late
	COMMAND "${CMAKE_COMMAND}"
		-D "BINARY_DIR=${CMAKE_BINARY_DIR}"
		-D "CONFIG=$<CONFIG>"
		-D "TARGET=fft_backend_selection_too_late_probe"
		-D "EXPECTED_DIAGNOSTIC=too late"
		-P
			"${CMAKE_CURRENT_SOURCE_DIR}/../qsvt_tools/cmake/compile_failure_fixture/run.cmake"
)

add_test(
	NAME cmake.fft_backend.rejects_invalid_value
	COMMAND "${CMAKE_COMMAND}"
		-D
			"SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/fft_backend_configure_fixture"
		-D
			"BINARY_DIR=${CMAKE_CURRENT_BINARY_DIR}/fft_backend_configure_fixture-build"
		-D "QUEST_QSVT_SOURCE_DIR=${CMAKE_SOURCE_DIR}"
		-P "${CMAKE_CURRENT_SOURCE_DIR}/fft_backend_configure_fixture/run.cmake"
)

add_library(qsp_disc_norm_test_access INTERFACE)
target_sources(
	qsp_disc_norm_test_access
	INTERFACE
		FILE_SET qsp_disc_norm_private_headers
			TYPE HEADERS
			BASE_DIRS "${CMAKE_SOURCE_DIR}/src/qsp_tools/utils/src"
			FILES "${CMAKE_SOURCE_DIR}/src/qsp_tools/utils/src/disc_norm_impl.hpp"
					"${CMAKE_SOURCE_DIR}/src/qsp_tools/utils/src/disc_norm_adaptive.hpp"
					"${CMAKE_SOURCE_DIR}/src/qsp_tools/utils/src/disc_norm_general.hpp"
					"${CMAKE_SOURCE_DIR}/src/qsp_tools/utils/src/disc_norm_general_evidence.hpp"
					"${CMAKE_SOURCE_DIR}/src/qsp_tools/utils/src/disc_norm_spectral.hpp"
)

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

function(add_disc_norm_compile_failure_test name source diagnostic)
	set(target "disc_norm_${name}_probe")
	add_library(${target} OBJECT EXCLUDE_FROM_ALL ${source})
	target_link_libraries(
		${target}
		PRIVATE quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
					qsp_utils
	)
	add_test(
		NAME "cmake.compile_failure.disc_norm.${name}"
		COMMAND "${CMAKE_COMMAND}"
			-D "BINARY_DIR=${CMAKE_BINARY_DIR}"
			-D "CONFIG=$<CONFIG>"
			-D "TARGET=${target}"
			-D "EXPECTED_DIAGNOSTIC=${diagnostic}"
			-P
				"${CMAKE_CURRENT_SOURCE_DIR}/../qsvt_tools/cmake/compile_failure_fixture/run.cmake"
	)
endfunction()

function(add_critical_authority_compile_failure_test name source)
	set(target "critical_authority_${name}_probe")
	add_library(${target} OBJECT EXCLUDE_FROM_ALL ${source})
	target_link_libraries(
		${target}
		PRIVATE quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
					qsp_utils
	)
	add_test(
		NAME "cmake.compile_failure.critical_authority.${name}"
		COMMAND "${CMAKE_COMMAND}"
			-D "BINARY_DIR=${CMAKE_BINARY_DIR}"
			-D "CONFIG=$<CONFIG>"
			-D "TARGET=${target}"
			-D "EXPECTED_DIAGNOSTIC=private"
			-P
				"${CMAKE_CURRENT_SOURCE_DIR}/../qsvt_tools/cmake/compile_failure_fixture/run.cmake"
	)
endfunction()

function(add_qsp_0_3_migration_compile_failure_test name source diagnostic)
	set(target "qsp_0_3_migration_${name}_probe")
	add_library(${target} OBJECT EXCLUDE_FROM_ALL ${source})
	target_link_libraries(
		${target}
		PRIVATE quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
					qsp_solver qsp_utils
	)
	add_test(
		NAME "cmake.compile_failure.qsp_0_3_migration.${name}"
		COMMAND "${CMAKE_COMMAND}"
			-D "BINARY_DIR=${CMAKE_BINARY_DIR}"
			-D "CONFIG=$<CONFIG>"
			-D "TARGET=${target}"
			-D "EXPECTED_DIAGNOSTIC=${diagnostic}"
			-P
				"${CMAKE_CURRENT_SOURCE_DIR}/../qsvt_tools/cmake/compile_failure_fixture/run.cmake"
	)
endfunction()

function(add_qsp_authority_compile_failure_test name source)
	set(diagnostic "private")
	if(ARGN)
		list(GET ARGN 0 diagnostic)
	endif()
	set(target "qsp_authority_${name}_probe")
	add_library(${target} OBJECT EXCLUDE_FROM_ALL ${source})
	target_link_libraries(
		${target}
		PRIVATE quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
					qsp_solver qsp_utils
	)
	add_test(
		NAME "cmake.compile_failure.qsp_authority.${name}"
		COMMAND "${CMAKE_COMMAND}"
			-D "BINARY_DIR=${CMAKE_BINARY_DIR}"
			-D "CONFIG=$<CONFIG>"
			-D "TARGET=${target}"
			-D "EXPECTED_DIAGNOSTIC=${diagnostic}"
			-P
				"${CMAKE_CURRENT_SOURCE_DIR}/../qsvt_tools/cmake/compile_failure_fixture/run.cmake"
	)
endfunction()

# This positive compile target is the canonical 0.4 public interface contract.
# It is intentionally built directly by the Task 5 RED/GREEN workflow.
add_library(qsp_0_4_public_interface_probe OBJECT EXCLUDE_FROM_ALL
	qsp_0_4_public_interface_probe.cpp)
target_link_libraries(
	qsp_0_4_public_interface_probe
	PRIVATE quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
			qsp_solver qsp_utils
)

add_disc_norm_compile_failure_test(
	unsupported_entrypoint_specialization
	disc_norm_unsupported_entrypoint_specialization_probe.cpp
	"certify_sup_norm_on_disc"
)
add_disc_norm_compile_failure_test(
	unsupported_report_specialization
	disc_norm_unsupported_report_specialization_probe.cpp
	"SupNormEnclosure"
)
add_critical_authority_compile_failure_test(
	spoofed_test_access
	critical_authority_spoofed_test_access_probe.cpp
)
add_critical_authority_compile_failure_test(
	contractor_specialization
	critical_authority_contractor_specialization_probe.cpp
)
add_critical_authority_compile_failure_test(
	vector_contractor_specialization
	critical_authority_vector_contractor_specialization_probe.cpp
)
add_critical_authority_compile_failure_test(
	root_isolation_specialization
	critical_authority_root_isolation_specialization_probe.cpp
)
add_critical_authority_compile_failure_test(
	finder_specialization
	critical_authority_finder_specialization_probe.cpp
)
add_qsp_0_3_migration_compile_failure_test(
	legacy_reflection_a_field
	qsp_legacy_reflection_a_field_probe.cpp
	"legacy public reflection field a must remain unavailable"
)
add_qsp_0_3_migration_compile_failure_test(
	legacy_reflection_b_field
	qsp_legacy_reflection_b_field_probe.cpp
	"legacy public reflection field b must remain unavailable"
)
add_qsp_0_3_migration_compile_failure_test(
	legacy_reflection_gamma_field
	qsp_legacy_reflection_gamma_field_probe.cpp
	"legacy public reflection field gamma must remain unavailable"
)
add_qsp_0_3_migration_compile_failure_test(
	legacy_weiss_config qsp_legacy_weiss_config_probe.cpp "WeissConfig"
)
add_qsp_0_3_migration_compile_failure_test(
	legacy_nlft_state qsp_legacy_nlft_state_probe.cpp "ForwardState"
)
add_qsp_0_3_migration_compile_failure_test(
	legacy_solver_options qsp_legacy_solver_options_probe.cpp "QSPParams"
)
add_qsp_0_3_migration_compile_failure_test(
	legacy_synthesis_operation qsp_legacy_synthesis_operation_probe.cpp "synthesize_qsp"
)
add_qsp_0_3_migration_compile_failure_test(
	legacy_phase_report qsp_legacy_phase_report_probe.cpp "QSPAngleSynthesisReport"
)
add_qsp_0_3_migration_compile_failure_test(
	legacy_flat_evidence qsp_legacy_flat_evidence_probe.cpp "response_residual_upper_bound"
)
add_qsp_0_3_migration_compile_failure_test(
	legacy_control_evidence qsp_legacy_control_evidence_probe.cpp
	"nlft_reflection_response_residual_upper_bound"
)
add_qsp_0_3_migration_compile_failure_test(
	legacy_mutable_storage
	polynomial_legacy_mutable_storage_probe.cpp
	"non-const lvalue reference"
)
add_qsp_authority_compile_failure_test(
	reflection_specialization
	qsp_reflection_authority_specialization_probe.cpp
)
add_qsp_authority_compile_failure_test(
	classic_report_specialization
	qsp_classic_report_authority_specialization_probe.cpp
)
add_qsp_authority_compile_failure_test(
	gqsp_report_specialization
	qsp_gqsp_report_authority_specialization_probe.cpp
)

add_executable(unit_tests_critical)
target_sources(
	unit_tests_critical
	PRIVATE critical_certificate_authority_tests.cpp
		critical_finder_tests.cpp
		critical_contractor_tests.cpp
		critical_root_isolation_tests.cpp
		interval_derivative_tests.cpp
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

# Timing is opt-in by target selection, not part of the default build or CTest.
add_executable(critical_point_benchmarks EXCLUDE_FROM_ALL)
target_sources(
	critical_point_benchmarks
	PRIVATE critical_root_isolation_benchmarks.cpp
		critical_root_isolation_telemetry.hpp
)
target_link_libraries(
	critical_point_benchmarks
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					fmt::fmt-header-only
					quest_qsvt::qsp_tools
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

add_executable(unit_tests_qsp_pipeline)
target_sources(unit_tests_qsp_pipeline PRIVATE qsp_pipeline_api_tests.cpp)
target_link_libraries(
	unit_tests_qsp_pipeline
	PRIVATE HPX::hpx
				quest_qsvt::quest_qsvt_warnings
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
	unit_tests_qsp_pipeline
	TEST_PREFIX
	"unittests.qsp_pipeline."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.qsp_pipeline."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_qsp_direct_certificate)
target_sources(
	unit_tests_qsp_direct_certificate
	PRIVATE qsp_direct_certificate_tests.cpp
)
qsp_add_test_headers(
	unit_tests_qsp_direct_certificate
	qsp_direct_certificate_test_headers
	qsp_direct_certificate_test_access.hpp
)
target_link_libraries(
	unit_tests_qsp_direct_certificate
	PRIVATE quest_qsvt::quest_qsvt_warnings
			quest_qsvt::quest_qsvt_options
			Boost::boost
			Catch2::Catch2WithMain
			qsp_solver
)
catch_discover_tests(
	unit_tests_qsp_direct_certificate
	TEST_PREFIX
	"unittests.qsp_direct_certificate."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.qsp_direct_certificate."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_poly)
target_sources(
	unit_tests_poly
	PRIVATE unit_tests_poly.cpp
		polynomial_foundation_tests.cpp
		disc_norm_foundation_tests.cpp
		poly_disc_norm_tests.cpp
		poly_interval_norm_tests.cpp
		poly_laurent_norm_tests.cpp
)
qsp_add_test_headers(
	unit_tests_poly poly_norm_test_headers poly_norm_test_helpers.hpp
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
)

add_executable(unit_tests_disc_norm_geometry)
target_sources(
	unit_tests_disc_norm_geometry
	PRIVATE disc_norm_geometry_tests.cpp disc_norm_state_tests.cpp
		disc_norm_general_openmp_tests.cpp
)
target_link_libraries(
	unit_tests_disc_norm_geometry
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					qsp_disc_norm_test_access
					qsp_utils
)
catch_discover_tests(
	unit_tests_disc_norm_geometry
	TEST_PREFIX
	"unittests.disc_norm_geometry."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.disc_norm_geometry."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_qsp_task_runtime)
target_sources(unit_tests_qsp_task_runtime PRIVATE task_runtime_tests.cpp)
target_link_libraries(
	unit_tests_qsp_task_runtime
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					qsp_utils
)
if(OpenMP_CXX_FOUND)
	target_link_libraries(
		unit_tests_qsp_task_runtime PRIVATE OpenMP::OpenMP_CXX
	)
endif()
catch_discover_tests(
	unit_tests_qsp_task_runtime
	TEST_PREFIX
	"unittests.qsp_task_runtime."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.qsp_task_runtime."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_qsp_graph_execution)
target_sources(
	unit_tests_qsp_graph_execution PRIVATE graph_execution_tests.cpp
)
target_link_libraries(
	unit_tests_qsp_graph_execution
	PRIVATE HPX::hpx
				quest_qsvt::quest_qsvt_warnings
				quest_qsvt::quest_qsvt_options
				Catch2::Catch2WithMain
				qsp_utils
)
catch_discover_tests(
	unit_tests_qsp_graph_execution
	TEST_PREFIX
	"unittests.qsp_graph_execution."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.qsp_graph_execution."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_qsp_graph_execution_runtime)
target_sources(
	unit_tests_qsp_graph_execution_runtime
	PRIVATE graph_execution_runtime_tests.cpp
)
target_link_libraries(
	unit_tests_qsp_graph_execution_runtime
	PRIVATE HPX::hpx
				quest_qsvt::quest_qsvt_warnings
				quest_qsvt::quest_qsvt_options
				Catch2::Catch2WithMain
				qsp_utils
)
catch_discover_tests(
	unit_tests_qsp_graph_execution_runtime
	TEST_PREFIX
	"unittests.qsp_graph_execution_runtime."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.qsp_graph_execution_runtime."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_disc_norm_spectral)
target_sources(
	unit_tests_disc_norm_spectral
	PRIVATE disc_norm_spectral_tests.cpp
		disc_norm_spectral_high_degree_tests.cpp
)
target_link_libraries(
	unit_tests_disc_norm_spectral
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Boost::boost
					Catch2::Catch2WithMain
					qsp_disc_norm_test_access
					qsp_utils
)
catch_discover_tests(
	unit_tests_disc_norm_spectral
	TEST_PREFIX
	"unittests.disc_norm_spectral."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.disc_norm_spectral."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_disc_norm_adaptive)
target_sources(
	unit_tests_disc_norm_adaptive
	PRIVATE disc_norm_adaptive_tests.cpp
		disc_norm_adaptive_high_degree_tests.cpp
)
qsp_add_test_headers(
	unit_tests_disc_norm_adaptive
	disc_norm_adaptive_test_headers
	disc_norm_report_test_utils.hpp
)
target_link_libraries(
	unit_tests_disc_norm_adaptive
	PRIVATE quest_qsvt::quest_qsvt_warnings
				quest_qsvt::quest_qsvt_options
				Boost::boost
				Catch2::Catch2WithMain
				qsp_disc_norm_test_access
				qsp_utils
)
catch_discover_tests(
	unit_tests_disc_norm_adaptive
	TEST_PREFIX
	"unittests.disc_norm_adaptive."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.disc_norm_adaptive."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_disc_norm_general)
target_sources(
	unit_tests_disc_norm_general
	PRIVATE disc_norm_general_tests.cpp
			disc_norm_general_evidence_tests.cpp
			disc_norm_general_public_tests.cpp
)
target_link_libraries(
	unit_tests_disc_norm_general
	PRIVATE quest_qsvt::quest_qsvt_warnings
				quest_qsvt::quest_qsvt_options
				Boost::boost
				Catch2::Catch2WithMain
				qsp_disc_norm_test_access
				qsp_utils
)
catch_discover_tests(
	unit_tests_disc_norm_general
	TEST_PREFIX
	"unittests.disc_norm_general."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.disc_norm_general."
	OUTPUT_SUFFIX
	.xml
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
qsp_add_test_headers(
	unit_tests_chebyshev chebyshev_test_headers chebyshev_test_helpers.hpp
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

add_executable(unit_tests_nlft_plan)
target_sources(unit_tests_nlft_plan PRIVATE nlft_plan_tests.cpp)
target_link_libraries(
	unit_tests_nlft_plan
	PRIVATE quest_qsvt::quest_qsvt_warnings
			quest_qsvt::quest_qsvt_options
			Catch2::Catch2WithMain
			qsp_utils
)
catch_discover_tests(
	unit_tests_nlft_plan
	TEST_PREFIX
	"unittests.nlft_plan."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.nlft_plan."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_nlft_workspace)
target_sources(unit_tests_nlft_workspace PRIVATE nlft_workspace_tests.cpp)
target_link_libraries(
	unit_tests_nlft_workspace
	PRIVATE quest_qsvt::quest_qsvt_warnings
			quest_qsvt::quest_qsvt_options
			Catch2::Catch2WithMain
			qsp_utils
)
catch_discover_tests(
	unit_tests_nlft_workspace
	TEST_PREFIX
	"unittests.nlft_workspace."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.nlft_workspace."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_nlft_structured_convolution)
target_sources(
	unit_tests_nlft_structured_convolution
	PRIVATE nlft_structured_convolution_tests.cpp
)
target_link_libraries(
	unit_tests_nlft_structured_convolution
	PRIVATE quest_qsvt::quest_qsvt_warnings
			quest_qsvt::quest_qsvt_options
			Catch2::Catch2WithMain
			qsp_utils
)
catch_discover_tests(
	unit_tests_nlft_structured_convolution
	TEST_PREFIX
	"unittests.nlft_structured_convolution."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.nlft_structured_convolution."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_nlft_executor_roots)
target_sources(unit_tests_nlft_executor_roots PRIVATE nlft_executor_root_tests.cpp)
target_link_libraries(
	unit_tests_nlft_executor_roots
	PRIVATE quest_qsvt::quest_qsvt_warnings
			quest_qsvt::quest_qsvt_options
			Catch2::Catch2WithMain
			qsp_utils
)
catch_discover_tests(
	unit_tests_nlft_executor_roots
	TEST_PREFIX
	"unittests.nlft_executor_roots."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.nlft_executor_roots."
	OUTPUT_SUFFIX
	.xml
)

foreach(nlft_worker_count IN ITEMS 2 4)
	add_test(
		NAME
			"unittests.nlft_executor_roots.scheduled_${nlft_worker_count}_workers"
		COMMAND
			$<TARGET_FILE:unit_tests_nlft_executor_roots> "[scheduled-parity]"
	)
	set_tests_properties(
		"unittests.nlft_executor_roots.scheduled_${nlft_worker_count}_workers"
		PROPERTIES
			ENVIRONMENT "QUEST_QSVT_NLFT_TEST_WORKERS=${nlft_worker_count}"
			PROCESSORS ${nlft_worker_count}
			TIMEOUT 120
	)
endforeach()

add_executable(unit_tests_nlft_large_roundtrip)
target_sources(
	unit_tests_nlft_large_roundtrip
	PRIVATE nlft_large_roundtrip_maintainer_tests.cpp
)
target_link_libraries(
	unit_tests_nlft_large_roundtrip
	PRIVATE quest_qsvt::quest_qsvt_warnings
			quest_qsvt::quest_qsvt_options
			Catch2::Catch2WithMain
			qsp_utils
)
add_custom_target(
	nlft_large_roundtrip_validate
	COMMAND
		$<TARGET_FILE:unit_tests_nlft_large_roundtrip>
		"[.nlft-large-roundtrip]" --reporter console
	DEPENDS unit_tests_nlft_large_roundtrip
	COMMENT "Validating large-N NLFT roundtrip and resource evidence"
	VERBATIM
)

add_executable(unit_tests_nlft)
target_sources(unit_tests_nlft PRIVATE unit_tests_nlft.cpp)
qsp_add_test_headers(
	unit_tests_nlft
	nlft_test_headers
	nlft_bench_models.hpp
	nlft_inverse_benchmark_fixture.hpp
	random_poly_helpers.hpp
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
					quest_qsvt::qsvt_config
					quest_qsvt::utilities
					quest_qsvt::qsp_tools
					quest_qsvt::transforms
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
if(NOT DEFINED QUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256)
	set(QUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256
		"0000000000000000000000000000000000000000000000000000000000000000")
endif()
if(NOT DEFINED QUEST_QSVT_BENCH_INSTRUMENTATION_KIND)
	set(QUEST_QSVT_BENCH_INSTRUMENTATION_KIND "none")
endif()
if(NOT DEFINED QUEST_QSVT_BENCH_ALLOCATOR_IDENTITY_SHA256)
	set(QUEST_QSVT_BENCH_ALLOCATOR_IDENTITY_SHA256
		"86b451d5c2a3d791713792da3960e528a565007597d61e2fedc964bebcd7dd75")
endif()
target_sources(
	nlft_bench_harness
	PRIVATE nlft_bench_harness.cpp
)
target_compile_definitions(
	nlft_bench_harness
	PRIVATE
		"QUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256=\"${QUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256}\""
		"QUEST_QSVT_BENCH_INSTRUMENTATION_KIND=\"${QUEST_QSVT_BENCH_INSTRUMENTATION_KIND}\""
		"QUEST_QSVT_BENCH_ALLOCATOR_IDENTITY_SHA256=\"${QUEST_QSVT_BENCH_ALLOCATOR_IDENTITY_SHA256}\""
)
qsp_add_test_headers(
	nlft_bench_harness
	nlft_bench_headers
	nlft_bench_campaign.hpp
	nlft_bench_models.hpp
	nlft_bench_io.hpp
	nlft_bench_schema_io.hpp
	nlft_bench_process.hpp
)
target_link_libraries(
	nlft_bench_harness
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					CLI11::CLI11
					Eigen3::Eigen
					fmt::fmt-header-only
					glaze::glaze
					quest_qsvt::qsvt_config
					quest_qsvt::utilities
					qsp_solver
					qsp_utils
					quest_qsvt::transforms
)
if(OpenMP_CXX_FOUND)
	target_link_libraries(nlft_bench_harness PRIVATE OpenMP::OpenMP_CXX)
endif()

add_executable(nlft_bench_input_generator)
set(nlft_bench_generator_source_guard
	"${CMAKE_CURRENT_SOURCE_DIR}/VerifyNlftBenchGeneratorSource.cmake")
option(
	QUEST_QSVT_BENCH_GENERATOR_ATTESTED_BUILD
	"Require an immutable, externally stamped NLFT input-generator build"
	OFF
)
execute_process(
	COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD
	WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
	RESULT_VARIABLE nlft_bench_git_result
	OUTPUT_VARIABLE nlft_bench_generator_commit
	OUTPUT_STRIP_TRAILING_WHITESPACE
	ERROR_QUIET
)
execute_process(
	COMMAND "${GIT_EXECUTABLE}" rev-parse "HEAD^{tree}"
	WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
	RESULT_VARIABLE nlft_bench_git_tree_result
	OUTPUT_VARIABLE nlft_bench_generator_tree
	OUTPUT_STRIP_TRAILING_WHITESPACE
	ERROR_QUIET
)
execute_process(
	COMMAND "${GIT_EXECUTABLE}" ls-tree -r --full-tree HEAD
	WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
	RESULT_VARIABLE nlft_bench_git_inventory_result
	OUTPUT_VARIABLE nlft_bench_generator_inventory
	ERROR_QUIET
)
string(SHA256 nlft_bench_generator_inventory_sha256
	"${nlft_bench_generator_inventory}")
string(LENGTH "${nlft_bench_generator_commit}" nlft_bench_generator_commit_length)
string(LENGTH "${nlft_bench_generator_tree}" nlft_bench_generator_tree_length)
if(NOT nlft_bench_git_result EQUAL 0 OR
	NOT nlft_bench_git_tree_result EQUAL 0 OR
	NOT nlft_bench_git_inventory_result EQUAL 0 OR
	NOT nlft_bench_generator_commit MATCHES "^[0-9a-f]+$" OR
	NOT nlft_bench_generator_commit_length EQUAL 40 OR
	NOT nlft_bench_generator_tree MATCHES "^[0-9a-f]+$" OR
	NOT nlft_bench_generator_tree_length EQUAL 40)
	message(
		FATAL_ERROR
			"nlft_bench_input_generator requires an exact Git commit and tree")
endif()
if(QUEST_QSVT_BENCH_GENERATOR_ATTESTED_BUILD)
	foreach(required_generator_identity IN ITEMS
			QUEST_QSVT_BENCH_GENERATOR_EXPECTED_COMMIT
			QUEST_QSVT_BENCH_GENERATOR_EXPECTED_TREE
			QUEST_QSVT_BENCH_GENERATOR_SOURCE_INVENTORY_SHA256
			QUEST_QSVT_BENCH_GENERATOR_BUILD_IDENTITY_SHA256
			QUEST_QSVT_BENCH_GENERATOR_DEPENDENCY_IDENTITY_SHA256)
		if(NOT DEFINED ${required_generator_identity} OR
			"${${required_generator_identity}}" STREQUAL "")
			message(FATAL_ERROR
				"attested generator build lacks ${required_generator_identity}")
		endif()
	endforeach()
	set(nlft_bench_generator_attested_build 1)
	set(nlft_bench_generator_attested_json true)
else()
	set(QUEST_QSVT_BENCH_GENERATOR_EXPECTED_COMMIT
		"${nlft_bench_generator_commit}")
	set(QUEST_QSVT_BENCH_GENERATOR_EXPECTED_TREE
		"${nlft_bench_generator_tree}")
	set(QUEST_QSVT_BENCH_GENERATOR_SOURCE_INVENTORY_SHA256
		"${nlft_bench_generator_inventory_sha256}")
	set(QUEST_QSVT_BENCH_GENERATOR_BUILD_IDENTITY_SHA256
		"0000000000000000000000000000000000000000000000000000000000000000")
	set(QUEST_QSVT_BENCH_GENERATOR_DEPENDENCY_IDENTITY_SHA256
		"0000000000000000000000000000000000000000000000000000000000000000")
	set(nlft_bench_generator_attested_build 0)
	set(nlft_bench_generator_attested_json false)
endif()
foreach(generator_identity IN ITEMS
		QUEST_QSVT_BENCH_GENERATOR_SOURCE_INVENTORY_SHA256
		QUEST_QSVT_BENCH_GENERATOR_BUILD_IDENTITY_SHA256
		QUEST_QSVT_BENCH_GENERATOR_DEPENDENCY_IDENTITY_SHA256)
	string(LENGTH "${${generator_identity}}" generator_identity_length)
	if(NOT ${generator_identity} MATCHES "^[0-9a-f]+$" OR
		NOT generator_identity_length EQUAL 64)
		message(FATAL_ERROR "${generator_identity} must be a lowercase SHA-256")
	endif()
endforeach()
if(QUEST_QSVT_BENCH_GENERATOR_ATTESTED_BUILD)
	execute_process(
		COMMAND
			"${CMAKE_COMMAND}"
			"-DGIT_EXECUTABLE=${GIT_EXECUTABLE}"
			"-DSOURCE_DIR=${CMAKE_SOURCE_DIR}"
			"-DEXPECTED_COMMIT=${QUEST_QSVT_BENCH_GENERATOR_EXPECTED_COMMIT}"
			"-DEXPECTED_TREE=${QUEST_QSVT_BENCH_GENERATOR_EXPECTED_TREE}"
			"-DEXPECTED_INVENTORY_SHA256=${QUEST_QSVT_BENCH_GENERATOR_SOURCE_INVENTORY_SHA256}"
			-DATTESTED_BUILD=ON
			-P "${nlft_bench_generator_source_guard}"
		RESULT_VARIABLE nlft_bench_generator_source_result
	)
	if(NOT nlft_bench_generator_source_result EQUAL 0)
		message(FATAL_ERROR
			"nlft_bench_input_generator source attestation failed at configure time")
	endif()
	add_custom_target(
		nlft_bench_input_generator_source_guard
		COMMAND
			"${CMAKE_COMMAND}"
			"-DGIT_EXECUTABLE=${GIT_EXECUTABLE}"
			"-DSOURCE_DIR=${CMAKE_SOURCE_DIR}"
			"-DEXPECTED_COMMIT=${QUEST_QSVT_BENCH_GENERATOR_EXPECTED_COMMIT}"
			"-DEXPECTED_TREE=${QUEST_QSVT_BENCH_GENERATOR_EXPECTED_TREE}"
			"-DEXPECTED_INVENTORY_SHA256=${QUEST_QSVT_BENCH_GENERATOR_SOURCE_INVENTORY_SHA256}"
			-DATTESTED_BUILD=ON
			-P "${nlft_bench_generator_source_guard}"
		VERBATIM
	)
	add_dependencies(nlft_bench_input_generator
		nlft_bench_input_generator_source_guard)
endif()
target_sources(
	nlft_bench_input_generator
	PRIVATE nlft_bench_input_generator.cpp
)
target_compile_definitions(
	nlft_bench_input_generator
	PRIVATE
		"QUEST_QSVT_BENCH_GENERATOR_COMMIT=\"${nlft_bench_generator_commit}\""
		"QUEST_QSVT_BENCH_GENERATOR_TREE=\"${nlft_bench_generator_tree}\""
		"QUEST_QSVT_BENCH_GENERATOR_SOURCE_INVENTORY_SHA256=\"${nlft_bench_generator_inventory_sha256}\""
		"QUEST_QSVT_BENCH_GENERATOR_BUILD_IDENTITY_SHA256=\"${QUEST_QSVT_BENCH_GENERATOR_BUILD_IDENTITY_SHA256}\""
		"QUEST_QSVT_BENCH_GENERATOR_DEPENDENCY_IDENTITY_SHA256=\"${QUEST_QSVT_BENCH_GENERATOR_DEPENDENCY_IDENTITY_SHA256}\""
		"QUEST_QSVT_BENCH_GENERATOR_ATTESTED_BUILD=${nlft_bench_generator_attested_build}"
)
target_link_libraries(
	nlft_bench_input_generator
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					CLI11::CLI11
					Eigen3::Eigen
					fmt::fmt-header-only
					glaze::glaze
					quest_qsvt::qsvt_config
					quest_qsvt::utilities
					qsp_solver
					qsp_utils
					quest_qsvt::transforms
)
if(OpenMP_CXX_FOUND)
	target_link_libraries(nlft_bench_input_generator PRIVATE OpenMP::OpenMP_CXX)
endif()
if(QUEST_QSVT_BENCH_GENERATOR_ATTESTED_BUILD)
	foreach(generator_guard_phase IN ITEMS PRE_LINK POST_BUILD)
		add_custom_command(
			TARGET nlft_bench_input_generator
			${generator_guard_phase}
			COMMAND
				"${CMAKE_COMMAND}"
				"-DGIT_EXECUTABLE=${GIT_EXECUTABLE}"
				"-DSOURCE_DIR=${CMAKE_SOURCE_DIR}"
				"-DEXPECTED_COMMIT=${QUEST_QSVT_BENCH_GENERATOR_EXPECTED_COMMIT}"
				"-DEXPECTED_TREE=${QUEST_QSVT_BENCH_GENERATOR_EXPECTED_TREE}"
				"-DEXPECTED_INVENTORY_SHA256=${QUEST_QSVT_BENCH_GENERATOR_SOURCE_INVENTORY_SHA256}"
				-DATTESTED_BUILD=ON
				-P "${nlft_bench_generator_source_guard}"
			VERBATIM
		)
	endforeach()
endif()
add_test(
	NAME unittests.nlft_bench_campaign.describe_generator
	COMMAND nlft_bench_input_generator --describe-generator
)
set_tests_properties(
	unittests.nlft_bench_campaign.describe_generator
	PROPERTIES PASS_REGULAR_EXPRESSION
		   "\"attested_build\":${nlft_bench_generator_attested_json}.*\"schema_version\":\"nlft-input-generator-description-1\""
)
add_test(
	NAME unittests.nlft_bench_campaign.describe_build
	COMMAND nlft_bench_harness --describe-build
)
set_tests_properties(
	unittests.nlft_bench_campaign.describe_build
	PROPERTIES PASS_REGULAR_EXPRESSION
		   "\"build_identity_sha256\":\"0000000000000000000000000000000000000000000000000000000000000000\""
)

add_executable(unit_tests_nlft_bench_campaign)
target_sources(
	unit_tests_nlft_bench_campaign
	PRIVATE
		nlft_bench_campaign_tests.cpp
		nlft_bench_contract_header_check.cpp
		nlft_bench_exchange_header_check.cpp
		nlft_bench_executor_header_check.cpp
		nlft_bench_hash_header_check.cpp
		nlft_bench_immutable_io_header_check.cpp
		nlft_bench_input_bundle_header_check.cpp
		nlft_bench_measurement_header_check.cpp
		nlft_bench_oracle_header_check.cpp
		nlft_bench_process_header_check.cpp
		nlft_bench_schema_io_header_check.cpp
)
qsp_add_test_headers(
	unit_tests_nlft_bench_campaign
	nlft_bench_campaign_test_headers
	nlft_bench_campaign.hpp
	nlft_bench_contract.hpp
	nlft_bench_exchange.hpp
	nlft_bench_executor.hpp
	nlft_bench_hash.hpp
	nlft_bench_immutable_io.hpp
	nlft_bench_input_bundle.hpp
	nlft_bench_measurement.hpp
	nlft_bench_oracle.hpp
	nlft_bench_process.hpp
	nlft_bench_models.hpp
	nlft_bench_io.hpp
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
					quest_qsvt::qsvt_config
					quest_qsvt::utilities
					quest_qsvt::qsp_tools
					quest_qsvt::transforms
)
if(OpenMP_CXX_FOUND)
	target_link_libraries(unit_tests_nlft_bench_campaign PRIVATE OpenMP::OpenMP_CXX)
endif()
catch_discover_tests(
	unit_tests_nlft_bench_campaign
	TEST_PREFIX
	"unittests.nlft_bench_campaign."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.nlft_bench_campaign."
	OUTPUT_SUFFIX
	.xml
)

add_executable(unit_tests_weiss)
target_sources(unit_tests_weiss PRIVATE unit_tests_weiss.cpp)
qsp_add_test_headers(
	unit_tests_weiss weiss_test_headers random_poly_helpers.hpp
)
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

add_library(qsp_weiss_task_test_access INTERFACE)
target_sources(
	qsp_weiss_task_test_access
	INTERFACE
		FILE_SET weiss_task_private_headers
			TYPE HEADERS
			BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}"
			FILES "${CMAKE_CURRENT_SOURCE_DIR}/weiss_task_test_access.hpp"
)

add_executable(unit_tests_weiss_tasks)
target_sources(unit_tests_weiss_tasks PRIVATE weiss_task_tests.cpp)
qsp_add_test_headers(
	unit_tests_weiss_tasks
	weiss_task_test_headers
	disc_norm_report_test_utils.hpp
)
target_link_libraries(
	unit_tests_weiss_tasks
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					Eigen3::Eigen
					qsp_utils
					qsp_weiss_task_test_access
)
catch_discover_tests(
	unit_tests_weiss_tasks
	TEST_PREFIX
	"unittests.weiss_tasks."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.weiss_tasks."
	OUTPUT_SUFFIX
	.xml
)

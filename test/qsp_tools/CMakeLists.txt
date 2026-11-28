find_package(CLI11 2.6.2 CONFIG REQUIRED)

# These tests deliberately instantiate the complete certified solver pipeline.
# Default to serial compilation; large-memory builders may explicitly raise it.
# The Ninja job pool itself is defined at the top level so qsp_solver can
# share it even when BUILD_TESTING=OFF.
function(qsp_limit_template_test_compilation target)
	if(CMAKE_GENERATOR MATCHES "Ninja")
		set_property(
			TARGET ${target} PROPERTY JOB_POOL_COMPILE quest_qsp_template_tests
		)
	endif()
endfunction()

if(quest_qsvt_ENABLE_CALIPER_PROFILING)
	add_executable(unit_tests_qsp_caliper_profile
		profiling/qsp_caliper_profile_tests.cpp)
	target_link_libraries(
		unit_tests_qsp_caliper_profile
		PRIVATE quest_qsvt::quest_qsvt_warnings
				quest_qsvt::quest_qsvt_options
				Catch2::Catch2WithMain
				quest_qsvt::quest_test_support
				qsp_caliper_profile
	)
	qsp_limit_template_test_compilation(unit_tests_qsp_caliper_profile)
	catch_discover_tests(
		unit_tests_qsp_caliper_profile
		TEST_PREFIX "unittests.qsp_caliper_profile."
		REPORTER XML
		OUTPUT_DIR .
		OUTPUT_PREFIX "unittests.qsp_caliper_profile."
		OUTPUT_SUFFIX .xml
	)

	add_executable(nlft_qsp_profile_harness EXCLUDE_FROM_ALL)
	target_sources(
		nlft_qsp_profile_harness
		PRIVATE profiling/nlft_qsp_profile_harness.cpp
	)
	target_link_libraries(
		nlft_qsp_profile_harness
		PRIVATE quest_qsvt::quest_qsvt_warnings
				quest_qsvt::quest_qsvt_options
				CLI11::CLI11
				fmt::fmt-header-only
				HPX::hpx
				quest_qsvt::qsvt_config
				qsp_caliper_profile
				qsp_solver
				qsp_utils
	)
	qsp_limit_template_test_compilation(nlft_qsp_profile_harness)
endif()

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
qsp_limit_template_test_compilation(unit_tests_fft_backend)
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

add_subdirectory(remez)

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

# This positive compile target is the canonical 0.4 public interface contract.
# It is intentionally built directly by the Task 5 RED/GREEN workflow.
add_library(qsp_0_4_public_interface_probe OBJECT EXCLUDE_FROM_ALL
	qsp_0_4_public_interface_probe.cpp)
target_link_libraries(
	qsp_0_4_public_interface_probe
	PRIVATE quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
			qsp_solver qsp_utils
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
	legacy_mutable_storage
	polynomial_legacy_mutable_storage_probe.cpp
	"non-const lvalue reference"
)

add_executable(unit_tests_critical)
target_sources(
	unit_tests_critical
	PRIVATE critical_finder_tests.cpp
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

add_library(qsp_common_test_observer INTERFACE)
target_sources(
	qsp_common_test_observer
	INTERFACE
		FILE_SET qsp_common_observer_headers
			TYPE HEADERS
			BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}"
			FILES "${CMAKE_CURRENT_SOURCE_DIR}/common_callback_observer.hpp"
)
target_link_libraries(qsp_common_test_observer INTERFACE qsp_utils)

add_subdirectory(solvers)

add_subdirectory(pipeline)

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
			Boost::headers
			Catch2::Catch2WithMain
			qsp_solver
)
qsp_limit_template_test_compilation(unit_tests_qsp_direct_certificate)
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

add_subdirectory(polynomial)

add_subdirectory(disc_norm/geometry)

add_subdirectory(graph)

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
					Boost::headers
					Catch2::Catch2WithMain
					qsp_disc_norm_test_access
					qsp_utils
)
qsp_limit_template_test_compilation(unit_tests_disc_norm_spectral)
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

add_subdirectory(disc_norm/adaptive)

add_subdirectory(disc_norm/general)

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
qsp_limit_template_test_compilation(unit_tests_nlft_structured_convolution)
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

add_subdirectory(nlft_executor_roots)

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
qsp_limit_template_test_compilation(unit_tests_nlft_large_roundtrip)
add_custom_target(
	nlft_large_roundtrip_validate
	COMMAND
		$<TARGET_FILE:unit_tests_nlft_large_roundtrip>
		"[.nlft-large-roundtrip]" --reporter console
	DEPENDS unit_tests_nlft_large_roundtrip
	COMMENT "Validating large-N NLFT roundtrip and resource evidence"
	VERBATIM
)

add_subdirectory(nlft)

add_executable(nlft_bench_harness EXCLUDE_FROM_ALL)
if(quest_qsvt_ENABLE_CAMPAIGN_TESTS)
	set_target_properties(nlft_bench_harness PROPERTIES EXCLUDE_FROM_ALL FALSE)
endif()
if(NOT DEFINED QUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256)
	set(QUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256
		"0000000000000000000000000000000000000000000000000000000000000000")
endif()
if(NOT DEFINED QUEST_QSVT_BENCH_INSTRUMENTATION_KIND)
	set(QUEST_QSVT_BENCH_INSTRUMENTATION_KIND "none")
endif()
if(NOT DEFINED QUEST_QSVT_BENCH_INSTRUMENTATION_IDENTITY_SHA256)
	set(QUEST_QSVT_BENCH_INSTRUMENTATION_IDENTITY_SHA256
		"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855")
endif()
if(NOT DEFINED QUEST_QSVT_BENCH_ALLOCATOR_IDENTITY_SHA256)
	set(QUEST_QSVT_BENCH_ALLOCATOR_IDENTITY_SHA256
		"86b451d5c2a3d791713792da3960e528a565007597d61e2fedc964bebcd7dd75")
endif()
string(TOLOWER "${quest_qsvt_FFT_BACKEND}" nlft_bench_fft_backend)
target_sources(
	nlft_bench_harness
	PRIVATE nlft_bench_harness.cpp
)
get_target_property(
	_quest_qsvt_bench_external_autodiff_includes
	autodiff::autodiff INTERFACE_INCLUDE_DIRECTORIES
)
list(LENGTH
	_quest_qsvt_bench_external_autodiff_includes
	_quest_qsvt_bench_external_autodiff_include_count
)
if(NOT _quest_qsvt_bench_external_autodiff_include_count EQUAL 1 OR
		NOT IS_ABSOLUTE "${_quest_qsvt_bench_external_autodiff_includes}")
	message(FATAL_ERROR "operator-provided autodiff include directory is missing")
endif()
set(_quest_qsvt_bench_external_autodiff_proxy_root
	"${CMAKE_CURRENT_BINARY_DIR}/nlft_bench_external_autodiff_include")
set(_quest_qsvt_bench_external_autodiff_headers
	"${_quest_qsvt_bench_external_autodiff_includes}/autodiff")
if(NOT IS_DIRECTORY "${_quest_qsvt_bench_external_autodiff_headers}")
	message(FATAL_ERROR "operator-provided autodiff headers are missing")
endif()
file(REMOVE_RECURSE "${_quest_qsvt_bench_external_autodiff_proxy_root}")
file(MAKE_DIRECTORY "${_quest_qsvt_bench_external_autodiff_proxy_root}")
file(CREATE_LINK
	"${_quest_qsvt_bench_external_autodiff_headers}"
	"${_quest_qsvt_bench_external_autodiff_proxy_root}/autodiff"
	SYMBOLIC
	RESULT _quest_qsvt_bench_external_autodiff_link_result
)
if(NOT _quest_qsvt_bench_external_autodiff_link_result STREQUAL "0")
	message(FATAL_ERROR
		"failed to create the external autodiff proxy: "
		"${_quest_qsvt_bench_external_autodiff_link_result}")
endif()
target_compile_options(
	nlft_bench_harness
	BEFORE PRIVATE
		"-I${_quest_qsvt_bench_external_autodiff_proxy_root}"
)
target_compile_definitions(
	nlft_bench_harness
	PRIVATE
		QUEST_QSVT_BENCH_EXTERNAL_AUTODIFF_OVERRIDE=1
		"QUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256=\"${QUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256}\""
		"QUEST_QSVT_BENCH_INSTRUMENTATION_KIND=\"${QUEST_QSVT_BENCH_INSTRUMENTATION_KIND}\""
		"QUEST_QSVT_BENCH_INSTRUMENTATION_IDENTITY_SHA256=\"${QUEST_QSVT_BENCH_INSTRUMENTATION_IDENTITY_SHA256}\""
		"QUEST_QSVT_BENCH_ALLOCATOR_IDENTITY_SHA256=\"${QUEST_QSVT_BENCH_ALLOCATOR_IDENTITY_SHA256}\""
		"QUEST_QSVT_BENCH_FFT_BACKEND=\"${nlft_bench_fft_backend}\""
		"QUEST_QSVT_BENCH_HPX_VERSION=\"${HPX_VERSION_STRING}\""
)
qsp_add_test_headers(
	nlft_bench_harness
	nlft_bench_headers
	nlft_bench_campaign.hpp
	nlft_bench_models.hpp
	nlft_bench_executor.hpp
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
					HPX::hpx
					quest_qsvt::qsvt_config
					quest_qsvt::utilities
					qsp_solver
					qsp_utils
					quest_qsvt::transforms
)
qsp_limit_template_test_compilation(nlft_bench_harness)

add_executable(nlft_bench_input_generator EXCLUDE_FROM_ALL)
if(quest_qsvt_ENABLE_CAMPAIGN_TESTS)
	set_target_properties(nlft_bench_input_generator PROPERTIES EXCLUDE_FROM_ALL FALSE)
endif()
set(nlft_bench_generator_source_guard
	"${CMAKE_CURRENT_SOURCE_DIR}/VerifyNlftBenchGeneratorSource.cmake")
option(
	QUEST_QSVT_BENCH_GENERATOR_ATTESTED_BUILD
	"Require a canonical, externally identified NLFT input-generator build"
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
					HPX::hpx
					quest_qsvt::qsvt_config
					quest_qsvt::utilities
					qsp_solver
					qsp_utils
					quest_qsvt::transforms
)
qsp_limit_template_test_compilation(nlft_bench_input_generator)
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
if(quest_qsvt_ENABLE_CAMPAIGN_TESTS)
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
endif()

add_subdirectory(benchmarks/campaign)

add_executable(unit_tests_weiss)
target_sources(
	unit_tests_weiss
	PRIVATE unit_tests_weiss.cpp
			weiss_float_tests.cpp
			weiss_long_double_tests.cpp
)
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
qsp_limit_template_test_compilation(unit_tests_weiss)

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

set(_weiss_obs_exec_pairs
	"seq|WeissObsSeqExec"
	"sched|WeissObsSchedExec"
)
set(_weiss_obs_generated_dir "${CMAKE_CURRENT_BINARY_DIR}/weiss_observer_stages")
set(_weiss_obs_stage_sources "")

foreach(_exec_spec IN LISTS _weiss_obs_exec_pairs)
	string(REPLACE "|" ";" _exec_parts "${_exec_spec}")
	list(GET _exec_parts 0 _exec_id)
	list(GET _exec_parts 1 _exec_alias)

	set(QSP_WEISS_OBS_SUPPRESS_MACRO "QUEST_QSVT_TEST_DEFINING_WEISS_OBS_INTERP")
	string(CONCAT QSP_WEISS_OBS_INSTANTIATION_BODY
		"template auto submit_interpolation_validation<${_exec_alias}, WeissObs, WeissObsComplex>(graph::GraphContext<${_exec_alias}, WeissObs> const&, graph::NodeId, std::shared_ptr<InterpolationState<WeissObsComplex>>) -> graph::IndexedNodeTask<std::shared_ptr<InterpolationState<WeissObsComplex>>, Error>;\n"
		"template auto submit_interpolation_demodulation<${_exec_alias}, WeissObs, WeissObsComplex>(graph::GraphContext<${_exec_alias}, WeissObs> const&, graph::NodeId, std::shared_ptr<InterpolationState<WeissObsComplex>>) -> graph::IndexedNodeTask<std::shared_ptr<InterpolationState<WeissObsComplex>>, Error>;\n"
		"template auto submit_interpolate_laurent<${_exec_alias}, WeissObs, WeissObsComplex>(graph::GraphContext<${_exec_alias}, WeissObs> const&, graph::NodeId, Eigen::VectorX<WeissObsComplex>, double, double) -> graph::IndexedNodeTask<polynomial::Laurent<WeissObsComplex>, Error>;\n"
	)
	set(_cpp "${_weiss_obs_generated_dir}/weiss_obs_interp_${_exec_id}.cpp")
	configure_file(
		"${CMAKE_CURRENT_SOURCE_DIR}/cmake/weiss_observer_stage_instantiate.cpp.in"
		"${_cpp}"
		@ONLY
	)
	list(APPEND _weiss_obs_stage_sources "${_cpp}")

	set(QSP_WEISS_OBS_SUPPRESS_MACRO "QUEST_QSVT_TEST_DEFINING_WEISS_OBS_NORM")
	string(CONCAT QSP_WEISS_OBS_INSTANTIATION_BODY
		"template auto submit_completion_norm<${_exec_alias}, WeissObs, WeissObsComplex>(graph::GraphContext<${_exec_alias}, WeissObs> const&, graph::NodeId, completion_state_pointer<WeissObsComplex>) -> graph::IndexedNodeTask<completion_state_pointer<WeissObsComplex>, Error>;\n"
	)
	set(_cpp "${_weiss_obs_generated_dir}/weiss_obs_norm_${_exec_id}.cpp")
	configure_file(
		"${CMAKE_CURRENT_SOURCE_DIR}/cmake/weiss_observer_stage_instantiate.cpp.in"
		"${_cpp}"
		@ONLY
	)
	list(APPEND _weiss_obs_stage_sources "${_cpp}")

	set(QSP_WEISS_OBS_SUPPRESS_MACRO "QUEST_QSVT_TEST_DEFINING_WEISS_OBS_POINTWISE")
	string(CONCAT QSP_WEISS_OBS_INSTANTIATION_BODY
		"template auto submit_completion_logarithms<${_exec_alias}, WeissObs, WeissObsComplex>(graph::GraphContext<${_exec_alias}, WeissObs> const&, std::size_t, completion_state_pointer<WeissObsComplex>) -> graph::IndexedNodeTask<completion_state_pointer<WeissObsComplex>, Error>;\n"
		"template auto submit_first_completion_interpolation<${_exec_alias}, WeissObs, WeissObsComplex>(graph::GraphContext<${_exec_alias}, WeissObs> const&, std::size_t, completion_state_pointer<WeissObsComplex>) -> graph::IndexedNodeTask<completion_state_pointer<WeissObsComplex>, Error>;\n"
		"template auto submit_completion_exponentials<${_exec_alias}, WeissObs, WeissObsComplex>(graph::GraphContext<${_exec_alias}, WeissObs> const&, std::size_t, completion_state_pointer<WeissObsComplex>) -> graph::IndexedNodeTask<completion_state_pointer<WeissObsComplex>, Error>;\n"
		"template auto submit_second_completion_interpolation<${_exec_alias}, WeissObs, WeissObsComplex>(graph::GraphContext<${_exec_alias}, WeissObs> const&, std::size_t, completion_state_pointer<WeissObsComplex>) -> graph::IndexedNodeTask<completion_state_pointer<WeissObsComplex>, Error>;\n"
	)
	set(_cpp "${_weiss_obs_generated_dir}/weiss_obs_pointwise_${_exec_id}.cpp")
	configure_file(
		"${CMAKE_CURRENT_SOURCE_DIR}/cmake/weiss_observer_stage_instantiate.cpp.in"
		"${_cpp}"
		@ONLY
	)
	list(APPEND _weiss_obs_stage_sources "${_cpp}")

	set(QSP_WEISS_OBS_SUPPRESS_MACRO "QUEST_QSVT_TEST_DEFINING_WEISS_OBS_COMPLETE")
	string(CONCAT QSP_WEISS_OBS_INSTANTIATION_BODY
		"template auto submit_completion_residual<${_exec_alias}, WeissObs, WeissObsComplex, IgnoreCompletionProgress>(graph::GraphContext<${_exec_alias}, WeissObs> const&, std::size_t, completion_state_pointer<WeissObsComplex>, IgnoreCompletionProgress) -> graph::IndexedNodeTask<completion_state_pointer<WeissObsComplex>, Error>;\n"
		"template auto submit_completion_iteration<${_exec_alias}, WeissObs, WeissObsComplex, IgnoreCompletionProgress>(graph::GraphContext<${_exec_alias}, WeissObs> const&, graph::NodeId, completion_state_pointer<WeissObsComplex>, IgnoreCompletionProgress) -> graph::IndexedNodeTask<CompletionReport<WeissObsComplex>, Error>;\n"
		"template auto submit_complete<${_exec_alias}, WeissObs, WeissObsComplex, IgnoreCompletionAdmission, IgnoreCompletionProgress>(graph::GraphContext<${_exec_alias}, WeissObs> const&, graph::NodeId, polynomial::Laurent<WeissObsComplex>, double, Options, NormOptions, IgnoreCompletionAdmission, std::optional<double>, std::optional<polynomial::SupNormEnclosure<double>>, IgnoreCompletionProgress) -> graph::IndexedNodeTask<CompletionReport<WeissObsComplex>, Error>;\n"
	)
	set(_cpp "${_weiss_obs_generated_dir}/weiss_obs_complete_${_exec_id}.cpp")
	configure_file(
		"${CMAKE_CURRENT_SOURCE_DIR}/cmake/weiss_observer_stage_instantiate.cpp.in"
		"${_cpp}"
		@ONLY
	)
	list(APPEND _weiss_obs_stage_sources "${_cpp}")
endforeach()

add_library(qsp_weiss_test_observer_stages STATIC ${_weiss_obs_stage_sources})
qsp_add_test_headers(
	qsp_weiss_test_observer_stages
	weiss_observer_test_headers
	weiss_observer_test_support.hpp
)
target_link_libraries(
	qsp_weiss_test_observer_stages
	PRIVATE quest_qsvt::quest_qsvt_warnings
			quest_qsvt::quest_qsvt_options
			Eigen3::Eigen
			qsp_utils
			qsp_weiss_task_test_access
	PUBLIC qsp_common_test_observer
)
qsp_limit_template_test_compilation(qsp_weiss_test_observer_stages)

add_executable(unit_tests_weiss_tasks)
target_sources(unit_tests_weiss_tasks PRIVATE weiss_task_tests.cpp
	weiss_task_float_tests.cpp
	weiss_task_long_double_tests.cpp
	completion_progress_tests.cpp
	completion_progress_later_tests.cpp
	completion_progress_later_runtime_tests.cpp
	completion_progress_later_test_support.hpp)
qsp_add_test_headers(
	unit_tests_weiss_tasks
	weiss_task_test_headers
	disc_norm_report_test_utils.hpp
	weiss_observer_test_support.hpp
	weiss_task_test_helpers.hpp
)
target_link_libraries(
	unit_tests_weiss_tasks
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					Eigen3::Eigen
					qsp_utils
					qsp_weiss_task_test_access
					qsp_weiss_test_observer_stages
)
qsp_limit_template_test_compilation(unit_tests_weiss_tasks)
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

add_executable(unit_tests_weiss_block_policy weiss_block_policy_tests.cpp)
qsp_add_test_headers(unit_tests_weiss_block_policy weiss_block_policy_test_headers
	disc_norm_report_test_utils.hpp)
target_link_libraries(unit_tests_weiss_block_policy PRIVATE
	quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
	Catch2::Catch2WithMain qsp_utils)
qsp_limit_template_test_compilation(unit_tests_weiss_block_policy)
catch_discover_tests(unit_tests_weiss_block_policy
	TEST_PREFIX "unittests.weiss_block_policy."
	REPORTER XML OUTPUT_DIR .
	OUTPUT_PREFIX "unittests.weiss_block_policy." OUTPUT_SUFFIX .xml)

add_subdirectory(benchmarks/approximation)

add_subdirectory(benchmarks/hpx_features)

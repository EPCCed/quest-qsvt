add_executable(unit_tests_qsvt_driver)
target_sources(
	unit_tests_qsvt_driver
	PRIVATE qsvt_driver_embedded_tests.cpp
				qsvt_driver_parsing_tests.cpp
				qsvt_driver_routing_tests.cpp
				qsvt_driver_solve_tests.cpp
	PRIVATE
		FILE_SET qsvt_driver_test_headers
		TYPE HEADERS
		BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}"
		FILES qsvt_driver_test_helpers.hpp
	PRIVATE
		FILE_SET qsvt_driver_private_test_headers
		TYPE HEADERS
		BASE_DIRS "${CMAKE_SOURCE_DIR}/src/driver/qsvt/src"
		FILES "${CMAKE_SOURCE_DIR}/src/driver/qsvt/src/detail.hpp"
)
target_link_libraries(
	unit_tests_qsvt_driver
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					quest_test_runner
					quest_qsvt::quest_test_support
					Eigen3::Eigen
					quest_qsvt::qsvt_driver
					quest_qsvt::cli_driver
					h5pp::h5pp
)
if(MPI_FOUND)
	target_link_libraries(unit_tests_qsvt_driver PRIVATE MPI::MPI_CXX)
endif()
target_compile_definitions(
	unit_tests_qsvt_driver PRIVATE
		QSVT_PARITY_CMAKE_COMMAND="${CMAKE_COMMAND}"
		QSVT_PARITY_CLI_EXECUTABLE="$<TARGET_FILE:qsvt_bin>"
		QSVT_PARITY_CLI_SCRIPT="${CMAKE_CURRENT_LIST_DIR}/verify_solve_phase_parity.cmake"
		QSVT_RANGE_CMAKE_COMMAND="${CMAKE_COMMAND}"
		QSVT_RANGE_CLI_EXECUTABLE="$<TARGET_FILE:qsvt_bin>"
		QSVT_RANGE_CLI_SCRIPT="${CMAKE_CURRENT_LIST_DIR}/verify_solve_output_range.cmake"
)
add_dependencies(unit_tests_qsvt_driver qsvt_bin)

catch_discover_tests(
	unit_tests_qsvt_driver
	TEST_SPEC "~[.cli-parity]~[.cli-range]"
	TEST_PREFIX
	"unittests.qsvt_driver."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.qsvt_driver."
	OUTPUT_SUFFIX
	.xml
)

add_test(
	NAME qsvt_cli.solve_explicit_phase_parity
	COMMAND unit_tests_qsvt_driver "[.cli-parity]"
)

add_test(
	NAME qsvt_cli.solve_output_range
	COMMAND unit_tests_qsvt_driver "[.cli-range]"
)

add_executable(unit_tests_qsp_execution
	qsp_execution_tests.cpp
	qsp_phase_result_consumption_tests.cpp
	qsp_control_result_consumption_tests.cpp
	qsp_result_consumption_test_support.hpp)
target_link_libraries(
	unit_tests_qsp_execution
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					Eigen3::Eigen
					spdlog::spdlog
					quest_qsvt::cli_driver
)
catch_discover_tests(
	unit_tests_qsp_execution
	TEST_PREFIX
	"unittests.qsp_execution."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.qsp_execution."
	OUTPUT_SUFFIX
	".xml"
)

add_test(
	NAME qsvt_cli.reports_configured_project_version
	COMMAND
		${CMAKE_COMMAND}
		-DCLI_EXECUTABLE=$<TARGET_FILE:qsvt_bin>
		-DEXPECTED_VERSION=${CMAKE_PROJECT_VERSION}
		-P ${CMAKE_SOURCE_DIR}/test/driver/check_cli_version.cmake
)

add_test(
	NAME qsvt_cli.solve_subcommand_parses_options
	COMMAND
		$<TARGET_FILE:qsvt_bin>
		solve
		--matrix "${QSVT_CLI_TEST_MATRIX}"
		--qsp "${QSVT_CLI_TEST_QSP}"
		--init-state plus
		--method classic
		--qsp-workers 1
)

add_test(
	NAME qsvt_cli.polynomial_synthesis_with_auto_workers
	COMMAND
		$<TARGET_FILE:qsvt_bin>
		--qsp-workers auto
		embedded
		--matrix "${QSVT_CLI_TEST_MATRIX}"
		--qsp "${QSVT_CLI_TEST_QSP}"
		--init-state plus
		--method classic
)

add_test(
	NAME qsvt_cli.explicit_phases_do_not_require_parallel_runtime
	COMMAND
		$<TARGET_FILE:qsvt_bin>
		--qsp-workers auto
		embedded
		--matrix "${QSVT_CLI_TEST_MATRIX}"
		--qsp "${CMAKE_CURRENT_LIST_DIR}/explicit_wx_phases.json"
		--init-state plus
		--method classic
)

if(quest_qsvt_ENABLE_CALIPER_PROFILING)
	set(QSVT_CLI_PROFILE_ARTIFACT
		"${CMAKE_CURRENT_BINARY_DIR}/qsvt-cli-qsp-profile.cali")
	add_test(
		NAME qsvt_cli.caliper_options_are_a_pair
		COMMAND
			${CMAKE_COMMAND}
			"-DQSVT_BIN=$<TARGET_FILE:qsvt_bin>"
			"-DMATRIX=${QSVT_CLI_TEST_MATRIX}"
			"-DQSP=${QSVT_CLI_TEST_QSP}"
			"-DPROFILE_OUTPUT=${QSVT_CLI_PROFILE_ARTIFACT}"
			-P "${CMAKE_CURRENT_LIST_DIR}/verify_caliper_option_pair.cmake"
	)
	add_test(
		NAME qsvt_cli.caliper_profile_covers_qsp_synthesis
		COMMAND
			${CMAKE_COMMAND}
			"-DQSVT_BIN=$<TARGET_FILE:qsvt_bin>"
			"-DMATRIX=${QSVT_CLI_TEST_MATRIX}"
			"-DQSP=${QSVT_CLI_TEST_QSP}"
			"-DPROFILE_OUTPUT=${QSVT_CLI_PROFILE_ARTIFACT}"
			-P "${CMAKE_CURRENT_LIST_DIR}/verify_caliper_profile.cmake"
	)
	set_tests_properties(
		qsvt_cli.caliper_options_are_a_pair
		qsvt_cli.caliper_profile_covers_qsp_synthesis
		PROPERTIES
			LABELS "qsvt_driver;qsp_execution;caliper"
			RUN_SERIAL TRUE
			TIMEOUT 120
	)
endif()

if(quest_qsvt_ENABLE_MPI_TESTS)
	add_test(
		NAME qsvt_cli.mpi_auto_qsp_workers_stays_sequenced
		COMMAND
			"${MPIEXEC_EXECUTABLE}" "${MPIEXEC_NUMPROC_FLAG}" 2
			${MPIEXEC_PREFLAGS}
			$<TARGET_FILE:qsvt_bin>
			${MPIEXEC_POSTFLAGS}
			--qsp-workers auto
			embedded
			--matrix "${QSVT_CLI_TEST_MATRIX}"
			--qsp "${CMAKE_CURRENT_LIST_DIR}/explicit_wx_phases.json"
			--init-state plus
			--method classic
	)
	add_test(
		NAME qsvt_cli.mpi_explicit_one_qsp_worker_stays_sequenced
		COMMAND
			"${MPIEXEC_EXECUTABLE}" "${MPIEXEC_NUMPROC_FLAG}" 2
			${MPIEXEC_PREFLAGS}
			$<TARGET_FILE:qsvt_bin>
			${MPIEXEC_POSTFLAGS}
			--qsp-workers 1
			embedded
			--matrix "${QSVT_CLI_TEST_MATRIX}"
			--qsp "${CMAKE_CURRENT_LIST_DIR}/explicit_wx_phases.json"
			--init-state plus
			--method classic
	)
	add_test(
		NAME qsvt_cli.mpi_parallel_workers_rejected_once_on_root
		COMMAND
			${CMAKE_COMMAND}
			"-DMPIEXEC_EXECUTABLE=${MPIEXEC_EXECUTABLE}"
			"-DMPIEXEC_NUMPROC_FLAG=${MPIEXEC_NUMPROC_FLAG}"
			"-DMPIEXEC_PREFLAGS=${MPIEXEC_PREFLAGS}"
			"-DMPIEXEC_POSTFLAGS=${MPIEXEC_POSTFLAGS}"
			"-DQSVT_BIN=$<TARGET_FILE:qsvt_bin>"
			"-DMATRIX=${QSVT_CLI_TEST_MATRIX}"
			"-DQSP=${CMAKE_CURRENT_LIST_DIR}/explicit_wx_phases.json"
			-P "${CMAKE_CURRENT_LIST_DIR}/verify_mpi_qsp_workers.cmake"
	)
	set_tests_properties(
		qsvt_cli.mpi_auto_qsp_workers_stays_sequenced
		qsvt_cli.mpi_explicit_one_qsp_worker_stays_sequenced
		qsvt_cli.mpi_parallel_workers_rejected_once_on_root
		PROPERTIES
			LABELS "mpi;qsvt_driver;qsp_execution"
			PROCESSORS 2
			RUN_SERIAL TRUE
			TIMEOUT 120
			ENVIRONMENT "OMP_NUM_THREADS=1"
	)
endif()

add_test(
	NAME qsvt_cli.rejects_zero_qsp_workers
	COMMAND
		$<TARGET_FILE:qsvt_bin>
		--qsp-workers 0
		solve
		--matrix "${QSVT_CLI_TEST_MATRIX}"
		--qsp "${QSVT_CLI_TEST_QSP}"
		--init-state plus
)
set_tests_properties(qsvt_cli.rejects_zero_qsp_workers PROPERTIES WILL_FAIL TRUE)

add_test(
	NAME qsvt_cli.solve_catalog_default
	COMMAND
		$<TARGET_FILE:qsvt_bin>
		solve
		--matrix "${QSVT_CLI_TEST_MATRIX}"
		--init-state plus
		--quiet
)

add_test(
	NAME qsvt_cli.solve_inverse_max_error
	COMMAND
		$<TARGET_FILE:qsvt_bin>
		solve
		--matrix "${QSVT_CLI_TEST_MATRIX}"
		--init-state plus
		--inverse-max-error 0.001
		--quiet
)

add_test(
	NAME qsvt_cli.embedded_subcommand_parses_options
	COMMAND
		$<TARGET_FILE:qsvt_bin>
		embedded
		--matrix "${QSVT_CLI_TEST_MATRIX}"
		--qsp "${QSVT_CLI_TEST_QSP}"
		--init-state plus
		--method classic
)

add_test(
	NAME qsvt_cli.root_flag_before_solve
	COMMAND
		$<TARGET_FILE:qsvt_bin>
		--quiet
		solve
		--matrix "${QSVT_CLI_TEST_MATRIX}"
		--qsp "${QSVT_CLI_TEST_QSP}"
		--init-state plus
		--method classic
)

add_test(
	NAME qsvt_cli.root_flag_after_solve
	COMMAND
		$<TARGET_FILE:qsvt_bin>
		solve
		--quiet
		--matrix "${QSVT_CLI_TEST_MATRIX}"
		--qsp "${QSVT_CLI_TEST_QSP}"
		--init-state plus
		--method classic
)

add_test(
	NAME qsvt_cli.requires_explicit_subcommand
	COMMAND
		$<TARGET_FILE:qsvt_bin>
		--matrix "${QSVT_CLI_TEST_MATRIX}"
		--qsp "${QSVT_CLI_TEST_QSP}"
		--init-state plus
)
set_tests_properties(qsvt_cli.requires_explicit_subcommand PROPERTIES WILL_FAIL TRUE)

add_test(
	NAME qsvt_cli.rejects_angles_alias
	COMMAND
		$<TARGET_FILE:qsvt_bin>
		solve
		--matrix "${QSVT_CLI_TEST_MATRIX}"
		--angles "${QSVT_CLI_TEST_QSP}"
		--init-state plus
)
set_tests_properties(qsvt_cli.rejects_angles_alias PROPERTIES WILL_FAIL TRUE)

add_test(
	NAME qsvt_cli.rejects_no_postselection_flag
	COMMAND
		$<TARGET_FILE:qsvt_bin>
		embedded
		--matrix "${QSVT_CLI_TEST_MATRIX}"
		--qsp "${QSVT_CLI_TEST_QSP}"
		--init-state plus
		--no-postselection
)
set_tests_properties(qsvt_cli.rejects_no_postselection_flag PROPERTIES WILL_FAIL TRUE)

# Process isolation is intentional: the state-length rejection happens after
# transform preparation, so normal process exit exercises prepared-native cleanup
# before the driver's QuEST atexit finalizer.
add_test(
	NAME qsvt_cli.prepared_early_failure_lifecycle
	COMMAND
		${CMAKE_COMMAND}
		"-DQSVT_BIN=$<TARGET_FILE:qsvt_bin>"
		"-DMATRIX=${QSVT_CLI_TEST_MATRIX}"
		"-DQSP=${QSVT_CLI_TEST_QSP}"
		"-DSTATE=${CLI_TEST_STATE}"
		-DMETHOD=classic
		-P "${CMAKE_CURRENT_LIST_DIR}/verify_prepared_failure.cmake"
)

# This variant forces the odd multiplication route so the prepared owner also
# retains native projectors and a continuation program when state validation
# returns early.  Process exit then exercises their lexical teardown before
# the driver's QuEST atexit finalizer.
add_test(
	NAME qsvt_cli.prepared_gqsvt_early_failure_lifecycle
	COMMAND
		${CMAKE_COMMAND}
		"-DQSVT_BIN=$<TARGET_FILE:qsvt_bin>"
		"-DMATRIX=${QSVT_CLI_TEST_MATRIX}"
		"-DQSP=${QSVT_CLI_TEST_QSP}"
		"-DSTATE=${CLI_TEST_STATE}"
		-DMETHOD=generalized
		-P "${CMAKE_CURRENT_LIST_DIR}/verify_prepared_failure.cmake"
)

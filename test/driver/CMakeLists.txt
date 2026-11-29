quest_qsvt_find_io_dependencies()

set(data_dir "${CMAKE_CURRENT_SOURCE_DIR}/../data")
set(matrix "${data_dir}/matrices/orig/cavity-pc-4x4-i10.h5")
set(qsp "${data_dir}/cli/half_x.json")
set(state "${data_dir}/cli/basis_2_0.h5")
set(identity "${data_dir}/cli/identity_2.h5")
set(explicit_phases "${CMAKE_CURRENT_SOURCE_DIR}/qsvt/explicit_wx_phases.json")

# ---- Driver libraries -------------------------------------------------------

quest_qsvt_add_test(
	unit_tests_qsvt_driver QUEST HEAVY
	SOURCES
		qsvt/qsvt_driver_embedded_tests.cpp
		qsvt/qsvt_driver_parsing_tests.cpp
		qsvt/qsvt_driver_routing_tests.cpp
		qsvt/qsvt_driver_solve_tests.cpp
	LIBRARIES quest_qsvt::qsvt_driver quest_qsvt::cli_driver h5pp::h5pp
)
target_include_directories(
	unit_tests_qsvt_driver PRIVATE "${PROJECT_SOURCE_DIR}/src/driver/qsvt/src"
)
target_compile_definitions(
	unit_tests_qsvt_driver
	PRIVATE QSVT_PARITY_CMAKE_COMMAND="${CMAKE_COMMAND}"
			QSVT_PARITY_CLI_EXECUTABLE="$<TARGET_FILE:qsvt_bin>"
			QSVT_PARITY_CLI_SCRIPT="${CMAKE_CURRENT_SOURCE_DIR}/qsvt/verify_solve_phase_parity.cmake"
			QSVT_RANGE_CMAKE_COMMAND="${CMAKE_COMMAND}"
			QSVT_RANGE_CLI_EXECUTABLE="$<TARGET_FILE:qsvt_bin>"
			QSVT_RANGE_CLI_SCRIPT="${CMAKE_CURRENT_SOURCE_DIR}/qsvt/verify_solve_output_range.cmake"
)
add_dependencies(unit_tests_qsvt_driver qsvt_bin)
# Hidden Catch2 cases that drive the installed CLI binary end to end.
add_test(NAME qsvt_cli.solve_phase_parity COMMAND unit_tests_qsvt_driver "[.cli-parity]")
add_test(NAME qsvt_cli.solve_output_range COMMAND unit_tests_qsvt_driver "[.cli-range]")

quest_qsvt_add_test(
	unit_tests_qsp_execution HEAVY
	SOURCES
		qsvt/qsp_execution_tests.cpp
		qsvt/qsp_phase_result_consumption_tests.cpp
		qsvt/qsp_control_result_consumption_tests.cpp
	LIBRARIES quest_qsvt::cli_driver
)

quest_qsvt_add_test(
	unit_tests_hadamard_driver QUEST HEAVY
	SOURCES hadamard/unit_tests_hadamard_driver.cpp
	LIBRARIES quest_qsvt::hadamard_driver quest_qsvt::cli_driver h5pp::h5pp
)

# ---- CLI programs -----------------------------------------------------------

# cli_test(<name> [WILL_FAIL] [EXPECT <regex>] COMMAND <args>...)
function(cli_test name)
	cmake_parse_arguments(PARSE_ARGV 1 arg "WILL_FAIL" "EXPECT" "COMMAND")
	add_test(NAME ${name} COMMAND ${arg_COMMAND})
	if(arg_WILL_FAIL)
		set_tests_properties(${name} PROPERTIES WILL_FAIL TRUE)
	endif()
	if(DEFINED arg_EXPECT)
		set_tests_properties(${name} PROPERTIES PASS_REGULAR_EXPRESSION "${arg_EXPECT}")
	endif()
endfunction()

set(qsvt $<TARGET_FILE:qsvt_bin>)
cli_test(qsvt_cli.version EXPECT "^${PROJECT_VERSION}\n$" COMMAND ${qsvt} --version)
cli_test(qsvt_cli.solve COMMAND ${qsvt} solve
	--matrix "${matrix}" --qsp "${qsp}" --init-state plus --method classic --qsp-workers 1)
cli_test(qsvt_cli.solve_catalog_default COMMAND ${qsvt} solve
	--matrix "${matrix}" --init-state plus --quiet)
cli_test(qsvt_cli.solve_inverse_max_error COMMAND ${qsvt} solve
	--matrix "${matrix}" --init-state plus --inverse-max-error 0.001 --quiet)
cli_test(qsvt_cli.root_option_after_subcommand COMMAND ${qsvt} solve --quiet
	--matrix "${matrix}" --qsp "${qsp}" --init-state plus --method classic)
cli_test(qsvt_cli.embedded COMMAND ${qsvt} embedded
	--matrix "${matrix}" --qsp "${qsp}" --init-state plus --method classic)
cli_test(qsvt_cli.embedded_parallel_synthesis COMMAND ${qsvt} --qsp-workers auto embedded
	--matrix "${matrix}" --qsp "${qsp}" --init-state plus --method classic)
cli_test(qsvt_cli.embedded_explicit_phases COMMAND ${qsvt} --qsp-workers auto embedded
	--matrix "${matrix}" --qsp "${explicit_phases}" --init-state plus --method classic)
cli_test(qsvt_cli.rejects_zero_qsp_workers WILL_FAIL COMMAND ${qsvt} --qsp-workers 0 solve
	--matrix "${matrix}" --qsp "${qsp}" --init-state plus)
cli_test(qsvt_cli.requires_subcommand WILL_FAIL COMMAND ${qsvt}
	--matrix "${matrix}" --qsp "${qsp}" --init-state plus)
# A state file of the wrong size is rejected after the transform is prepared.
foreach(method IN ITEMS classic generalized)
	set(route)
	if(method STREQUAL "generalized")
		set(route --generalized-strategy multiplication --postselection odd)
	endif()
	cli_test(qsvt_cli.rejects_mismatched_state_${method}
		EXPECT "has 2 amplitudes but register requires"
		COMMAND ${qsvt} embedded --matrix "${matrix}" --qsp "${qsp}"
			--state-file "${state}" --method ${method} ${route} --quiet)
endforeach()

set(hadamard $<TARGET_FILE:hadamard_test_bin>)
cli_test(hadamard_cli.version EXPECT "^${PROJECT_VERSION}\n$" COMMAND ${hadamard} --version)
cli_test(hadamard_cli.standard COMMAND ${hadamard} standard
	--psi-state "${state}" --phi-state "${state}" --quiet)
cli_test(hadamard_cli.matvec COMMAND ${hadamard} --qsp-workers 1 matvec
	--psi-state "${state}" --phi-state "${state}" --matrix "${identity}" --quiet)
cli_test(hadamard_cli.qsvt_inverse COMMAND ${hadamard} qsvt-inverse
	--psi-state "${state}" --phi-state "${state}" --matrix "${identity}"
	--scale-c 2.0 --qsp-workers 1 --quiet)
cli_test(hadamard_cli.qsvt_inverse_max_error COMMAND ${hadamard} qsvt-inverse
	--psi-state "${state}" --phi-state "${state}" --matrix "${identity}"
	--scale-c 2.0 --inverse-max-error 0.001 --qsp-workers 1 --quiet)
cli_test(hadamard_cli.rejects_zero_qsp_workers WILL_FAIL COMMAND ${hadamard} standard
	--psi-state "${state}" --phi-state "${state}" --qsp-workers 0)
cli_test(hadamard_cli.rejects_matrix_for_standard WILL_FAIL COMMAND ${hadamard} standard
	--psi-state "${state}" --phi-state "${state}" --matrix "${identity}")

if(quest_qsvt_ENABLE_MPI_TESTS)
	add_test(
		NAME qsvt_cli.mpi_parallel_workers_rejected_once_on_root
		COMMAND
			${CMAKE_COMMAND}
			"-DMPIEXEC_EXECUTABLE=${MPIEXEC_EXECUTABLE}"
			"-DMPIEXEC_NUMPROC_FLAG=${MPIEXEC_NUMPROC_FLAG}"
			"-DMPIEXEC_PREFLAGS=${MPIEXEC_PREFLAGS}"
			"-DMPIEXEC_POSTFLAGS=${MPIEXEC_POSTFLAGS}"
			"-DQSVT_BIN=${qsvt}" "-DMATRIX=${matrix}" "-DQSP=${explicit_phases}"
			-P "${CMAKE_CURRENT_SOURCE_DIR}/qsvt/verify_mpi_qsp_workers.cmake"
	)
	set_tests_properties(
		qsvt_cli.mpi_parallel_workers_rejected_once_on_root
		PROPERTIES PROCESSORS 2 RUN_SERIAL TRUE TIMEOUT 120
				   ENVIRONMENT "OMP_NUM_THREADS=1"
	)
endif()

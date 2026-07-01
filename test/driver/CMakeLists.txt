add_library(qsvt_driver_test_support)
target_sources(
	qsvt_driver_test_support
	PUBLIC
		FILE_SET qsvt_driver_test_modules
		TYPE CXX_MODULES
		BASE_DIRS .
		FILES qsvt_driver_test_helpers.ixx
)
target_link_libraries(
	qsvt_driver_test_support
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
	PUBLIC Catch2::Catch2
				 quest_qsvt::quest_test_support
				 Eigen3::Eigen
				 fmt::fmt-header-only
				 glaze::glaze
				 qsvt_driver
				 quest_qsvt::qsvt_tools
				 quest_qsvt::qsp_tools
				 quest_qsvt::cli_driver
				 io_manager
				 h5pp::h5pp
				 quest_qsvt::quest
)
if(MPI_FOUND)
	target_link_libraries(qsvt_driver_test_support PUBLIC MPI::MPI_CXX)
endif()

add_executable(unit_tests_qsvt_driver)
target_sources(
	unit_tests_qsvt_driver
	PRIVATE qsvt_driver_embedded_tests.cpp
					qsvt_driver_parsing_tests.cpp
					qsvt_driver_routing_tests.cpp
					qsvt_driver_solve_tests.cpp
)
target_link_libraries(
	unit_tests_qsvt_driver
	PRIVATE quest_qsvt::quest_qsvt_warnings
							quest_qsvt::quest_qsvt_options
							quest_test_runner
							quest_qsvt::quest_test_support
							Eigen3::Eigen
							qsvt_driver
							qsvt_driver_test_support
							h5pp::h5pp
		)
if(MPI_FOUND)
	target_link_libraries(unit_tests_qsvt_driver PRIVATE MPI::MPI_CXX)
endif()

catch_discover_tests(
	unit_tests_qsvt_driver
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

get_filename_component(DRIVER_TEST_DATA_DIR "${CMAKE_CURRENT_LIST_DIR}/../data" ABSOLUTE)
set(QSVT_CLI_TEST_MATRIX "${DRIVER_TEST_DATA_DIR}/matrices/orig/cavity-pc-4x4-i10.h5")
set(CLI_TEST_DATA_DIR "${QSVT_DRIVER_CLI_FIXTURE_DIR}")
set(QSVT_CLI_TEST_QSP "${CLI_TEST_DATA_DIR}/half_x.json")
set(CLI_TEST_STATE "${CLI_TEST_DATA_DIR}/basis_2_0.h5")
set(CLI_TEST_IDENTITY "${CLI_TEST_DATA_DIR}/identity_2.h5")

add_test(
	NAME qsvt_cli.solve_subcommand_parses_options
	COMMAND
		$<TARGET_FILE:qsvt_bin>
		solve
		--matrix "${QSVT_CLI_TEST_MATRIX}"
		--qsp "${QSVT_CLI_TEST_QSP}"
		--init-state plus
		--method classic
)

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

add_executable(unit_tests_hadamard_driver unit_tests_hadamard_driver.cpp)
target_link_libraries(
	unit_tests_hadamard_driver
	PRIVATE quest_qsvt::quest_qsvt_warnings
							quest_qsvt::quest_qsvt_options
							quest_test_runner
							quest_qsvt::quest_test_support
							Eigen3::Eigen
							hadamard_driver
							h5pp::h5pp
		)
if(MPI_FOUND)
	target_link_libraries(unit_tests_hadamard_driver PRIVATE MPI::MPI_CXX)
endif()

catch_discover_tests(
	unit_tests_hadamard_driver
	TEST_PREFIX
	"unittests.hadamard_driver."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.hadamard_driver."
	OUTPUT_SUFFIX
	.xml
)

add_test(
	NAME hadamard_cli.standard_subcommand_parses_options
	COMMAND
		$<TARGET_FILE:hadamard_test_bin>
		standard
		--psi-state "${CLI_TEST_STATE}"
		--phi-state "${CLI_TEST_STATE}"
		--quiet
)

add_test(
	NAME hadamard_cli.matvec_subcommand_parses_options
	COMMAND
		$<TARGET_FILE:hadamard_test_bin>
		matvec
		--psi-state "${CLI_TEST_STATE}"
		--phi-state "${CLI_TEST_STATE}"
		--matrix "${CLI_TEST_IDENTITY}"
		--quiet
)

add_test(
	NAME hadamard_cli.inverse_parses_options
	COMMAND
		$<TARGET_FILE:hadamard_test_bin>
		qsvt-inverse
		--psi-state "${CLI_TEST_STATE}"
		--phi-state "${CLI_TEST_STATE}"
		--matrix "${CLI_TEST_IDENTITY}"
		--scale-c 2.0
		--quiet
)

add_test(
	NAME hadamard_cli.inverse_max_error
	COMMAND
		$<TARGET_FILE:hadamard_test_bin>
		qsvt-inverse
		--psi-state "${CLI_TEST_STATE}"
		--phi-state "${CLI_TEST_STATE}"
		--matrix "${CLI_TEST_IDENTITY}"
		--scale-c 2.0
		--inverse-max-error 0.001
		--quiet
)

add_test(
	NAME hadamard_cli.rejects_mode_flag
	COMMAND
		$<TARGET_FILE:hadamard_test_bin>
		--mode standard
)
set_tests_properties(hadamard_cli.rejects_mode_flag PROPERTIES WILL_FAIL TRUE)

add_test(
	NAME hadamard_cli.rejects_matvec_on_standard
	COMMAND
		$<TARGET_FILE:hadamard_test_bin>
		standard
		--psi-state "${CLI_TEST_STATE}"
		--phi-state "${CLI_TEST_STATE}"
		--matrix "${CLI_TEST_IDENTITY}"
)
set_tests_properties(hadamard_cli.rejects_matvec_on_standard PROPERTIES WILL_FAIL TRUE)

add_executable(unit_tests_hadamard_driver)
target_sources(
	unit_tests_hadamard_driver
	PRIVATE unit_tests_hadamard_driver.cpp
	PRIVATE
		FILE_SET hadamard_driver_private_test_headers
		TYPE HEADERS
		BASE_DIRS "${CMAKE_SOURCE_DIR}/src/qsvt_tools/src"
		FILES "${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/hadamard_test_access.hpp"
)
target_link_libraries(
	unit_tests_hadamard_driver
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					quest_test_runner
					quest_qsvt::quest_test_support
					Eigen3::Eigen
					quest_qsvt::hadamard_driver
					quest_qsvt::cli_driver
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
	NAME hadamard_cli.reports_configured_project_version
	COMMAND
		${CMAKE_COMMAND}
		-DCLI_EXECUTABLE=$<TARGET_FILE:hadamard_test_bin>
		-DEXPECTED_VERSION=${CMAKE_PROJECT_VERSION}
		-P ${CMAKE_SOURCE_DIR}/test/driver/check_cli_version.cmake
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
		--qsp-workers 1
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
		--qsp-workers 1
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
		--qsp-workers 1
		--quiet
)

add_test(
	NAME hadamard_cli.rejects_zero_qsp_workers
	COMMAND
		$<TARGET_FILE:hadamard_test_bin>
		standard
		--psi-state "${CLI_TEST_STATE}"
		--phi-state "${CLI_TEST_STATE}"
		--qsp-workers 0
)
set_tests_properties(hadamard_cli.rejects_zero_qsp_workers PROPERTIES WILL_FAIL TRUE)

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

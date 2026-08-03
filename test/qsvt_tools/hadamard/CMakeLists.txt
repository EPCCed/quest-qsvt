add_library(qsvt_hadamard_test_access INTERFACE)
target_sources(
	qsvt_hadamard_test_access
	INTERFACE
		FILE_SET qsvt_hadamard_test_headers
		TYPE HEADERS
		BASE_DIRS "${CMAKE_SOURCE_DIR}/src/qsvt_tools/src"
		FILES
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/prepared_transform_stages.hpp"
)

add_executable(unit_tests_hadamard)
target_sources(unit_tests_hadamard PRIVATE hadamard_tests.cpp)
target_link_libraries(
	unit_tests_hadamard
	PRIVATE
		quest_qsvt::quest_qsvt_warnings
		quest_qsvt::quest_qsvt_options
		quest_test_runner
		quest_qsvt::quest_test_support
		qsvt_hadamard_test_access
		Eigen3::Eigen
		range-v3::range-v3
		fmt::fmt-header-only
		spdlog::spdlog_header_only
		quest_qsvt::hadamard
		quest_qsvt::utilities
		quest_qsvt::qsvt_config
		QuEST::QuEST
)
if(MPI_FOUND)
	target_link_libraries(unit_tests_hadamard PRIVATE MPI::MPI_CXX)
endif()
qsvt_test_pin_runtime_output(unit_tests_hadamard)

add_executable(hadamard_public_header_test hadamard_public_header_test.cpp)
target_link_libraries(
	hadamard_public_header_test
	PRIVATE
		quest_qsvt::hadamard
		quest_qsvt::quest_qsvt_warnings
		quest_qsvt::quest_qsvt_options
)
qsvt_test_pin_runtime_output(hadamard_public_header_test)
add_test(
	NAME unittests.hadamard.public_header.compile_link
	COMMAND hadamard_public_header_test
)

add_executable(hadamard_lifecycle_test hadamard_lifecycle_test.cpp)
target_link_libraries(
	hadamard_lifecycle_test
	PRIVATE
		quest_qsvt::hadamard
		quest_qsvt::quest_qsvt_warnings
		quest_qsvt::quest_qsvt_options
)
qsvt_test_pin_runtime_output(hadamard_lifecycle_test)
add_test(
	NAME unittests.hadamard.lifecycle.process_isolated
	COMMAND hadamard_lifecycle_test
)

catch_discover_tests(
	unit_tests_hadamard
	TEST_PREFIX "unittests.hadamard."
	REPORTER XML
	OUTPUT_DIR "${QSVT_TOOLS_TEST_BINARY_DIR}"
	OUTPUT_PREFIX "unittests.hadamard."
	OUTPUT_SUFFIX .xml
)

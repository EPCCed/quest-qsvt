add_executable(unit_tests_nlft_executor_roots)
target_sources(
	unit_tests_nlft_executor_roots
	PRIVATE contract_tests.cpp
			publication_tests.cpp
			resource_tests.cpp
			scheduled_tests.cpp
			topology_tests.cpp
			test_support.hpp
)
target_link_libraries(
	unit_tests_nlft_executor_roots
	PRIVATE quest_qsvt::quest_qsvt_warnings
			quest_qsvt::quest_qsvt_options
			Catch2::Catch2WithMain
			qsp_utils
)
qsp_limit_template_test_compilation(unit_tests_nlft_executor_roots)
set_target_properties(
	unit_tests_nlft_executor_roots
	PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/.."
)
catch_discover_tests(
	unit_tests_nlft_executor_roots
	TEST_PREFIX
	"unittests.nlft_executor_roots."
	REPORTER
	XML
	WORKING_DIRECTORY
	"${CMAKE_CURRENT_BINARY_DIR}/.."
	OUTPUT_DIR
	"${CMAKE_CURRENT_BINARY_DIR}/.."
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
			WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/.."
	)
endforeach()

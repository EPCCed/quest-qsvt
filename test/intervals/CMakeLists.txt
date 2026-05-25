add_executable(unit_tests_intervals)
target_sources(unit_tests_intervals PRIVATE unit_tests_intervals.cpp)
target_link_libraries(
	unit_tests_intervals
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Catch2::Catch2WithMain
					quest_qsvt::intervals
)

catch_discover_tests(
	unit_tests_intervals
	TEST_PREFIX
	"unittests.intervals."
	REPORTER
	XML
	OUTPUT_DIR
	.
	OUTPUT_PREFIX
	"unittests.intervals."
	OUTPUT_SUFFIX
	.xml
)

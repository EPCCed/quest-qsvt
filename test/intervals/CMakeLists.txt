add_executable(unit_tests_intervals)

if(CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
	set(_quest_qsvt_required_rounding_option "-frounding-math")

	get_target_property(_quest_qsvt_intervals_alias_target quest_qsvt::intervals ALIASED_TARGET)
	if(NOT _quest_qsvt_intervals_alias_target STREQUAL "intervals")
		message(
			FATAL_ERROR
				"quest_qsvt::intervals must alias the intervals target for interval tests"
		)
	endif()

	foreach(_quest_qsvt_interval_option_property IN ITEMS COMPILE_OPTIONS INTERFACE_COMPILE_OPTIONS)
		get_target_property(
			_quest_qsvt_interval_options
			intervals
			${_quest_qsvt_interval_option_property}
		)
		if(NOT _quest_qsvt_interval_options)
			set(_quest_qsvt_interval_options "")
		endif()

		if(NOT _quest_qsvt_required_rounding_option IN_LIST _quest_qsvt_interval_options)
			message(
				FATAL_ERROR
					"intervals target must expose ${_quest_qsvt_required_rounding_option} "
					"through ${_quest_qsvt_interval_option_property} for directed rounding tests"
			)
		endif()
	endforeach()
endif()

target_sources(
	unit_tests_intervals
	PRIVATE unit_tests_interval_aggregate.cpp
			unit_tests_interval_traits.cpp
			unit_tests_interval_rounding.cpp
			unit_tests_interval_core.cpp
			unit_tests_interval_set_ops.cpp
			unit_tests_interval_set.cpp
			unit_tests_interval_logic.cpp
			unit_tests_interval_sign.cpp
			unit_tests_interval_constraints.cpp
			unit_tests_interval_decorated.cpp
			unit_tests_interval_arithmetic.cpp
			unit_tests_interval_oracles.cpp
			unit_tests_interval_math.cpp
			unit_tests_interval_decorated_ops.cpp
			unit_tests_interval_format.cpp
			unit_tests_interval_parse.cpp
)
target_link_libraries(
	unit_tests_intervals
	PRIVATE quest_qsvt::quest_qsvt_warnings
					quest_qsvt::quest_qsvt_options
					Boost::boost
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

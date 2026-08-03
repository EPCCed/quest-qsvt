add_test(
	NAME cmake.required_intervals.rejects_disabled
	COMMAND "${CMAKE_COMMAND}"
		-D "SOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/required_intervals_fixture"
		-D "BINARY_DIR=${QSVT_TOOLS_TEST_BINARY_DIR}/required-intervals-fixture"
		-D "QUEST_QSVT_SOURCE_DIR=${CMAKE_SOURCE_DIR}"
		-P "${CMAKE_CURRENT_SOURCE_DIR}/required_intervals_fixture/run.cmake"
)

function(add_compile_failure_test name target diagnostic)
	add_test(
		NAME "cmake.compile_failure.${name}"
		COMMAND "${CMAKE_COMMAND}"
			-D "BINARY_DIR=${CMAKE_BINARY_DIR}"
			-D "CONFIG=$<CONFIG>"
			-D "TARGET=${target}"
			-D "EXPECTED_DIAGNOSTIC=${diagnostic}"
			-P "${CMAKE_CURRENT_SOURCE_DIR}/compile_failure_fixture/run.cmake"
	)
endfunction()

add_library(
	circuit_projector_factory_admission_probe
	OBJECT EXCLUDE_FROM_ALL
	circuit_projector_factory_admission_probe.cpp
)
target_link_libraries(
	circuit_projector_factory_admission_probe
	PRIVATE quest_qsvt::circuit_core
)
add_compile_failure_test(
	projector_factory_admission
	circuit_projector_factory_admission_probe
	"private"
)

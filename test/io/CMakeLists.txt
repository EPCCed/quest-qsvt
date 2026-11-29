quest_qsvt_find_io_dependencies()
find_package(Python3 3.12 COMPONENTS Interpreter REQUIRED)

# HDF5 fixtures are generated at build time from a small Python script.
set(fixture_dir "${CMAKE_CURRENT_BINARY_DIR}/fixtures")
add_custom_command(
	OUTPUT "${fixture_dir}/h5.stamp"
	COMMAND "${CMAKE_COMMAND}" -E make_directory "${fixture_dir}"
	COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/../data/gen_h5_fixtures.py"
			"${fixture_dir}"
	COMMAND "${CMAKE_COMMAND}" -E touch "${fixture_dir}/h5.stamp"
	DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../data/gen_h5_fixtures.py"
	COMMENT "Generating HDF5 test fixtures"
	VERBATIM
)
add_custom_target(h5_fixtures DEPENDS "${fixture_dir}/h5.stamp")

quest_qsvt_add_test(
	unit_tests_io
	SOURCES unit_tests_h5_loader.cpp unit_tests_json_reader.cpp unit_tests_state_vector_io.cpp
	LIBRARIES h5_reader reader_common json_reader state_vector_io h5pp::h5pp
)
target_compile_definitions(unit_tests_io PRIVATE H5_FIXTURE_DIR="${fixture_dir}")
add_dependencies(unit_tests_io h5_fixtures)

quest_qsvt_find_io_dependencies()

get_filename_component(DRIVER_TEST_DATA_DIR "${CMAKE_CURRENT_LIST_DIR}/../data" ABSOLUTE)
set(QSVT_CLI_TEST_MATRIX "${DRIVER_TEST_DATA_DIR}/matrices/orig/cavity-pc-4x4-i10.h5")
set(CLI_TEST_DATA_DIR "${QSVT_DRIVER_CLI_FIXTURE_DIR}")
set(QSVT_CLI_TEST_QSP "${CLI_TEST_DATA_DIR}/half_x.json")
set(CLI_TEST_STATE "${CLI_TEST_DATA_DIR}/basis_2_0.h5")
set(CLI_TEST_IDENTITY "${CLI_TEST_DATA_DIR}/identity_2.h5")

add_subdirectory(qsvt)
add_subdirectory(hadamard)

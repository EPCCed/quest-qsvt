add_executable(hadamard_test_bin)
target_sources(hadamard_test_bin PRIVATE main.cpp)
target_link_libraries(
	hadamard_test_bin
	PRIVATE quest_qsvt::quest_qsvt_options
					quest_qsvt::quest_qsvt_warnings
					quest_qsvt::hadamard_driver
					CLI11::CLI11
)
set_target_properties(
	hadamard_test_bin
	PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/.."
)

if(OpenMP_FOUND)
	target_link_libraries(hadamard_test_bin PRIVATE OpenMP::OpenMP_CXX)
endif()
if(MPI_FOUND)
	target_link_libraries(hadamard_test_bin PRIVATE MPI::MPI_CXX)
endif()

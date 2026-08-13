add_executable(unit_tests_pauli)
target_sources(unit_tests_pauli PRIVATE pauli_decomposer_tests.cpp)
target_link_libraries(
	unit_tests_pauli
	PRIVATE
		quest_qsvt::quest_qsvt_warnings
		quest_qsvt::quest_qsvt_options
		Catch2::Catch2WithMain
		quest_qsvt::quest_test_support
		Eigen3::Eigen
		range-v3::range-v3
		fmt::fmt-header-only
		spdlog::spdlog_header_only
		quest_qsvt::transforms
		quest_qsvt::utilities
		quest_qsvt::qsvt_config
)
if(MPI_FOUND)
	target_link_libraries(unit_tests_pauli PRIVATE MPI::MPI_CXX)
endif()
qsvt_test_pin_runtime_output(unit_tests_pauli)
catch_discover_tests(
	unit_tests_pauli
	TEST_PREFIX "unittests."
	REPORTER XML
	OUTPUT_DIR "${QSVT_TOOLS_TEST_BINARY_DIR}"
	OUTPUT_PREFIX "unittests."
	OUTPUT_SUFFIX .xml
)

if(OpenMP_CXX_FOUND)
	add_executable(pauli_openmp_allocation_probe)
	target_sources(
		pauli_openmp_allocation_probe
		PRIVATE pauli_openmp_allocation_probe.cpp
	)
	target_link_libraries(
		pauli_openmp_allocation_probe
		PRIVATE quest_qsvt::transforms
	)
	qsvt_test_pin_runtime_output(pauli_openmp_allocation_probe)
	add_test(
		NAME unittests.pauli.openmp_region_performs_no_heap_allocation
		COMMAND pauli_openmp_allocation_probe
	)
endif()

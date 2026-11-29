# Tests below may include production-private QSVT headers and the shared dense
# reference implementations in support/.
add_library(qsvt_test_support INTERFACE)
target_include_directories(
	qsvt_test_support
	INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}"
			  "${PROJECT_SOURCE_DIR}/src/qsvt_tools/src"
			  "${PROJECT_SOURCE_DIR}/src/qsvt_tools/src/circuit"
)

quest_qsvt_add_test(
	unit_tests_circuit_core
	SOURCES
		circuit/circuit_expression_tests.cpp
		circuit/circuit_freeze_tests.cpp
		circuit/circuit_inspection_tests.cpp
		circuit/circuit_payload_tests.cpp
		circuit/circuit_values_tests.cpp
		circuit/gate_registry_tests.cpp
		circuit/recording_backend_tests.cpp
	LIBRARIES quest_qsvt::circuit_core qsvt_test_support
)

quest_qsvt_add_test(
	unit_tests_encoding HEAVY
	SOURCES
		encoding/block_encoding_tests.cpp
		encoding/matrix_square_root_tests.cpp
		encoding/projected_unitary_encoding_tests.cpp
		pauli/pauli_decomposer_tests.cpp
	LIBRARIES quest_qsvt::transforms quest_qsvt::utilities quest_qsvt::qsvt_config
)

if(NOT quest_qsvt_ENABLE_QUEST)
	return()
endif()

quest_qsvt_add_test(
	unit_tests_quest_executor QUEST
	SOURCES
		executor/quest_executor_differential_tests.cpp
		executor/quest_executor_execution_tests.cpp
		executor/quest_executor_gate_conformance_tests.cpp
		executor/quest_executor_lowering_tests.cpp
		executor/quest_executor_numerical_tests.cpp
	LIBRARIES qsvt_quest_executor qsvt_test_support
)

quest_qsvt_add_test(
	unit_tests_qsvt_transforms QUEST HEAVY
	SOURCES
		transforms/error_analysis_tests.cpp
		transforms/gqsvt_direct_execution_tests.cpp
		transforms/gqsvt_direct_tests.cpp
		transforms/gqsvt_hermitianized_execution_tests.cpp
		transforms/gqsvt_hermitianized_tests.cpp
		transforms/gqsvt_multiplication_execution_tests.cpp
		transforms/gqsvt_multiplication_tests.cpp
		transforms/standard_qsvt_execution_tests.cpp
		transforms/standard_qsvt_tests.cpp
		transforms/transform_execution_tests.cpp
	LIBRARIES qsvt_quest_diagnostics qsp_solver qsvt_test_support
)

quest_qsvt_add_test(
	unit_tests_hadamard QUEST
	SOURCES hadamard/hadamard_tests.cpp
	LIBRARIES quest_qsvt::hadamard qsvt_test_support
)

if(quest_qsvt_ENABLE_MPI_TESTS)
	if(NOT MPIEXEC_EXECUTABLE)
		message(FATAL_ERROR "quest_qsvt_ENABLE_MPI_TESTS requires an MPI launcher")
	endif()
	add_executable(quest_executor_mpi_test executor/quest_executor_mpi_test.cpp)
	target_link_libraries(
		quest_executor_mpi_test
		PRIVATE quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
				quest_qsvt::quest_executor Eigen3::Eigen fmt::fmt-header-only MPI::MPI_CXX
	)
	add_test(
		NAME quest_executor_mpi.two_rank
		COMMAND "${MPIEXEC_EXECUTABLE}" ${MPIEXEC_NUMPROC_FLAG} 2 ${MPIEXEC_PREFLAGS}
				$<TARGET_FILE:quest_executor_mpi_test> ${MPIEXEC_POSTFLAGS}
	)
	set_tests_properties(
		quest_executor_mpi.two_rank
		PROPERTIES PROCESSORS 2 RUN_SERIAL TRUE TIMEOUT 60
				   ENVIRONMENT "OMP_NUM_THREADS=1"
	)
endif()

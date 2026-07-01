add_library(qsvt_tools)

add_library(quest_qsvt::qsvt_tools ALIAS qsvt_tools)
target_link_libraries(qsvt_tools PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(qsvt_tools PUBLIC fmt::fmt-header-only)
target_link_libraries(qsvt_tools PUBLIC spdlog::spdlog_header_only)
target_link_libraries(qsvt_tools PUBLIC Eigen3::Eigen)
target_link_libraries(qsvt_tools PUBLIC range-v3::range-v3)

target_link_libraries(qsvt_tools PUBLIC utilities)
target_link_libraries(qsvt_tools PRIVATE quest_qsvt::quest)
target_link_libraries(qsvt_tools PUBLIC qsvt_config)
target_link_libraries(qsvt_tools PUBLIC convert)

target_sources(
	qsvt_tools
	PUBLIC FILE_SET
				 qsvt_modules
				 TYPE
				 CXX_MODULES
				 FILES
		qsvt_tools.ixx
		      include/gqsvt.ixx
				 include/base.ixx
				 include/circuit.ixx
		include/circuit/core.ixx
		include/circuit/detail.ixx
		include/circuit/utils.ixx
		include/standard_qsvt.ixx
				 include/encoding.ixx
				 include/encoding/block_encoding.ixx
				 include/encoding/hermitianisation.ixx
				 include/encoding/projected_unitary_encoding.ixx
		include/sampling.ixx
				 include/sampling/channel.ixx
				 include/sampling/ensemble.ixx
				 include/sampling/stochastic.ixx
				 include/gates.ixx
				 include/gates/base.ixx
				 include/gates/controlled.ixx
				 include/gates/multi_qubit.ixx
				 include/gates/projector.ixx
				 include/gates/single_qubit.ixx
				 include/gates/variant.ixx
				 include/hadamard.ixx
				 include/pauli_decomposer.ixx
	PRIVATE src/base.cpp
					src/circuit/factories.cpp
					src/circuit/gate_transforms.cpp
					src/circuit/gqsvt_builders.cpp
					src/circuit/layouts.cpp
					src/circuit/standard_builders.cpp
					src/circuit_utils.cpp
					src/projected_unitary_encoding.cpp
					src/standard_qsvt.cpp
					src/gates.cpp
					src/hadamard.cpp
					src/pauli_decomposer.cpp
)

if(OpenMP_FOUND)
	target_link_libraries(qsvt_tools PRIVATE OpenMP::OpenMP_CXX)
endif()
if(MPI_FOUND)
	target_link_libraries(qsvt_tools PRIVATE MPI::MPI_CXX)
endif()

if(BLAS_FOUND)
	target_link_libraries(qsvt_tools PUBLIC BLAS::BLAS)
endif()
if(LAPACK_FOUND)
	target_link_libraries(qsvt_tools PUBLIC LAPACK::LAPACK)
endif()

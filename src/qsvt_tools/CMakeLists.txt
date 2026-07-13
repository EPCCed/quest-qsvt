add_library(qsvt_tools)

add_library(quest_qsvt::qsvt_tools ALIAS qsvt_tools)
target_link_libraries(qsvt_tools PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(qsvt_tools PUBLIC fmt::fmt-header-only)
target_link_libraries(qsvt_tools PUBLIC spdlog::spdlog_header_only)
target_link_libraries(qsvt_tools PUBLIC Eigen3::Eigen)
target_link_libraries(qsvt_tools PUBLIC range-v3::range-v3)

target_link_libraries(qsvt_tools PUBLIC utilities)
target_link_libraries(qsvt_tools PRIVATE QuEST::QuEST)
target_link_libraries(qsvt_tools PUBLIC qsvt_config)
target_link_libraries(qsvt_tools PUBLIC convert)
target_link_libraries(qsvt_tools PUBLIC qsp_phase_conventions)

target_sources(
	qsvt_tools
	PUBLIC FILE_SET
				 qsvt_headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 include
				 FILES
				 include/qsvt.hpp
				 include/base.hpp
				 include/circuit.hpp
				 include/error_analysis.hpp
				 include/matrix_payload.hpp
				 include/circuit_utils.hpp
				 include/standard_qsvt.hpp
				 include/encoding/block_encoding.hpp
				 include/encoding/hermitianization.hpp
				 include/encoding/projected_unitary_encoding.hpp
				 include/sampling/channel.hpp
				 include/sampling/ensemble.hpp
				 include/sampling/stochastic.hpp
				 include/gates.hpp
				 include/gates/base.hpp
				 include/gates/controlled.hpp
				 include/gates/multi_qubit.hpp
				 include/gates/projector.hpp
				 include/gates/single_qubit.hpp
				 include/gates/variant.hpp
				 include/hadamard.hpp
				 include/pauli_decomposer.hpp
)

target_sources(
	qsvt_tools
	PRIVATE src/base.cpp
					src/error_analysis.cpp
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

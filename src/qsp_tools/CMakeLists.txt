# Utils
add_subdirectory(utils)

# Solver
add_subdirectory(solvers)

add_library(qsp_tools)

add_library(quest_qsvt::qsp_tools ALIAS qsp_tools)
target_link_libraries(qsp_tools PRIVATE quest_qsvt_options quest_qsvt_warnings)

target_link_libraries(qsp_tools PUBLIC qsp_utils)
target_link_libraries(qsp_tools PUBLIC qsp_solver)
target_link_libraries(qsp_tools PUBLIC utilities)
target_link_libraries(qsp_tools PUBLIC qsvt_config)

target_sources(
	qsp_tools
	PUBLIC FILE_SET
				 qsp_headers
				 TYPE
				 HEADERS
				 FILES
				 qsp.hpp
)

target_sources(qsp_tools PRIVATE qsp.cpp)

if(OpenMP_FOUND)
	target_link_libraries(qsp_tools PUBLIC OpenMP::OpenMP_CXX)
endif()
if(MPI_FOUND)
	target_link_libraries(qsp_tools PUBLIC MPI::MPI_CXX)
endif()

if(BLAS_FOUND)
	target_link_libraries(qsp_tools PUBLIC BLAS::BLAS)
endif()
if(LAPACK_FOUND)
	target_link_libraries(qsp_tools PUBLIC LAPACK::LAPACK)
endif()

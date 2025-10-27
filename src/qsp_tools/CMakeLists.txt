# Utils
add_subdirectory(utils)

# Solver
add_subdirectory(solvers)

add_library(qsp_tools)

add_library(quest_qsvt::qsp_tools ALIAS qsp_tools)
target_link_libraries(qsp_tools PRIVATE quest_qsvt_options quest_qsvt_warnings)

target_link_libraries(qsp_tools PRIVATE qsp_utils)
target_link_libraries(qsp_tools PRIVATE qsp_solver)
target_link_libraries(qsp_tools PRIVATE utilities)
target_link_libraries(qsp_tools PRIVATE qsvt_config)

target_sources(qsp_tools
		PUBLIC
		FILE_SET cxx_modules TYPE CXX_MODULES
		FILES
		qsp.ixx

		PRIVATE
		qsp.cpp
)

if (OpenMP_FOUND)
	target_link_libraries(qsp_tools PRIVATE OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
	target_link_libraries(qsp_tools PRIVATE MPI::MPI_CXX)
endif ()

if (BLAS_FOUND)
	target_link_libraries(qsp_tools PRIVATE BLAS::BLAS)
endif ()
if (LAPACK_FOUND)
	target_link_libraries(qsp_tools PRIVATE LAPACK::LAPACK)
endif ()

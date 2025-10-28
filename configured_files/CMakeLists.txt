# A very simple example of a configured file that might need to be
# converted to one that is publicly installed in the case that
# you are developing a library
configure_file(
    config.hpp.in
    "${CMAKE_BINARY_DIR}/configured_files/include/config/config.hpp"
    ESCAPE_QUOTES
)

add_library(qsvt_config INTERFACE)
add_library(quest_qsvt::qsvt_config ALIAS qsvt_config)
target_link_libraries(qsvt_config INTERFACE quest_qsvt_options quest_qsvt_warnings)

if (BLAS_FOUND AND LAPACK_FOUND)
	set(EIGEN_USE_BLAS ON)
	set(EIGEN_USE_LAPACKE ON)
	target_link_libraries(qsvt_config INTERFACE BLAS::BLAS LAPACK::LAPACK)
endif ()

configure_file(
		eigen.hpp.in
		"${CMAKE_BINARY_DIR}/configured_files/include/config/eigen.hpp"
)

target_sources(qsvt_config
		INTERFACE
		FILE_SET generated_headers TYPE HEADERS
		BASE_DIRS "${CMAKE_BINARY_DIR}/configured_files/include"
		FILES
		"${CMAKE_BINARY_DIR}/configured_files/include/config/config.hpp"
		"${CMAKE_BINARY_DIR}/configured_files/include/config/eigen.hpp"
)

if (OpenMP_FOUND)
	target_link_libraries(qsvt_config INTERFACE OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
	target_link_libraries(qsvt_config INTERFACE MPI::MPI_CXX)
endif ()
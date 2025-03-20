add_library(utilities INTERFACE)

add_library(rr_qsvt::utilities ALIAS utilities)
target_link_libraries(utilities INTERFACE rr_qsvt_options rr_qsvt_warnings)
target_link_libraries(utilities INTERFACE fmt::fmt-header-only)
target_link_libraries(utilities INTERFACE Eigen3::Eigen)
target_link_libraries(utilities INTERFACE qsvt_config)
target_link_libraries(utilities INTERFACE FFTW3::fftw3)
target_link_libraries(utilities INTERFACE FFTW3::fftw3f)
target_link_libraries(utilities INTERFACE FFTW3::fftw3l)


target_sources(utilities
		INTERFACE
		FILE_SET headers TYPE HEADERS
		BASE_DIRS include
		FILES include/formatter.hpp
		include/matrices.hpp
		include/utilities.hpp
		include/dct.hpp
)

if (OpenMP_FOUND)
	target_link_libraries(utilities INTERFACE OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
	target_link_libraries(utilities INTERFACE MPI::MPI_CXX)
endif ()


add_library(convert)

add_library(rr_qsvt::convert ALIAS convert)
target_link_libraries(convert PRIVATE rr_qsvt_options rr_qsvt_warnings)
target_link_libraries(convert PRIVATE fmt::fmt-header-only)
target_link_libraries(convert PRIVATE Eigen3::Eigen)
target_link_libraries(convert PRIVATE QuEST::QuEST)
target_link_libraries(convert PRIVATE qsvt_config)

target_sources(convert
		PUBLIC
		FILE_SET headers TYPE HEADERS
		BASE_DIRS include
		FILES include/conversion.hpp
)

target_sources(convert
		PRIVATE
		src/conversion.cpp
)

if (OpenMP_FOUND)
	target_link_libraries(convert PUBLIC OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
	target_link_libraries(convert PUBLIC MPI::MPI_CXX)
endif ()
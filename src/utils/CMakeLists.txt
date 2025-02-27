add_library(utilities)

add_library(rr_qsvt::utilities ALIAS utilities)
target_link_libraries(utilities PRIVATE rr_qsvt_options rr_qsvt_warnings)
target_link_libraries(utilities PRIVATE fmt::fmt)
target_link_libraries(utilities PRIVATE Eigen3::Eigen)
target_link_libraries(utilities PRIVATE qsvt_config)

target_sources(utilities
		PUBLIC
		FILE_SET cxx_modules TYPE CXX_MODULES
		FILES formatter.ixx
		utilities.ixx
		matrices.ixx
)

if (OpenMP_FOUND)
	target_link_libraries(utilities PUBLIC OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
	target_link_libraries(utilities PUBLIC MPI::MPI_CXX)
endif ()


add_library(convert)

add_library(rr_qsvt::convert ALIAS convert)
target_link_libraries(convert PRIVATE rr_qsvt_options rr_qsvt_warnings)
target_link_libraries(convert PRIVATE fmt::fmt)
target_link_libraries(convert PRIVATE Eigen3::Eigen)
target_link_libraries(convert PRIVATE quest)
target_link_libraries(convert PRIVATE qsvt_config)

target_sources(convert
		PUBLIC
		FILE_SET cxx_modules TYPE CXX_MODULES
		FILES conversion.ixx
)

target_sources(convert PRIVATE conversion.cpp)

if (OpenMP_FOUND)
	target_link_libraries(convert PUBLIC OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
	target_link_libraries(convert PUBLIC MPI::MPI_CXX)
endif ()
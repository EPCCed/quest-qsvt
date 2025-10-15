add_library(utilities INTERFACE)

add_library(quest_qsvt::utilities ALIAS utilities)
target_link_libraries(utilities INTERFACE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(utilities INTERFACE Eigen3::Eigen)
target_link_libraries(utilities INTERFACE range-v3::range-v3)
target_link_libraries(utilities INTERFACE qsvt_config)
target_link_libraries(utilities INTERFACE fmt::fmt)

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

add_library(quest_qsvt::convert ALIAS convert)
target_link_libraries(convert PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(convert PUBLIC Eigen3::Eigen)
target_link_libraries(convert PRIVATE QuEST::QuEST)
target_link_libraries(convert PUBLIC range-v3::range-v3)
target_link_libraries(convert PUBLIC qsvt_config)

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

# Matlab loader library
add_library(matlab_loader)

add_library(quest_qsvt::matlab_loader ALIAS matlab_loader)
target_link_libraries(matlab_loader PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(matlab_loader PUBLIC Eigen3::Eigen)
target_link_libraries(matlab_loader PUBLIC qsvt_config)
target_link_libraries(matlab_loader PRIVATE PkgConfig::matio)
target_link_libraries(matlab_loader PRIVATE HDF5::HDF5)
target_link_libraries(matlab_loader PUBLIC fmt::fmt)
target_link_libraries(matlab_loader PUBLIC spdlog::spdlog)
target_link_libraries(matlab_loader PUBLIC range-v3::range-v3)

target_sources(matlab_loader
		PUBLIC
		FILE_SET headers TYPE HEADERS
		BASE_DIRS include
		FILES include/matlab_loader.hpp
)

target_sources(matlab_loader
		PRIVATE
		src/matlab_loader.cpp
)

if (OpenMP_FOUND)
	target_link_libraries(convert PUBLIC OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
	target_link_libraries(convert PUBLIC MPI::MPI_CXX)
endif ()

# Numpy loader library
add_library(numpy_loader)

add_library(quest_qsvt::numpy_loader ALIAS numpy_loader)
target_link_libraries(numpy_loader PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(numpy_loader PUBLIC Eigen3::Eigen)
target_link_libraries(numpy_loader PRIVATE qsvt_config)
target_link_libraries(numpy_loader PRIVATE HDF5::HDF5)
target_link_libraries(numpy_loader PUBLIC h5pp::h5pp)
target_link_libraries(numpy_loader PRIVATE fmt::fmt)
target_link_libraries(numpy_loader PRIVATE spdlog::spdlog)
target_link_libraries(numpy_loader PRIVATE range-v3::range-v3)

target_sources(numpy_loader
		PUBLIC
		FILE_SET headers TYPE HEADERS
		BASE_DIRS include
		FILES
		include/numpy_loader.hpp
)

target_sources(numpy_loader
		PRIVATE
		src/numpy_loader.cpp
)

if (OpenMP_FOUND)
	target_link_libraries(numpy_loader PUBLIC OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
	target_link_libraries(numpy_loader PUBLIC MPI::MPI_CXX)
endif ()
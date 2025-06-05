add_library(utilities INTERFACE)

add_library(quest_qsvt::utilities ALIAS utilities)
target_link_libraries(utilities INTERFACE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(utilities INTERFACE fmt::fmt)
target_link_libraries(utilities INTERFACE Eigen3::Eigen)
target_link_libraries(utilities INTERFACE range-v3::range-v3)
target_link_libraries(utilities INTERFACE qsvt_config)


target_sources(utilities
		INTERFACE
		FILE_SET headers TYPE HEADERS
		BASE_DIRS include
		FILES include/formatter.hpp
		include/matrices.hpp
		include/utilities.hpp
		include/dct.hpp
		include/matlab_loader.hpp
)

if (OpenMP_FOUND)
	target_link_libraries(utilities INTERFACE OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
	target_link_libraries(utilities INTERFACE MPI::MPI_CXX)
endif ()


add_library(convert)

add_library(quest_qsvt::convert ALIAS convert)
target_link_libraries(convert PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(convert PRIVATE fmt::fmt)
target_link_libraries(convert PRIVATE Eigen3::Eigen)
target_link_libraries(convert PRIVATE QuEST::QuEST)
target_link_libraries(convert PRIVATE range-v3::range-v3)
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

# Matlab loader library
add_library(matlab_loader)

add_library(quest_qsvt::matlab_loader ALIAS matlab_loader)
target_link_libraries(matlab_loader PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(matlab_loader PRIVATE Eigen3::Eigen)
target_link_libraries(matlab_loader PRIVATE qsvt_config)
target_link_libraries(matlab_loader PRIVATE PkgConfig::matio)
target_link_libraries(matlab_loader PRIVATE HDF5::HDF5)
target_link_libraries(matlab_loader PRIVATE fmt::fmt)
target_link_libraries(matlab_loader PRIVATE spdlog::spdlog)
target_link_libraries(matlab_loader PRIVATE range-v3::range-v3)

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
	target_link_libraries(convert PRIVATE OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
	target_link_libraries(convert PRIVATE MPI::MPI_CXX)
endif ()
add_library(utilities INTERFACE)

add_library(quest_qsvt::utilities ALIAS utilities)
target_link_libraries(utilities INTERFACE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(utilities INTERFACE Eigen3::Eigen)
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

# Matlab loader library
add_library(matlab_loader)

add_library(quest_qsvt::matlab_loader ALIAS matlab_loader)
target_link_libraries(matlab_loader PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(matlab_loader PRIVATE Eigen3::Eigen)
target_link_libraries(matlab_loader PRIVATE qsvt_config)
target_link_libraries(matlab_loader PUBLIC PkgConfig::matio)
target_link_libraries(matlab_loader PUBLIC hdf5::hdf5-static hdf5::hdf5_hl-static)
target_link_libraries(matlab_loader PRIVATE spdlog::spdlog)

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
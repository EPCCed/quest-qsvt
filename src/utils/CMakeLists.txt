add_library(utilities INTERFACE)

add_library(quest_qsvt::utilities ALIAS utilities)
target_link_libraries(utilities INTERFACE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(utilities INTERFACE Eigen3::Eigen)
target_link_libraries(utilities INTERFACE range-v3::range-v3)
target_link_libraries(utilities INTERFACE qsvt_config)
target_link_libraries(utilities INTERFACE fmt::fmt-header-only)
target_include_directories(
	utilities
	INTERFACE
		$<BUILD_INTERFACE:${POCKETFFT_INCLUDE_DIRS}>
		$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/quest_qsvt/third_party>
)

target_sources(
	utilities
	INTERFACE FILE_SET
						utils_headers
						TYPE
						HEADERS
						BASE_DIRS
						include
						FILES
						include/formatter.hpp
						include/matrices.hpp
						include/utilities.hpp
						include/dct.hpp
)

if(OpenMP_FOUND)
	target_link_libraries(utilities INTERFACE OpenMP::OpenMP_CXX)
endif()
if(MPI_FOUND)
	target_link_libraries(utilities INTERFACE MPI::MPI_CXX)
endif()

if(quest_qsvt_ENABLE_QUEST)
add_library(convert)

add_library(quest_qsvt::convert ALIAS convert)
target_link_libraries(convert PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(convert PUBLIC Eigen3::Eigen)
target_link_libraries(convert PRIVATE QuEST::QuEST)
target_link_libraries(convert PUBLIC range-v3::range-v3)
target_link_libraries(convert PUBLIC qsvt_config)

target_sources(
	convert
	PUBLIC FILE_SET
				 utils_headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 include
				 FILES
				 include/conversion.hpp
)

target_sources(convert PRIVATE src/conversion.cpp)
endif()

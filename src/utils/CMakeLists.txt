add_library(utilities OBJECT)

add_library(quest_qsvt::utilities ALIAS utilities)
target_link_libraries(utilities PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(utilities PUBLIC Eigen3::Eigen)
target_link_libraries(utilities PUBLIC range-v3::range-v3)
target_link_libraries(utilities PUBLIC qsvt_config)
target_link_libraries(utilities PUBLIC fmt::fmt-header-only)
target_include_directories(utilities PUBLIC ${POCKETFFT_INCLUDE_DIRS})

target_sources(
	utilities
		PUBLIC FILE_SET
						utils_modules
						TYPE
						CXX_MODULES
						BASE_DIRS
						include
						FILES
						include/formatter.ixx
						include/matrices.ixx
						include/utilities.ixx
						include/dct.ixx
)

if(OpenMP_FOUND)
	target_link_libraries(utilities PUBLIC OpenMP::OpenMP_CXX)
endif()
if(MPI_FOUND)
	target_link_libraries(utilities PUBLIC MPI::MPI_CXX)
endif()

add_library(convert OBJECT)

add_library(quest_qsvt::convert ALIAS convert)
target_link_libraries(convert PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(convert PUBLIC Eigen3::Eigen)
target_link_libraries(convert PUBLIC quest)
target_link_libraries(convert PUBLIC range-v3::range-v3)
target_link_libraries(convert PUBLIC qsvt_config)

target_sources(
	convert
	PUBLIC FILE_SET
		utils_modules
				 TYPE
		CXX_MODULES
				 BASE_DIRS
				 include
				 FILES
				 include/conversion.ixx
	PRIVATE src/conversion.cpp)

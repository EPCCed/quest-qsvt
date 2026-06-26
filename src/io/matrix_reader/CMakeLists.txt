# Matrix loader library
add_library(matrix_reader OBJECT)

add_library(quest_qsvt::matrix_reader ALIAS matrix_reader)
target_link_libraries(matrix_reader PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(matrix_reader PUBLIC Eigen3::Eigen)
target_link_libraries(matrix_reader PRIVATE qsvt_config)
target_link_libraries(matrix_reader PUBLIC fmt::fmt-header-only)
target_link_libraries(matrix_reader PUBLIC spdlog::spdlog_header_only)
target_link_libraries(matrix_reader PUBLIC range-v3::range-v3)
target_link_libraries(matrix_reader PRIVATE h5pp::h5pp)

target_sources(
	matrix_reader
	PUBLIC FILE_SET
		io_module
		TYPE
		CXX_MODULES
				 BASE_DIRS
				 include
				 FILES
				 include/matrix_reader.ixx
				 include/reader_common.ixx
		         include/h5_reader.ixx

		PRIVATE
		src/matrix_reader.cpp
		src/h5_reader.cpp
		src/reader_common.cpp
)

if(OpenMP_FOUND)
	target_link_libraries(matrix_reader PUBLIC OpenMP::OpenMP_CXX)
endif()
if(MPI_FOUND)
	target_link_libraries(matrix_reader PUBLIC MPI::MPI_CXX)
endif()

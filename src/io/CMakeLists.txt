add_subdirectory(matrix_reader)
add_subdirectory(json_reader)
add_subdirectory(state_vector)
add_subdirectory(block_encoding)

add_library(io_manager OBJECT)
add_library(quest_qsvt::io_manager ALIAS io_manager)

target_sources(
	io_manager
	PUBLIC FILE_SET
		io_module
		TYPE
		CXX_MODULES
				 FILES
				 io_manager.ixx
	PRIVATE io_manager.cpp
)

target_link_libraries(io_manager PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(io_manager PRIVATE qsvt_config)
target_link_libraries(
	io_manager
	PUBLIC json_reader
				 reader_common
				 matrix_reader
				 state_vector_io
				 block_encoding_io
)

target_link_libraries(io_manager PRIVATE fmt::fmt-header-only)
target_link_libraries(io_manager PRIVATE spdlog::spdlog_header_only)
target_link_libraries(io_manager PRIVATE h5pp::h5pp)
target_link_libraries(io_manager PUBLIC Eigen3::Eigen)

if(OpenMP_FOUND)
	target_link_libraries(io_manager PUBLIC OpenMP::OpenMP_CXX)
endif()
if(MPI_FOUND)
	target_link_libraries(io_manager PUBLIC MPI::MPI_CXX)
endif()

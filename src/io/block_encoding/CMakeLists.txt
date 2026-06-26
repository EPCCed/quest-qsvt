add_library(block_encoding_io OBJECT)
add_library(quest_qsvt::block_encoding_io ALIAS block_encoding_io)

target_sources(
	block_encoding_io
	PUBLIC FILE_SET
		io_module
		TYPE
		CXX_MODULES
				 BASE_DIRS
				 include
				 FILES
				 include/block_encoding_io.ixx
	PRIVATE src/block_encoding_io.cpp
)

target_link_libraries(block_encoding_io PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(block_encoding_io PRIVATE qsvt_config)
target_link_libraries(block_encoding_io PRIVATE fmt::fmt-header-only)
target_link_libraries(block_encoding_io PRIVATE spdlog::spdlog_header_only)
target_link_libraries(block_encoding_io PUBLIC h5pp::h5pp)
target_link_libraries(block_encoding_io PUBLIC Eigen3::Eigen)

if(OpenMP_FOUND)
	target_link_libraries(block_encoding_io PUBLIC OpenMP::OpenMP_CXX)
endif()
if(MPI_FOUND)
	target_link_libraries(block_encoding_io PUBLIC MPI::MPI_CXX)
endif()

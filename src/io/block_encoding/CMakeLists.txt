add_library(block_encoding_io)
add_library(quest_qsvt::block_encoding_io ALIAS block_encoding_io)

target_sources(
	block_encoding_io
	PUBLIC FILE_SET
				 headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 ${CMAKE_CURRENT_SOURCE_DIR}/include
				 FILES
				 include/block_encoding_io.hpp
	PRIVATE src/block_encoding_io.cpp
)

target_include_directories(
	block_encoding_io PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
	                         $<INSTALL_INTERFACE:include>
)

target_link_libraries(block_encoding_io PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(block_encoding_io PRIVATE qsvt_config)
target_link_libraries(block_encoding_io PRIVATE fmt::fmt-header-only)
target_link_libraries(block_encoding_io PRIVATE spdlog::spdlog_header_only)
target_link_libraries(block_encoding_io PRIVATE h5pp::h5pp)
target_link_libraries(block_encoding_io PUBLIC Eigen3::Eigen)

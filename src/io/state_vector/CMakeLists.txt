add_library(state_vector_io)
add_library(quest_qsvt::state_vector_io ALIAS state_vector_io)

target_sources(
	state_vector_io
	PUBLIC FILE_SET
		io_module
		TYPE
		CXX_MODULES
				 BASE_DIRS
				 include
				 FILES
				 include/state_vector_io.ixx
	PRIVATE src/state_vector_io.cpp)

target_link_libraries(state_vector_io PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(state_vector_io PRIVATE qsvt_config)
target_link_libraries(state_vector_io PRIVATE fmt::fmt-header-only)
target_link_libraries(state_vector_io PRIVATE spdlog::spdlog_header_only)
target_link_libraries(state_vector_io PRIVATE h5pp::h5pp)
target_link_libraries(state_vector_io PUBLIC Eigen3::Eigen)

if(OpenMP_FOUND)
	target_link_libraries(state_vector_io PUBLIC OpenMP::OpenMP_CXX)
endif()
if(MPI_FOUND)
	target_link_libraries(state_vector_io PUBLIC MPI::MPI_CXX)
endif()

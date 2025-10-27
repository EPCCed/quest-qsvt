add_subdirectory(utils)
add_subdirectory(io)
add_subdirectory(qsp_tools)
add_subdirectory(qsvt_tools)

# ---------------------------------------------------------- #

# Find CLI11 package
find_package(CLI11 CONFIG REQUIRED)

add_executable(qsvt_bin)
target_sources(
		qsvt_bin
		PRIVATE
		main.cpp
)

target_link_libraries(qsvt_bin PRIVATE quest_qsvt::quest_qsvt_options quest_qsvt::quest_qsvt_warnings)
target_link_libraries(qsvt_bin PRIVATE
		qsp_tools
		qsvt_tools
		qsvt_config
		utilities
		convert
		matrix_loader
		json_reader
)
target_link_libraries(qsvt_bin PRIVATE fmt::fmt-header-only)
target_link_libraries(qsvt_bin PRIVATE spdlog::spdlog_header_only)
target_link_libraries(qsvt_bin PRIVATE Eigen3::Eigen)
target_link_libraries(qsvt_bin PRIVATE QuEST::QuEST)
target_link_libraries(qsvt_bin PRIVATE CLI11::CLI11)
target_link_libraries(qsvt_bin PRIVATE range-v3::range-v3)
target_link_libraries(qsvt_bin PRIVATE glaze::glaze)

if (OpenMP_FOUND)
	target_link_libraries(qsvt_bin PRIVATE OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
	target_link_libraries(qsvt_bin PRIVATE MPI::MPI_CXX)
endif ()
add_subdirectory(utils)
add_subdirectory(qsp_tools)
add_subdirectory(qsvt_tools)

# ---------------------------------------------------------- #

add_executable(qsvt_bin)
target_sources(
		qsvt_bin
		PRIVATE
		main.cpp
)

target_link_libraries(qsvt_bin PRIVATE rr_qsvt::rr_qsvt_options rr_qsvt::rr_qsvt_warnings)
target_link_libraries(qsvt_bin PRIVATE
		qsp_tools
		qsvt_tools
		qsvt_config
		utilities
		convert
)
target_link_libraries(qsvt_bin PRIVATE fmt::fmt-header-only)
target_link_libraries(qsvt_bin PRIVATE spdlog::spdlog_header_only)
target_link_libraries(qsvt_bin PRIVATE Eigen3::Eigen)
target_link_libraries(qsvt_bin PRIVATE QuEST::QuEST)
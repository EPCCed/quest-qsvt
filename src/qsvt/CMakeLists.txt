add_library(qsvt_tools)

add_library(rr_qsvt::qsvt_tools ALIAS qsvt_tools)
target_link_libraries(qsvt_tools PRIVATE rr_qsvt_options rr_qsvt_warnings)
target_link_libraries(qsvt_tools PRIVATE fmt::fmt)
target_link_libraries(qsvt_tools PRIVATE spdlog::spdlog)
target_link_libraries(qsvt_tools PRIVATE Eigen3::Eigen)

target_link_libraries(qsvt_tools PRIVATE utilities)

target_sources(qsvt_tools
		PUBLIC
		FILE_SET rr_qsvt_module TYPE CXX_MODULES
		FILES qsvt.ixx
)
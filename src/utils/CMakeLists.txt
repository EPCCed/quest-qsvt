add_library(utilities)

add_library(rr_qsvt::utilities ALIAS utilities)
target_link_libraries(utilities PRIVATE rr_qsvt_options rr_qsvt_warnings)
target_link_libraries(utilities PRIVATE fmt::fmt)
target_link_libraries(utilities PRIVATE Eigen3::Eigen)

target_sources(utilities
		PUBLIC
		FILE_SET rr_qsvt_module TYPE CXX_MODULES
		FILES formatter.ixx utilities.ixx
)
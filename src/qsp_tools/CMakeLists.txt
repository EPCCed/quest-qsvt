add_library(qsp_tools)

add_library(rr_qsvt::qsp_tools ALIAS qsp_tools)
target_link_libraries(qsp_tools PRIVATE rr_qsvt_options rr_qsvt_warnings)
target_link_libraries(qsp_tools PUBLIC fmt::fmt-header-only)
target_link_libraries(qsp_tools PUBLIC spdlog::spdlog_header_only)
target_link_libraries(qsp_tools PUBLIC Eigen3::Eigen)
target_link_libraries(qsp_tools PUBLIC mp++::mp++)
target_link_libraries(qsp_tools PUBLIC autodiff::autodiff)

target_link_libraries(qsp_tools PUBLIC utilities)
target_link_libraries(qsp_tools PUBLIC qsvt_config)

target_sources(qsp_tools
		PUBLIC
		FILE_SET headers TYPE HEADERS
		BASE_DIRS include
		FILES include/qsp.hpp
		include/remez.hpp
)

target_sources(qsp_tools
		PRIVATE
		src/qsp.cpp
)

if (OpenMP_FOUND)
	target_link_libraries(qsp_tools PUBLIC OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
	target_link_libraries(qsp_tools PUBLIC MPI::MPI_CXX)
endif ()
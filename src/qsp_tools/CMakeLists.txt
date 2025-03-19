add_library(qsp_tools)

add_library(rr_qsvt::qsp_tools ALIAS qsp_tools)
target_link_libraries(qsp_tools PRIVATE rr_qsvt_options rr_qsvt_warnings)
target_link_libraries(qsp_tools PRIVATE fmt::fmt-header-only)
target_link_libraries(qsp_tools PRIVATE spdlog::spdlog_header_only)
target_link_libraries(qsp_tools PRIVATE Eigen3::Eigen)
target_link_libraries(qsp_tools PRIVATE mp++::mp++)

target_link_libraries(qsp_tools PRIVATE utilities)
target_link_libraries(qsp_tools PRIVATE qsvt_config)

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
		src/remez.cpp
)

if (OpenMP_FOUND)
	target_link_libraries(qsp_tools PUBLIC OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
	target_link_libraries(qsp_tools PUBLIC MPI::MPI_CXX)
endif ()
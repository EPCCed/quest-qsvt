add_library(qsp_tools)

add_library(quest_qsvt::qsp_tools ALIAS qsp_tools)
target_link_libraries(qsp_tools PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(qsp_tools PRIVATE fmt::fmt)
target_link_libraries(qsp_tools PRIVATE spdlog::spdlog)
target_link_libraries(qsp_tools PRIVATE Eigen3::Eigen)
target_link_libraries(qsp_tools PRIVATE range-v3::range-v3)
target_link_libraries(qsp_tools PUBLIC autodiff)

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
)

if (OpenMP_FOUND)
	target_link_libraries(qsp_tools PRIVATE OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
	target_link_libraries(qsp_tools PRIVATE MPI::MPI_CXX)
endif ()
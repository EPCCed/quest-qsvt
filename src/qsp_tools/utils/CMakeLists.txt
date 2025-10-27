
add_library(qsp_utils)

target_link_libraries(qsp_utils PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(qsp_utils PRIVATE fmt::fmt-header-only)
target_link_libraries(qsp_utils PRIVATE spdlog::spdlog_header_only)
target_link_libraries(qsp_utils PRIVATE Eigen3::Eigen)
target_link_libraries(qsp_utils PRIVATE range-v3::range-v3)
target_link_libraries(qsp_utils PRIVATE Boost::boost)
target_link_libraries(qsp_utils PRIVATE autodiff::autodiff)
target_link_libraries(qsp_utils PRIVATE utilities)
target_link_libraries(qsp_utils PRIVATE qsvt_config)
target_link_libraries(qsp_utils PRIVATE matrix_formatter)

target_sources(qsp_utils
		PUBLIC
		FILE_SET cxx_modules TYPE CXX_MODULES
		BASE_DIRS include
		FILES
		include/qsp_utils.ixx
		include/chebyshev.ixx
		include/golden_search.ixx
		include/remez.ixx
		include/critical_points.ixx
		include/function_info.ixx
		include/interval_derivative.ixx
		include/polynomial.ixx
		include/nlft.ixx
		include/weiss.ixx
)

target_sources(qsp_utils
		PRIVATE
		src/critical_points.cpp
		src/golden_search.cpp
		src/polynomial.cpp
)

if (OpenMP_FOUND)
	target_link_libraries(qsp_utils PRIVATE OpenMP::OpenMP_CXX)
elseif (MPI_FOUND)
	target_link_libraries(qsp_utils PRIVATE MPI::MPI_CXX)
endif ()
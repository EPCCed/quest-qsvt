add_library(qsp_utils)

target_link_libraries(qsp_utils PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(qsp_utils PUBLIC fmt::fmt-header-only)
target_link_libraries(qsp_utils PUBLIC spdlog::spdlog_header_only)
target_link_libraries(qsp_utils PUBLIC Eigen3::Eigen)
target_link_libraries(qsp_utils PUBLIC range-v3::range-v3)
target_link_libraries(qsp_utils PUBLIC Boost::boost)
target_link_libraries(qsp_utils PUBLIC autodiff::autodiff)
target_link_libraries(qsp_utils PUBLIC quest_qsvt::intervals)

target_link_libraries(qsp_utils PUBLIC utilities)
target_link_libraries(qsp_utils PUBLIC qsvt_config)

target_sources(
	qsp_utils
	PUBLIC FILE_SET
				 qsp_modules
				 TYPE
				 CXX_MODULES
				 BASE_DIRS
				 include
				 FILES
				 include/qsp_utils.ixx
				 include/chebyshev.ixx
				 include/golden_search.ixx
				 include/remez.ixx
				 include/critical_points.ixx
				 include/critical_points/finder.ixx
				 include/critical_points/formatters.ixx
				 include/critical_points/interval_newton.ixx
				 include/critical_points/types.ixx
				 include/function_info.ixx
				 include/interval_derivative.ixx
				 include/polynomial.ixx
				 include/polynomial/basis.ixx
				 include/polynomial/conversion.ixx
				 include/polynomial/core.ixx
				 include/polynomial/evaluation.ixx
				 include/polynomial/formatting.ixx
				 include/polynomial/laurent_norms.ixx
				 include/polynomial/norms.ixx
				 include/polynomial/operations.ixx
				 include/polynomial/poly_base.ixx
				 include/nlft.ixx
				 include/weiss.ixx
		PRIVATE src/critical_points.cpp src/golden_search.cpp src/polynomial.cpp)

if(OpenMP_FOUND)
	target_link_libraries(qsp_utils PRIVATE OpenMP::OpenMP_CXX)
endif()
if(MPI_FOUND)
	target_link_libraries(qsp_utils PRIVATE MPI::MPI_CXX)
endif()

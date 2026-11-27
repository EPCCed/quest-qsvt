add_library(qsp_utils)

set_target_properties(
	qsp_utils
	PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES
)

include(GenerateExportHeader)
set(qsp_utils_generated_include_dir "${CMAKE_CURRENT_BINARY_DIR}/include")
set(qsp_utils_export_header
	"${qsp_utils_generated_include_dir}/qsp_utils_export.hpp"
)
generate_export_header(
	qsp_utils
	BASE_NAME qsp_utils
	EXPORT_FILE_NAME "${qsp_utils_export_header}"
)

target_link_libraries(qsp_utils PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(qsp_utils PUBLIC HPX::hpx)
target_link_libraries(qsp_utils PUBLIC fmt::fmt-header-only)
target_link_libraries(qsp_utils PUBLIC spdlog::spdlog_header_only)
target_link_libraries(qsp_utils PUBLIC Eigen3::Eigen)
target_link_libraries(qsp_utils PUBLIC range-v3::range-v3)
target_link_libraries(qsp_utils PUBLIC Boost::headers)
target_link_libraries(qsp_utils PUBLIC autodiff::autodiff)
target_link_libraries(qsp_utils PUBLIC quest_qsvt::intervals)

target_link_libraries(qsp_utils PUBLIC utilities)
target_link_libraries(qsp_utils PUBLIC qsvt_config)

target_sources(
	qsp_utils
	PUBLIC FILE_SET
				 qsp_headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 include "${qsp_utils_generated_include_dir}"
				 FILES
				 "${qsp_utils_export_header}"
				 include/qsp_utils.hpp
				 include/qsp_execution_policy.hpp
				 include/chebyshev.hpp
				 include/golden_search.hpp
				 include/remez.hpp
				 include/qsp_approximation.hpp
				 include/qsp_approximation_hamiltonian.hpp
				 include/qsp_approximation_constrained.hpp
				 include/qsp_approximation_filters.hpp
				 include/qsp_approximation_reciprocal.hpp
				 include/qsp_approximation_search.hpp
				 include/qsp_approximation_barycentric.hpp
				 include/qsp_approximation_interpolation.hpp
				 include/critical_points.hpp
				 include/critical_points/contractors.hpp
				 include/critical_points/finder.hpp
				 include/critical_points/formatters.hpp
				 include/critical_points/root_isolation.hpp
				 include/critical_points/types.hpp
				 include/function_info.hpp
				 include/interval_derivative.hpp
				 include/detail/graph_execution.hpp
				 include/detail/chebyshev_interpolation.hpp
				 include/detail/remez_resources.hpp
				 include/detail/shared_owner_allocator.hpp
				 include/detail/graph_publication.hpp
				 include/detail/nlft_graph.hpp
				 include/detail/nlft_plan.hpp
				 include/detail/nlft_structured_convolution.hpp
				 include/detail/nlft_workspace.hpp
				 include/polynomial.hpp
				 include/polynomial/basis.hpp
				 include/polynomial/conversion.hpp
				 include/polynomial/core.hpp
				 include/polynomial/disc_norm.hpp
				 include/polynomial/evaluation.hpp
				 include/polynomial/formatting.hpp
				 include/polynomial/laurent_norms.hpp
				 include/polynomial/norms.hpp
				 include/polynomial/operations.hpp
				 include/polynomial/poly_base.hpp
				 include/nlft.hpp
				 include/weiss.hpp
)

target_sources(
	qsp_utils
	PRIVATE src/critical_points.cpp src/disc_norm.cpp src/golden_search.cpp
				src/polynomial.cpp
)

if(MPI_FOUND)
	target_link_libraries(qsp_utils PRIVATE MPI::MPI_CXX)
endif()

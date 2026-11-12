add_library(qsp_solver)

target_link_libraries(qsp_solver PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(qsp_solver PUBLIC fmt::fmt-header-only)
target_link_libraries(qsp_solver PUBLIC spdlog::spdlog_header_only)
target_link_libraries(qsp_solver PUBLIC Eigen3::Eigen)
target_link_libraries(qsp_solver PUBLIC range-v3::range-v3)
target_link_libraries(qsp_solver PUBLIC autodiff::autodiff)
target_link_libraries(qsp_solver PUBLIC Boost::headers)
target_link_libraries(qsp_solver PUBLIC qsp_utils)
target_link_libraries(qsp_solver PUBLIC qsp_phase_conventions)

target_link_libraries(qsp_solver PUBLIC utilities)
target_link_libraries(qsp_solver PUBLIC qsvt_config)

target_sources(
	qsp_solver
	PUBLIC FILE_SET
				 qsp_headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 include
				 FILES
				 include/qsp_control_sequence.hpp
				 include/qsp_direct_certificate.hpp
				 include/qsp_executor.hpp
				 include/qsp_solver.hpp
				 include/qsp_approximation_synthesis.hpp
				 include/detail/qsp_pipeline.hpp
				 include/detail/qsp_pipeline_graph.hpp
				 include/detail/qsp_pipeline_nodes.hpp
)
target_sources(qsp_solver PRIVATE src/qsp_solver.cpp)

if(MPI_FOUND)
	target_link_libraries(qsp_solver PRIVATE MPI::MPI_CXX)
endif()

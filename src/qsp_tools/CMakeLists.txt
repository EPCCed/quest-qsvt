# Utils
add_subdirectory(utils)

# Solver
add_subdirectory(solvers)

add_library(qsp_tools)

add_library(quest_qsvt::qsp_tools ALIAS qsp_tools)
target_link_libraries(qsp_tools PRIVATE quest_qsvt_options quest_qsvt_warnings)

target_link_libraries(qsp_tools PUBLIC qsp_utils)
target_link_libraries(qsp_tools PUBLIC qsp_solver)
target_link_libraries(qsp_tools PUBLIC utilities)
target_link_libraries(qsp_tools PUBLIC qsvt_config)

target_sources(
	qsp_tools
	PUBLIC FILE_SET
				 qsp_headers
				 TYPE
				 HEADERS
				 FILES
				 qsp.hpp
)

target_sources(qsp_tools PRIVATE qsp.cpp)

if(MPI_FOUND)
	target_link_libraries(qsp_tools PUBLIC MPI::MPI_CXX)
endif()

if(BLAS_FOUND)
	target_link_libraries(qsp_tools PUBLIC BLAS::BLAS)
endif()
if(LAPACK_FOUND)
	target_link_libraries(qsp_tools PUBLIC LAPACK::LAPACK)
endif()

if(quest_qsvt_ENABLE_CALIPER_PROFILING)
	set(qsp_caliper_profile_dir
		"${PROJECT_SOURCE_DIR}/src/driver/common/profiling")
	add_library(qsp_caliper_profile STATIC EXCLUDE_FROM_ALL)
	target_sources(
		qsp_caliper_profile
		PRIVATE "${qsp_caliper_profile_dir}/qsp_caliper_profile.cpp"
				"${qsp_caliper_profile_dir}/profile_sha256.hpp"
		PUBLIC
			FILE_SET qsp_caliper_profile_build_tree_headers
			TYPE HEADERS
			BASE_DIRS "${qsp_caliper_profile_dir}"
			FILES "${qsp_caliper_profile_dir}/qsp_caliper_profile.hpp"
	)
	target_compile_definitions(
		qsp_caliper_profile
		PRIVATE
			"QUEST_QSVT_PROFILE_HPX_VERSION=\"${HPX_VERSION_STRING}\""
	)
	target_link_libraries(
		qsp_caliper_profile
		PRIVATE quest_qsvt::quest_qsvt_options
				quest_qsvt::quest_qsvt_warnings
				caliper
				utilities
				HPX::hpx
		PUBLIC qsp_utils
	)
endif()

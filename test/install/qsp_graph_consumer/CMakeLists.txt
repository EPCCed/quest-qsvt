cmake_minimum_required(VERSION 3.28)
project(quest_qsvt_qsp_graph_consumer LANGUAGES CXX)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(quest_qsvt CONFIG REQUIRED)

# Caliper is a build-tree driver implementation detail. A package produced by
# a profiling-enabled build must not export its observer target or rediscover
# Caliper for numerical-library consumers.
foreach(private_target IN ITEMS caliper quest_qsvt::qsp_caliper_profile)
	if(TARGET "${private_target}")
		message(FATAL_ERROR
			"installed QSP graph consumer unexpectedly sees ${private_target}")
	endif()
endforeach()

foreach(
	required_target
	IN ITEMS quest_qsvt::qsp_solver quest_qsvt::qsp_utils HPX::hpx
)
	if(NOT TARGET "${required_target}")
		message(FATAL_ERROR "missing installed target ${required_target}")
	endif()
endforeach()

get_target_property(
	quest_qsvt_qsp_utils_links
	quest_qsvt::qsp_utils
	INTERFACE_LINK_LIBRARIES
)
if(NOT "HPX::hpx" IN_LIST quest_qsvt_qsp_utils_links)
	message(FATAL_ERROR
		"quest_qsvt::qsp_utils must propagate HPX::hpx to installed consumers")
endif()

add_executable(qsp_graph_consumer
	main.cpp
	approximation_methods.cpp
	analytic_filters.cpp analytic_filters.hpp
	reciprocals.cpp reciprocals.hpp
	phase_admission.cpp phase_admission_runtime.cpp phase_admission_check.hpp
	control_admission.cpp control_admission_runtime.cpp control_admission_check.hpp
	admission.hpp
)
target_compile_features(qsp_graph_consumer PRIVATE cxx_std_23)
target_link_libraries(qsp_graph_consumer PRIVATE quest_qsvt::qsp_solver)

add_executable(hamiltonian_approximation_consumer hamiltonian_approximation.cpp)
target_compile_features(hamiltonian_approximation_consumer PRIVATE cxx_std_23)
target_link_libraries(hamiltonian_approximation_consumer PRIVATE quest_qsvt::qsp_solver)

add_executable(constrained_approximation_consumer constrained_approximation.cpp)
target_compile_features(constrained_approximation_consumer PRIVATE cxx_std_23)
target_link_libraries(constrained_approximation_consumer PRIVATE quest_qsvt::qsp_solver)

add_executable(
	documentation_example_qsp_tolerance_search
	"${CMAKE_CURRENT_LIST_DIR}/../../../docs/examples/qsp_tolerance_search.cpp"
)
target_compile_features(documentation_example_qsp_tolerance_search PRIVATE cxx_std_23)
target_link_libraries(
	documentation_example_qsp_tolerance_search
	PRIVATE quest_qsvt::qsp_utils
)

add_executable(
	documentation_example_qsp_analytic_filters
	"${CMAKE_CURRENT_LIST_DIR}/../../../docs/examples/qsp_analytic_filters.cpp"
)
target_compile_features(documentation_example_qsp_analytic_filters PRIVATE cxx_std_23)
target_link_libraries(documentation_example_qsp_analytic_filters PRIVATE quest_qsvt::qsp_solver)

add_executable(documentation_example_qsp_reciprocals
	"${CMAKE_CURRENT_LIST_DIR}/../../../docs/examples/qsp_reciprocals.cpp")
target_compile_features(documentation_example_qsp_reciprocals PRIVATE cxx_std_23)
target_link_libraries(documentation_example_qsp_reciprocals PRIVATE quest_qsvt::qsp_solver)

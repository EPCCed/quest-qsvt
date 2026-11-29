# Example programs used by the guides. Enable with quest_qsvt_BUILD_EXAMPLES.
function(quest_qsvt_add_example name)
	add_executable(example_${name} ${name}.cpp)
	target_link_libraries(
		example_${name} PRIVATE quest_qsvt::quest_qsvt_warnings
								quest_qsvt::quest_qsvt_options ${ARGN}
	)
	if(CMAKE_GENERATOR MATCHES "Ninja")
		set_property(TARGET example_${name} PROPERTY JOB_POOL_COMPILE quest_qsvt_heavy_compile)
	endif()
endfunction()

quest_qsvt_add_example(circuit_core quest_qsvt::circuit_core)
quest_qsvt_add_example(qsp_synthesis quest_qsvt::transforms qsp_solver)
quest_qsvt_add_example(qsp_tolerance_search qsp_utils)
quest_qsvt_add_example(qsp_analytic_filters qsp_solver)
quest_qsvt_add_example(qsp_reciprocals qsp_solver)
if(quest_qsvt_ENABLE_QUEST)
	quest_qsvt_add_example(quest_executor quest_qsvt::quest_executor)
	quest_qsvt_add_example(bell_state_quest quest_qsvt::quest_executor)
endif()

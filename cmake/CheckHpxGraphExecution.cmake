include_guard(GLOBAL)

function(quest_qsvt_check_hpx_graph_execution)
	if(NOT TARGET HPX::hpx)
		message(FATAL_ERROR
			"The HPX graph-execution capability check requires HPX::hpx")
	endif()

	message(CHECK_START "Checking stock HPX graph-execution APIs")
	set(CMAKE_TRY_COMPILE_TARGET_TYPE EXECUTABLE)
	try_compile(
		quest_qsvt_hpx_graph_execution_available
		SOURCES "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/probes/hpx_graph_execution.cpp"
		NO_CACHE
		CXX_STANDARD 23
		CXX_STANDARD_REQUIRED ON
		CXX_EXTENSIONS OFF
		LINK_LIBRARIES HPX::hpx
		OUTPUT_VARIABLE quest_qsvt_hpx_graph_execution_output
	)

	if(quest_qsvt_hpx_graph_execution_available)
		message(CHECK_PASS "available")
		return()
	endif()

	message(CHECK_FAIL "unavailable")
	message(FATAL_ERROR
		"The configured stock HPX 1.11 installation does not provide the public "
		"future/executor APIs required by the QSP graph implementation. The probe "
		"compile-links sequenced and scheduler executors, async/dataflow/when_all, "
		"caller-owned manage_runtime start/stop, run_as_hpx_thread, and resource "
		"pool access.\n${quest_qsvt_hpx_graph_execution_output}")
endfunction()

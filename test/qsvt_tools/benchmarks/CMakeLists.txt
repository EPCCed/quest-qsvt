add_executable(circuit_benchmarks circuit_benchmarks.cpp)
target_link_libraries(
	circuit_benchmarks
	PRIVATE
		quest_qsvt::quest_qsvt_warnings
		quest_qsvt::quest_qsvt_options
		quest_test_runner
		quest_qsvt::quest_executor
		qsvt_circuit_test_access
)
qsvt_test_pin_runtime_output(circuit_benchmarks)

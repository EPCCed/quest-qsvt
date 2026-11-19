# Explicit build-tree tooling. No numerical timing run is registered with CTest.
add_executable(approximation_bench_harness EXCLUDE_FROM_ALL
	native_main.cpp native_common.cpp
	native_phase_sequenced.cpp native_phase_scheduled.cpp
	native_control_sequenced.cpp native_control_scheduled.cpp
	native_construction_sequenced.cpp native_construction_scheduled.cpp
	native_profile_phase_sequenced.cpp native_profile_phase_scheduled.cpp
	native_profile_control_sequenced.cpp native_profile_control_scheduled.cpp
)
target_link_libraries(approximation_bench_harness PRIVATE
	quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
	CLI11::CLI11 glaze::glaze fmt::fmt-header-only spdlog::spdlog_header_only
	HPX::hpx quest_qsvt::qsvt_config qsp_solver qsp_utils
)
target_compile_definitions(approximation_bench_harness PRIVATE
	"QUEST_QSVT_BENCH_HPX_VERSION=\"${HPX_VERSION_STRING}\""
	"QUEST_QSVT_BENCH_FFT_BACKEND=\"${nlft_bench_fft_backend}\""
)
qsp_limit_template_test_compilation(approximation_bench_harness)
set_target_properties(approximation_bench_harness PROPERTIES
	RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/../..")
add_test(NAME tooling.approximation_campaign_contract
	COMMAND "${Python3_EXECUTABLE}" -m unittest test_campaign.py test_numerical_protocol.py test_accuracy.py test_runner_contract.py test_profile_contract.py)
set_tests_properties(tooling.approximation_campaign_contract PROPERTIES
	WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

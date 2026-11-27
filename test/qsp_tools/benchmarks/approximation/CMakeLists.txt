# Explicit build-tree tooling. No numerical timing run is registered with CTest.
add_executable(approximation_bench_harness EXCLUDE_FROM_ALL
	native_main.cpp native_common.cpp
	native_phase_sequenced.cpp native_phase_scheduled.cpp
	native_control_sequenced.cpp native_control_scheduled.cpp
	native_construction_sequenced.cpp native_construction_scheduled.cpp
	native_constrained_sequenced.cpp native_constrained_scheduled.cpp
	native_interpolation_sequenced.cpp native_interpolation_scheduled.cpp
	native_filter_sequenced.cpp native_filter_scheduled.cpp
	native_hamiltonian.cpp
	native_barycentric_sequenced.cpp native_barycentric_scheduled.cpp
	native_reciprocal_sequenced.cpp native_reciprocal_scheduled.cpp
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
# Bind --describe-build to this configure. This is not a controlled rebuild
# stamp; the runner also checks the live source, graph, objects and inputs.
execute_process(COMMAND "${GIT_EXECUTABLE}" status --porcelain=v1 --untracked-files=all
	WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
	RESULT_VARIABLE approximation_git_status_result
	OUTPUT_VARIABLE approximation_git_status OUTPUT_STRIP_TRAILING_WHITESPACE)
set(approximation_source_clean false)
if(approximation_git_status_result EQUAL 0 AND "${approximation_git_status}" STREQUAL "")
	set(approximation_source_clean true)
endif()
set_property(SOURCE native_main.cpp APPEND PROPERTY COMPILE_DEFINITIONS
	"QUEST_QSVT_APPROXIMATION_SOURCE_COMMIT=\"${nlft_bench_generator_commit}\""
	"QUEST_QSVT_APPROXIMATION_SOURCE_TREE=\"${nlft_bench_generator_tree}\""
	"QUEST_QSVT_APPROXIMATION_SOURCE_DIRECTORY=\"${CMAKE_SOURCE_DIR}\""
	"QUEST_QSVT_APPROXIMATION_BUILD_DIRECTORY=\"${CMAKE_BINARY_DIR}\""
	"QUEST_QSVT_APPROXIMATION_SOURCE_CLEAN=${approximation_source_clean}")
qsp_limit_template_test_compilation(approximation_bench_harness)
set_target_properties(approximation_bench_harness PROPERTIES
	RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/../..")
if(quest_qsvt_ENABLE_CAMPAIGN_TESTS)
	add_test(NAME tooling.approximation_campaign_contract
		COMMAND "${Python3_EXECUTABLE}" -m unittest test_campaign.py test_numerical_protocol.py test_accuracy.py test_runner_contract.py test_profile_contract.py test_provenance_contract.py test_build_receipt.py test_constructor_protocol.py test_interpolation_reference.py test_interpolation_manifest.py test_constrained_manifest.py test_filter_manifest.py test_barycentric_manifest.py test_reciprocal_manifest.py)
	set_tests_properties(tooling.approximation_campaign_contract PROPERTIES
		WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
endif()

# Explicit focused check: no solve or measurement is registered with CTest.
add_executable(approximation_native_contract EXCLUDE_FROM_ALL
	test_native_policy.cpp test_native_failure.cpp test_native_normalization.cpp test_native_interpolation.cpp
	test_native_hamiltonian.cpp native_hamiltonian.cpp
	test_native_constrained.cpp
	test_interpolation_search.cpp
	test_interpolation_search_failures.cpp
	test_interpolation_boundaries.cpp
	test_interpolation_environment.cpp
	test_native_filter.cpp
	test_native_reciprocal.cpp test_native_reciprocal_admission.cpp
	native_common.cpp native_construction_sequenced.cpp native_interpolation_sequenced.cpp native_constrained_sequenced.cpp
	test_native_barycentric.cpp native_barycentric_sequenced.cpp
	native_filter_sequenced.cpp native_reciprocal_sequenced.cpp)
target_link_libraries(approximation_native_contract PRIVATE
	quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
	Catch2::Catch2WithMain glaze::glaze qsp_solver qsp_utils)
qsp_limit_template_test_compilation(approximation_native_contract)
set_target_properties(approximation_native_contract PROPERTIES
	RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/../..")

# Keep transform normalization checks independent of synthesis instantiation.
add_executable(approximation_interpolation_transform_contract EXCLUDE_FROM_ALL
	test_interpolation_transform.cpp)
target_link_libraries(approximation_interpolation_transform_contract PRIVATE
	quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
	Catch2::Catch2WithMain quest_qsvt::utilities quest_qsvt::qsvt_config qsp_utils)
set_target_properties(approximation_interpolation_transform_contract PROPERTIES
	RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/../..")

# Independent artifact application, never part of constructor/synthesis timing.
if(quest_qsvt_ENABLE_QUEST)
	add_executable(approximation_hamiltonian_action EXCLUDE_FROM_ALL
		native_hamiltonian_action.cpp native_common.cpp)
	target_link_libraries(approximation_hamiltonian_action PRIVATE
		quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
		CLI11::CLI11 glaze::glaze fmt::fmt-header-only
		qsvt_quest_executor qsvt_transforms qsp_utils)
	set_target_properties(approximation_hamiltonian_action PROPERTIES
		RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/../..")
endif()

# Keep deep phase pipeline instantiations separate from constructor TDD.
add_executable(approximation_constrained_pipeline_contract EXCLUDE_FROM_ALL
	test_native_constrained_pipeline.cpp native_common.cpp
	native_phase_sequenced.cpp native_phase_scheduled.cpp
	native_construction_sequenced.cpp native_construction_scheduled.cpp
	native_hamiltonian.cpp
	native_constrained_sequenced.cpp native_constrained_scheduled.cpp
	native_interpolation_sequenced.cpp native_interpolation_scheduled.cpp
	native_filter_sequenced.cpp native_filter_scheduled.cpp
	native_reciprocal_sequenced.cpp native_reciprocal_scheduled.cpp)
target_link_libraries(approximation_constrained_pipeline_contract PRIVATE
	quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options
	Catch2::Catch2WithMain glaze::glaze qsp_solver qsp_utils HPX::hpx)
target_compile_definitions(approximation_constrained_pipeline_contract PRIVATE
	"QUEST_QSVT_BENCH_HPX_VERSION=\"${HPX_VERSION_STRING}\"")
qsp_limit_template_test_compilation(approximation_constrained_pipeline_contract)
set_target_properties(approximation_constrained_pipeline_contract PROPERTIES
	RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/../..")

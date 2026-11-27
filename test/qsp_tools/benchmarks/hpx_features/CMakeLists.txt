# Explicitly built experiment; no installation or ordinary CTest registration.
add_library(hpx_feature_trial_support STATIC EXCLUDE_FROM_ALL trial.cpp)
target_link_libraries(hpx_feature_trial_support PUBLIC qsp_utils HPX::hpx)
target_compile_features(hpx_feature_trial_support PUBLIC cxx_std_23)

add_executable(hpx_feature_trial_tests EXCLUDE_FROM_ALL trial_tests.cpp)
target_link_libraries(hpx_feature_trial_tests PRIVATE
  hpx_feature_trial_support Catch2::Catch2WithMain)

add_executable(hpx_feature_trial_bench EXCLUDE_FROM_ALL trial_benchmark.cpp)
target_link_libraries(hpx_feature_trial_bench PRIVATE
  hpx_feature_trial_support fmt::fmt-header-only)

# Separate compilation keeps static fault seams out of measured code.
add_executable(hpx_feature_trial_fault_tests EXCLUDE_FROM_ALL
  trial.cpp trial_fault_tests.cpp)
target_compile_definitions(hpx_feature_trial_fault_tests PRIVATE
  HPX_FEATURE_TRIAL_FAULT_PROBE=1)
target_compile_features(hpx_feature_trial_fault_tests PRIVATE cxx_std_23)
target_link_libraries(hpx_feature_trial_fault_tests PRIVATE
  qsp_utils HPX::hpx Catch2::Catch2WithMain)

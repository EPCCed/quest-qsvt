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

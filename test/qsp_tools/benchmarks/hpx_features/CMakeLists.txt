# Explicitly built experiment; no installation or ordinary CTest registration.
add_executable(hpx_feature_trial_tests EXCLUDE_FROM_ALL trial_tests.cpp trial.cpp)
target_link_libraries(hpx_feature_trial_tests PRIVATE
  qsp_utils HPX::hpx Catch2::Catch2WithMain)
target_compile_features(hpx_feature_trial_tests PRIVATE cxx_std_23)

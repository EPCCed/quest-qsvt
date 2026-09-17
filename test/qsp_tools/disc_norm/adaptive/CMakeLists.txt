add_executable(unit_tests_disc_norm_adaptive)

target_sources(
  unit_tests_disc_norm_adaptive
  PRIVATE planning_kernel_tests.cpp
          commit_resource_tests.cpp
          dyadic_refinement_tests.cpp
          test_cases.inc.hpp
          ../../disc_norm_adaptive_high_degree_tests.cpp
)

target_sources(
  unit_tests_disc_norm_adaptive
  PRIVATE
    FILE_SET disc_norm_adaptive_test_headers
    TYPE HEADERS
    BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/../.."
    FILES "${CMAKE_CURRENT_SOURCE_DIR}/../../disc_norm_report_test_utils.hpp"
)

target_link_libraries(
  unit_tests_disc_norm_adaptive
  PRIVATE quest_qsvt::quest_qsvt_warnings
          quest_qsvt::quest_qsvt_options
          Boost::headers
          Catch2::Catch2WithMain
          qsp_disc_norm_test_access
          qsp_utils
)

qsp_limit_template_test_compilation(unit_tests_disc_norm_adaptive)

set_target_properties(
  unit_tests_disc_norm_adaptive
  PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/../.."
)

catch_discover_tests(
  unit_tests_disc_norm_adaptive
  TEST_PREFIX
  "unittests.disc_norm_adaptive."
  REPORTER
  XML
  WORKING_DIRECTORY
  "${CMAKE_CURRENT_BINARY_DIR}/../.."
  OUTPUT_DIR
  "${CMAKE_CURRENT_BINARY_DIR}/../.."
  OUTPUT_PREFIX
  "unittests.disc_norm_adaptive."
  OUTPUT_SUFFIX
  .xml
)

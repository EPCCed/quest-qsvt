add_library(qsvt_transform_test_access INTERFACE)
target_sources(
	qsvt_transform_test_access
	INTERFACE
		FILE_SET qsvt_transform_test_headers
		TYPE HEADERS
		BASE_DIRS "${CMAKE_SOURCE_DIR}/src/qsvt_tools/src"
		FILES
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/isometry_projector.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/native_api.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/preparation_transaction.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/prepared_transform_stages.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/statevector.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/transform_native.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/transform_preparation.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/detail/transform_transaction.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/diagnostic_estimator.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/diagnostic_prepared_map.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/diagnostic_random.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/backend/quest/diagnostic_telemetry.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/standard_premise_classifier.hpp"
			"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src/transforms/projected_encoding_factory_access.hpp"
)

add_executable(unit_tests_qsvt_transforms)
target_sources(
	unit_tests_qsvt_transforms
	PRIVATE
		standard_qsvt_tests.cpp
		error_analysis_tests.cpp
		standard_qsvt_execution_tests.cpp
		gqsvt_direct_tests.cpp
		gqsvt_direct_execution_tests.cpp
		gqsvt_hermitianized_tests.cpp
		gqsvt_hermitianized_execution_tests.cpp
		gqsvt_multiplication_tests.cpp
		gqsvt_multiplication_execution_tests.cpp
		transform_execution_tests.cpp
)
target_link_libraries(
	unit_tests_qsvt_transforms
	PRIVATE
		quest_qsvt::quest_qsvt_warnings
		quest_qsvt::quest_qsvt_options
		quest_test_runner
		quest_qsvt::quest_test_support
		qsvt_quest_diagnostics
		qsvt_transform_test_access
		qsvt_tools_test_support
		glaze::glaze
		spdlog::spdlog_header_only
)
qsvt_test_pin_runtime_output(unit_tests_qsvt_transforms)

# Deliberately does not link quest_test_runner: invalid diagnostic requests must
# be rejected from transform layouts before native preparation needs a QuEST env.
add_executable(
	diagnostics_prevalidation_no_env
	diagnostics_prevalidation_no_env.cpp
)
target_link_libraries(
	diagnostics_prevalidation_no_env
	PRIVATE
		quest_qsvt::quest_qsvt_warnings
		quest_qsvt::quest_qsvt_options
		qsvt_quest_diagnostics
)
qsvt_test_pin_runtime_output(diagnostics_prevalidation_no_env)
add_test(
	NAME unittests.qsvt_transforms.diagnostics_prevalidation_no_env
	COMMAND diagnostics_prevalidation_no_env
)
catch_discover_tests(
	unit_tests_qsvt_transforms
	TEST_PREFIX "unittests.qsvt_transforms."
	REPORTER XML
	OUTPUT_DIR "${QSVT_TOOLS_TEST_BINARY_DIR}"
	OUTPUT_PREFIX "unittests.qsvt_transforms."
	OUTPUT_SUFFIX .xml
)

add_custom_target(unit_tests_qsvt DEPENDS unit_tests_qsvt_transforms)
add_custom_target(
	unit_tests_compat
	DEPENDS unit_tests_qsvt_transforms unit_tests_qsp_solvers
)

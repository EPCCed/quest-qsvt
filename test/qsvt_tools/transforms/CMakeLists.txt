qsvt_add_private_test_access(
	qsvt_transform_test_access
	qsvt_transform_test_headers
	transform
	"${CMAKE_SOURCE_DIR}/src/qsvt_tools/src"
	"${CMAKE_CURRENT_SOURCE_DIR}"
	backend/quest/detail/application_key.hpp
	backend/quest/detail/content_catalog.hpp
	backend/quest/detail/instruction.hpp
	backend/quest/detail/instruction_validation.hpp
	backend/quest/detail/isometry_projector.hpp
	backend/quest/detail/logical_projector.hpp
	backend/quest/detail/lowering.hpp
	backend/quest/detail/native_api.hpp
	backend/quest/detail/native_cache.hpp
	backend/quest/detail/native_execution.hpp
	backend/quest/detail/native_resource.hpp
	backend/quest/detail/numerical_proof.hpp
	backend/quest/detail/planning.hpp
	backend/quest/detail/preparation_transaction.hpp
	backend/quest/detail/prepared_storage.hpp
	backend/quest/detail/prepared_transform_stages.hpp
	backend/quest/detail/projector_values.hpp
	backend/quest/detail/statevector.hpp
	backend/quest/detail/structured_scratch.hpp
	backend/quest/detail/transform_native.hpp
	backend/quest/detail/transform_preparation.hpp
	backend/quest/detail/transform_transaction.hpp
	backend/quest/detail/unitary_certificate.hpp
	backend/quest/detail/validation.hpp
	backend/quest/diagnostic_estimator.hpp
	backend/quest/diagnostic_prepared_map.hpp
	backend/quest/diagnostic_random.hpp
	backend/quest/diagnostic_telemetry.hpp
	circuit/arena.hpp
	circuit/content_identity.hpp
	circuit/execution_walk.hpp
	circuit/frozen_graph.hpp
	circuit/numeric_environment.hpp
	circuit/semantic_view.hpp
	standard_premise_classifier.hpp
	transforms/projected_encoding_factory_access.hpp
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
		qsp_solver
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

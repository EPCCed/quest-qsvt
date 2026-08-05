qsvt_add_private_test_access(
	qsvt_hadamard_test_access
	qsvt_hadamard_test_headers
	hadamard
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
	backend/quest/detail/structured_scratch.hpp
	backend/quest/detail/transform_native.hpp
	backend/quest/detail/transform_preparation.hpp
	backend/quest/detail/transform_transaction.hpp
	backend/quest/detail/unitary_certificate.hpp
	backend/quest/detail/validation.hpp
	circuit/arena.hpp
	circuit/content_identity.hpp
	circuit/execution_walk.hpp
	circuit/frozen_graph.hpp
	circuit/numeric_environment.hpp
	circuit/semantic_view.hpp
)

add_executable(unit_tests_hadamard)
target_sources(unit_tests_hadamard PRIVATE hadamard_tests.cpp)
target_link_libraries(
	unit_tests_hadamard
	PRIVATE
		quest_qsvt::quest_qsvt_warnings
		quest_qsvt::quest_qsvt_options
		quest_test_runner
		quest_qsvt::quest_test_support
		qsvt_hadamard_test_access
		Eigen3::Eigen
		range-v3::range-v3
		fmt::fmt-header-only
		spdlog::spdlog_header_only
		quest_qsvt::hadamard
		quest_qsvt::utilities
		quest_qsvt::qsvt_config
		QuEST::QuEST
)
if(MPI_FOUND)
	target_link_libraries(unit_tests_hadamard PRIVATE MPI::MPI_CXX)
endif()
qsvt_test_pin_runtime_output(unit_tests_hadamard)

add_executable(hadamard_public_header_test hadamard_public_header_test.cpp)
target_link_libraries(
	hadamard_public_header_test
	PRIVATE
		quest_qsvt::hadamard
		quest_qsvt::quest_qsvt_warnings
		quest_qsvt::quest_qsvt_options
)
qsvt_test_pin_runtime_output(hadamard_public_header_test)
add_test(
	NAME unittests.hadamard.public_header.compile_link
	COMMAND hadamard_public_header_test
)

add_executable(hadamard_lifecycle_test hadamard_lifecycle_test.cpp)
target_link_libraries(
	hadamard_lifecycle_test
	PRIVATE
		quest_qsvt::hadamard
		quest_qsvt::quest_qsvt_warnings
		quest_qsvt::quest_qsvt_options
)
qsvt_test_pin_runtime_output(hadamard_lifecycle_test)
add_test(
	NAME unittests.hadamard.lifecycle.process_isolated
	COMMAND hadamard_lifecycle_test
)

catch_discover_tests(
	unit_tests_hadamard
	TEST_PREFIX "unittests.hadamard."
	REPORTER XML
	OUTPUT_DIR "${QSVT_TOOLS_TEST_BINARY_DIR}"
	OUTPUT_PREFIX "unittests.hadamard."
	OUTPUT_SUFFIX .xml
)

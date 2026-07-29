add_library(qsvt_circuit_core)
add_library(quest_qsvt::circuit_core ALIAS qsvt_circuit_core)
target_compile_features(qsvt_circuit_core PUBLIC cxx_std_23)
target_compile_definitions(
	qsvt_circuit_core
	PUBLIC QSVT_CIRCUIT_IR_FAMILY_TYPED=1
)
target_include_directories(
	qsvt_circuit_core
	PUBLIC $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
set_target_properties(
	qsvt_circuit_core
	PROPERTIES
		QSVT_CIRCUIT_IR_FAMILY typed
		INTERFACE_QSVT_CIRCUIT_IR_FAMILY typed
)
target_link_libraries(
	qsvt_circuit_core
	PRIVATE quest_qsvt_options quest_qsvt_warnings
)
target_link_libraries(
	qsvt_circuit_core
	PUBLIC Eigen3::Eigen
					fmt::fmt-header-only
					range-v3::range-v3
					Boost::mp11
					Boost::hana
)
set_target_properties(qsvt_circuit_core PROPERTIES EXPORT_NAME circuit_core)
target_sources(
	qsvt_circuit_core
	PUBLIC FILE_SET
				 qsvt_headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 include
				 FILES
				 include/circuit.hpp
				 include/circuit/backend.hpp
				 include/circuit/capabilities.hpp
				 include/circuit/circuit.hpp
				 include/circuit/detail/expression_traits.hpp
				 include/circuit/detail/freeze_impl.hpp
				 include/circuit/errors.hpp
				 include/circuit/expression.hpp
				 include/circuit/freeze.hpp
				 include/circuit/inspection.hpp
				 include/circuit/ir_family.hpp
				 include/circuit/payloads.hpp
				 include/circuit/recording.hpp
				 include/circuit/stats.hpp
				 include/circuit/values.hpp
				 include/gates/gates.hpp
				 include/gates.hpp
				 include/gates/registry.hpp
				 include/gates/traits.hpp
	PRIVATE src/circuit/freeze.cpp
				src/circuit/execution_walk_v1.hpp
				src/circuit/inspection.cpp
				src/circuit/numeric_bounds.cpp
				src/circuit/numeric_bounds.hpp
				src/circuit/numeric_environment.cpp
				src/circuit/numeric_environment.hpp
				src/circuit/payload_factory_access.hpp
				src/circuit/recording.cpp
				src/circuit/semantic_view_v1.hpp
				src/circuit/stats.cpp
				src/circuit/stats_test_fixture.hpp
				src/circuit/gates.cpp
				src/circuit/payloads.cpp
				src/circuit/values.cpp
)
set_source_files_properties(
	src/circuit/numeric_bounds.cpp
	src/circuit/numeric_environment.cpp
	src/circuit/payloads.cpp
	PROPERTIES
		COMPILE_OPTIONS
			"$<$<COMPILE_LANG_AND_ID:CXX,Clang,AppleClang>:-ffp-model=strict>;$<$<COMPILE_LANG_AND_ID:CXX,GNU>:-fno-fast-math>;$<$<COMPILE_LANG_AND_ID:CXX,Clang,AppleClang,GNU>:-ffp-contract=off>;$<$<COMPILE_LANG_AND_ID:CXX,GNU>:-frounding-math>;$<$<COMPILE_LANG_AND_ID:CXX,GNU>:-ftrapping-math>;$<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/fp:strict>"
)

if(quest_qsvt_ENABLE_QUEST)
	add_library(qsvt_quest_executor)
	add_library(quest_qsvt::quest_executor ALIAS qsvt_quest_executor)
	target_compile_features(qsvt_quest_executor PUBLIC cxx_std_23)
	set_target_properties(
		qsvt_quest_executor
		PROPERTIES
			EXPORT_NAME quest_executor
			QSVT_CIRCUIT_IR_FAMILY typed
			INTERFACE_QSVT_CIRCUIT_IR_FAMILY typed
	)
	target_include_directories(
		qsvt_quest_executor
		PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src
	)
	target_link_libraries(
		qsvt_quest_executor
		PUBLIC qsvt_circuit_core
				QuEST::QuEST
		PRIVATE quest_qsvt_options
				quest_qsvt_warnings
	)
	target_sources(
		qsvt_quest_executor
		PUBLIC FILE_SET
				 qsvt_headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 include
				 FILES
				 include/backend/quest_executor.hpp
				 include/backend/quest_transforms.hpp
		PRIVATE src/backend/quest/detail/instruction.hpp
					src/backend/quest/detail/application_identity.hpp
					src/backend/quest/detail/application_traits.hpp
					src/backend/quest/detail/apply_instruction.hpp
					src/backend/quest/detail/execution_context.hpp
					src/backend/quest/detail/instruction_validation.hpp
					src/backend/quest/detail/isometry_projector.hpp
					src/backend/quest/detail/logical_projector.hpp
					src/backend/quest/detail/lowering.hpp
					src/backend/quest/detail/native_api.hpp
					src/backend/quest/detail/native_execution.hpp
					src/backend/quest/detail/native_cache.hpp
					src/backend/quest/detail/native_resource.hpp
					src/backend/quest/detail/numerical_proof.hpp
					src/backend/quest/detail/planning.hpp
					src/backend/quest/detail/preparation_transaction.hpp
					src/backend/quest/detail/prepared_stats.hpp
					src/backend/quest/detail/prepared_stats_layout.hpp
					src/backend/quest/detail/prepared_transform_stages.hpp
					src/backend/quest/detail/prepared_storage.hpp
					src/backend/quest/detail/projector_values.hpp
					src/backend/quest/detail/statevector.hpp
					src/backend/quest/detail/structured_scratch.hpp
					src/backend/quest/detail/transform_native.hpp
					src/backend/quest/detail/transform_preparation.hpp
					src/backend/quest/detail/transform_transaction.hpp
					src/backend/quest/detail/unitary_certificate.hpp
					src/backend/quest/detail/validation.hpp
					src/backend/quest/lowering.cpp
					src/backend/quest/executor.cpp
					src/backend/quest/native_api.cpp
					src/backend/quest/transform_execution.cpp
					src/backend/quest/native_cache.cpp
					src/backend/quest/numerical_proof.cpp
					src/backend/quest/planning.cpp
					src/backend/quest/structured_scratch.cpp
					src/backend/quest/unitary_certificate.cpp
					src/backend/quest/validation.cpp
	)
	set_source_files_properties(
		src/backend/quest/numerical_proof.cpp
		PROPERTIES
			COMPILE_OPTIONS
				"$<$<COMPILE_LANG_AND_ID:CXX,Clang,AppleClang>:-ffp-model=strict>;$<$<COMPILE_LANG_AND_ID:CXX,GNU>:-fno-fast-math>;$<$<COMPILE_LANG_AND_ID:CXX,Clang,AppleClang,GNU>:-ffp-contract=off>;$<$<COMPILE_LANG_AND_ID:CXX,GNU>:-frounding-math>;$<$<COMPILE_LANG_AND_ID:CXX,GNU>:-ftrapping-math>;$<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/fp:strict>"
	)
endif()

add_library(qsvt_transforms)
add_library(quest_qsvt::transforms ALIAS qsvt_transforms)
target_compile_features(qsvt_transforms PUBLIC cxx_std_23)
target_compile_definitions(
	qsvt_transforms
	PUBLIC QSVT_CIRCUIT_IR_FAMILY_TYPED=1
)
set_target_properties(
	qsvt_transforms
	PROPERTIES
		EXPORT_NAME transforms
		QSVT_CIRCUIT_IR_FAMILY typed
		INTERFACE_QSVT_CIRCUIT_IR_FAMILY typed
)
target_link_libraries(
	qsvt_transforms
	PUBLIC qsvt_circuit_core
			Eigen3::Eigen
			spdlog::spdlog_header_only
			qsvt_config
			utilities
			qsp_solver
			qsp_phase_conventions
	PRIVATE quest_qsvt_options quest_qsvt_warnings
)
target_sources(
	qsvt_transforms
	PUBLIC FILE_SET
				 qsvt_headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 include
				 FILES
				 include/base.hpp
				 include/circuit_utils.hpp
				 include/encoding/block_encoding.hpp
				 include/encoding/hermitianization.hpp
				 include/encoding/projected_unitary_encoding.hpp
				 include/gqsvt.hpp
				 include/gqsvt_controls.hpp
				 include/guarantees.hpp
				 include/pauli_decomposer.hpp
				 include/qsvt.hpp
				 include/standard_qsvt.hpp
				 include/transform.hpp
	PRIVATE src/base.cpp
				src/circuit_utils.cpp
				src/pauli_decomposer.cpp
				src/transforms/layout.cpp
				src/transforms/projected_unitary_encoding.cpp
				src/transforms/gqsvt_direct.cpp
				src/transforms/gqsvt_hermitianized.cpp
				src/transforms/gqsvt_multiplication.cpp
				src/transforms/standard_qsvt.cpp
)

if(quest_qsvt_ENABLE_QUEST)
	target_link_libraries(qsvt_quest_executor PUBLIC qsvt_transforms)
endif()

add_library(qsvt_analysis)
add_library(quest_qsvt::analysis ALIAS qsvt_analysis)
target_compile_features(qsvt_analysis PUBLIC cxx_std_23)
target_compile_definitions(
	qsvt_analysis
	PUBLIC QSVT_CIRCUIT_IR_FAMILY_TYPED=1
)
set_target_properties(
	qsvt_analysis
	PROPERTIES
		EXPORT_NAME analysis
		QSVT_CIRCUIT_IR_FAMILY typed
		INTERFACE_QSVT_CIRCUIT_IR_FAMILY typed
)
target_link_libraries(
	qsvt_analysis
	PUBLIC qsvt_transforms
	PRIVATE quest_qsvt_options quest_qsvt_warnings
)
target_sources(
	qsvt_analysis
	PUBLIC FILE_SET
				 qsvt_headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 include
				 FILES
				 include/error_analysis.hpp
	PRIVATE src/error_analysis.cpp
)

if(quest_qsvt_ENABLE_QUEST)
	add_library(qsvt_hadamard)
	add_library(quest_qsvt::hadamard ALIAS qsvt_hadamard)
	target_compile_features(qsvt_hadamard PUBLIC cxx_std_23)
	target_compile_definitions(
		qsvt_hadamard
		PUBLIC QSVT_CIRCUIT_IR_FAMILY_TYPED=1
	)
	set_target_properties(
		qsvt_hadamard
		PROPERTIES
			EXPORT_NAME hadamard
			QSVT_CIRCUIT_IR_FAMILY typed
			INTERFACE_QSVT_CIRCUIT_IR_FAMILY typed
	)
	target_include_directories(
		qsvt_hadamard
		PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src
	)
	target_link_libraries(
		qsvt_hadamard
		PUBLIC qsvt_transforms qsvt_quest_executor
		PRIVATE quest_qsvt_options quest_qsvt_warnings
	)
	target_sources(
		qsvt_hadamard
		PUBLIC FILE_SET
				 qsvt_headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 include
				 FILES
				 include/hadamard.hpp
		PRIVATE src/hadamard.cpp
	)

	add_library(qsvt_quest_diagnostics)
	add_library(quest_qsvt::quest_diagnostics ALIAS qsvt_quest_diagnostics)
	target_compile_features(qsvt_quest_diagnostics PUBLIC cxx_std_23)
	target_compile_definitions(
		qsvt_quest_diagnostics
		PUBLIC QSVT_CIRCUIT_IR_FAMILY_TYPED=1
	)
	set_target_properties(
		qsvt_quest_diagnostics
		PROPERTIES
			EXPORT_NAME quest_diagnostics
			QSVT_CIRCUIT_IR_FAMILY typed
			INTERFACE_QSVT_CIRCUIT_IR_FAMILY typed
	)
	target_include_directories(
		qsvt_quest_diagnostics
		PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src
	)
	target_link_libraries(
		qsvt_quest_diagnostics
		PUBLIC qsvt_transforms qsvt_analysis qsvt_quest_executor QuEST::QuEST
		PRIVATE quest_qsvt_options quest_qsvt_warnings
	)
	target_sources(
		qsvt_quest_diagnostics
		PUBLIC FILE_SET
				 qsvt_headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 include
				 FILES
				 include/backend/quest_diagnostics.hpp
		PRIVATE src/backend/quest/diagnostics.cpp
	)
endif()

add_library(qsvt_tools INTERFACE)
add_library(quest_qsvt::qsvt_tools ALIAS qsvt_tools)
target_compile_definitions(
	qsvt_tools
	INTERFACE QSVT_CIRCUIT_IR_FAMILY_TYPED=1
)
target_link_libraries(
	qsvt_tools
	INTERFACE qsvt_circuit_core qsvt_transforms qsvt_analysis
)
if(quest_qsvt_ENABLE_QUEST)
	target_link_libraries(
		qsvt_tools
		INTERFACE qsvt_quest_executor qsvt_quest_diagnostics qsvt_hadamard
	)
endif()
set_target_properties(
	qsvt_tools
	PROPERTIES
		EXPORT_NAME qsvt_tools
		QSVT_CIRCUIT_IR_FAMILY typed
		INTERFACE_QSVT_CIRCUIT_IR_FAMILY typed
)

if(OpenMP_FOUND)
	target_link_libraries(qsvt_transforms PRIVATE OpenMP::OpenMP_CXX)
endif()

if(BLAS_FOUND)
	target_link_libraries(qsvt_transforms PUBLIC BLAS::BLAS)
endif()
if(LAPACK_FOUND)
	target_link_libraries(qsvt_transforms PUBLIC LAPACK::LAPACK)
endif()

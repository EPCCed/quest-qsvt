add_library(qsvt_circuit_core)
add_library(quest_qsvt::circuit_core ALIAS qsvt_circuit_core)
target_compile_features(qsvt_circuit_core PUBLIC cxx_std_23)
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
				 include/circuit/backend.hpp
				 include/circuit/capabilities.hpp
				 include/circuit/circuit.hpp
				 include/circuit/detail/expression_traits.hpp
				 include/circuit/detail/freeze_impl.hpp
				 include/circuit/errors.hpp
				 include/circuit/expression.hpp
				 include/circuit/freeze.hpp
				 include/circuit/inspection.hpp
				 include/circuit/payloads.hpp
				 include/circuit/recording.hpp
				 include/circuit/stats.hpp
				 include/circuit/values.hpp
				 include/gates/gates.hpp
				 include/gates/registry.hpp
				 include/gates/traits.hpp
	PRIVATE src/circuit/freeze.cpp
				src/circuit/execution_walk_v1.hpp
				src/circuit/inspection.cpp
				src/circuit/numeric_bounds.cpp
				src/circuit/numeric_bounds.hpp
				src/circuit/numeric_environment.cpp
				src/circuit/numeric_environment.hpp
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
	src/circuit/payloads.cpp
	PROPERTIES
		COMPILE_OPTIONS
			"$<$<COMPILE_LANG_AND_ID:CXX,Clang,AppleClang,GNU>:-ffp-contract=off>;$<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/fp:strict>"
)
set_source_files_properties(
	src/circuit/numeric_environment.cpp
	PROPERTIES
		COMPILE_OPTIONS
			"$<$<COMPILE_LANG_AND_ID:CXX,Clang,AppleClang>:-ffp-model=strict>"
			"$<$<COMPILE_LANG_AND_ID:CXX,GNU>:-ffp-contract=off>"
			"$<$<COMPILE_LANG_AND_ID:CXX,GNU>:-frounding-math>"
			"$<$<COMPILE_LANG_AND_ID:CXX,GNU>:-ftrapping-math>"
			"$<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/fp:strict>"
)

add_library(qsvt_quest_executor)
add_library(quest_qsvt::quest_executor ALIAS qsvt_quest_executor)
target_compile_features(qsvt_quest_executor PUBLIC cxx_std_23)
set_target_properties(qsvt_quest_executor PROPERTIES EXPORT_NAME executor)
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
	PRIVATE src/backend/quest/detail/instruction.hpp
				src/backend/quest/detail/application_identity.hpp
				src/backend/quest/detail/application_traits.hpp
				src/backend/quest/detail/apply_instruction.hpp
				src/backend/quest/detail/execution_context.hpp
				src/backend/quest/detail/instruction_validation.hpp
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
				src/backend/quest/detail/prepared_storage.hpp
				src/backend/quest/detail/projector_values.hpp
				src/backend/quest/detail/structured_scratch.hpp
				src/backend/quest/detail/unitary_certificate.hpp
				src/backend/quest/detail/validation.hpp
				src/backend/quest/lowering.cpp
				src/backend/quest/executor.cpp
				src/backend/quest/native_api.cpp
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
			"$<$<COMPILE_LANG_AND_ID:CXX,Clang,AppleClang,GNU>:-ffp-contract=off>;$<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/fp:strict>"
)

add_library(qsvt_tools)

add_library(quest_qsvt::qsvt_tools ALIAS qsvt_tools)
target_link_libraries(qsvt_tools PRIVATE quest_qsvt_options quest_qsvt_warnings)
target_link_libraries(qsvt_tools PUBLIC fmt::fmt-header-only)
target_link_libraries(qsvt_tools PUBLIC spdlog::spdlog_header_only)
target_link_libraries(qsvt_tools PUBLIC Eigen3::Eigen)
target_link_libraries(qsvt_tools PUBLIC range-v3::range-v3)

target_link_libraries(qsvt_tools PUBLIC utilities)
target_link_libraries(qsvt_tools PUBLIC QuEST::QuEST)
target_link_libraries(qsvt_tools PUBLIC qsvt_config)
target_link_libraries(qsvt_tools PUBLIC convert)
target_link_libraries(qsvt_tools PUBLIC qsp_phase_conventions)

target_sources(
	qsvt_tools
	PUBLIC FILE_SET
				 qsvt_headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 include
				 FILES
				 include/qsvt.hpp
				 include/base.hpp
				 include/circuit.hpp
				 include/error_analysis.hpp
				 include/matrix_payload.hpp
				 include/circuit_utils.hpp
				 include/standard_qsvt.hpp
				 include/encoding/block_encoding.hpp
				 include/encoding/hermitianization.hpp
				 include/encoding/projected_unitary_encoding.hpp
				 include/gates.hpp
				 include/gates/base.hpp
				 include/gates/controlled.hpp
				 include/gates/multi_qubit.hpp
				 include/gates/projector.hpp
				 include/gates/single_qubit.hpp
				 include/gates/variant.hpp
				 include/hadamard.hpp
				 include/pauli_decomposer.hpp
)

target_sources(
	qsvt_tools
	PRIVATE src/base.cpp
					src/error_analysis.cpp
					src/circuit/factories.cpp
					src/circuit/gate_transforms.cpp
					src/circuit/gqsvt_builders.cpp
					src/circuit/layouts.cpp
					src/circuit/standard_builders.cpp
					src/circuit_utils.cpp
					src/projected_unitary_encoding.cpp
					src/standard_qsvt.cpp
					src/gates.cpp
					src/hadamard.cpp
					src/pauli_decomposer.cpp
)

if(OpenMP_FOUND)
	target_link_libraries(qsvt_tools PRIVATE OpenMP::OpenMP_CXX)
endif()
if(MPI_FOUND)
	target_link_libraries(qsvt_tools PRIVATE MPI::MPI_CXX)
endif()

if(BLAS_FOUND)
	target_link_libraries(qsvt_tools PUBLIC BLAS::BLAS)
endif()
if(LAPACK_FOUND)
	target_link_libraries(qsvt_tools PUBLIC LAPACK::LAPACK)
endif()

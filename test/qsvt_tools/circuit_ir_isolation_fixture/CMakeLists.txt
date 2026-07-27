cmake_minimum_required(VERSION 3.28)
project(circuit_ir_isolation_fixture LANGUAGES NONE)

include("${QUEST_QSVT_SOURCE_DIR}/cmake/CircuitIRIsolation.cmake")

add_library(legacy_ir INTERFACE)
set_target_properties(
	legacy_ir
	PROPERTIES
		QSVT_CIRCUIT_IR_FAMILY legacy
		INTERFACE_QSVT_CIRCUIT_IR_FAMILY legacy
)

add_library(typed_ir INTERFACE)
set_target_properties(
	typed_ir
	PROPERTIES
		QSVT_CIRCUIT_IR_FAMILY typed
		INTERFACE_QSVT_CIRCUIT_IR_FAMILY typed
)

add_library(legacy_transitive INTERFACE)
target_link_libraries(legacy_transitive INTERFACE legacy_ir)

add_library(typed_transitive INTERFACE)
target_link_libraries(typed_transitive INTERFACE typed_ir)

add_library(unrelated_consumer INTERFACE)

if(FIXTURE_MODE STREQUAL "plain")
	add_library(mixed_consumer INTERFACE)
	target_link_libraries(
		mixed_consumer
		INTERFACE legacy_transitive typed_transitive
	)
elseif(FIXTURE_MODE STREQUAL "conditional")
	add_library(mixed_consumer INTERFACE)
	target_link_libraries(
		mixed_consumer
		INTERFACE legacy_transitive "$<$<BOOL:1>:typed_ir>"
	)
elseif(FIXTURE_MODE STREQUAL "direct")
	add_library(direct_injector INTERFACE)
	set_property(
		TARGET direct_injector
		PROPERTY INTERFACE_LINK_LIBRARIES_DIRECT typed_ir
	)
	add_library(mixed_consumer INTERFACE)
	target_link_libraries(
		mixed_consumer
		INTERFACE legacy_transitive direct_injector
	)
elseif(FIXTURE_MODE STREQUAL "object")
	add_library(legacy_objects OBJECT IMPORTED)
	set_target_properties(
		legacy_objects
		PROPERTIES
			QSVT_CIRCUIT_IR_FAMILY legacy
			INTERFACE_QSVT_CIRCUIT_IR_FAMILY legacy
			IMPORTED_OBJECTS "${CMAKE_CURRENT_LIST_DIR}/legacy-object"
	)
	add_library(mixed_consumer INTERFACE)
	target_sources(
		mixed_consumer
		INTERFACE $<TARGET_OBJECTS:legacy_objects>
	)
	target_link_libraries(mixed_consumer INTERFACE typed_transitive)
elseif(FIXTURE_MODE STREQUAL "compatible")
	add_library(legacy_compatible INTERFACE)
	set_target_properties(
		legacy_compatible
		PROPERTIES INTERFACE_QSVT_CIRCUIT_IR_FAMILY legacy
	)
	add_library(typed_compatible INTERFACE)
	set_target_properties(
		typed_compatible
		PROPERTIES INTERFACE_QSVT_CIRCUIT_IR_FAMILY typed
	)
	add_library(mixed_consumer INTERFACE)
	target_link_libraries(
		mixed_consumer
		INTERFACE legacy_compatible typed_compatible
	)
else()
	message(FATAL_ERROR "unknown FIXTURE_MODE: ${FIXTURE_MODE}")
endif()

quest_qsvt_audit_circuit_ir_link_closures()

if(FIXTURE_MODE STREQUAL "compatible")
	get_target_property(
		compatible_properties
		mixed_consumer
		COMPATIBLE_INTERFACE_STRING
	)
	if(NOT QSVT_CIRCUIT_IR_FAMILY IN_LIST compatible_properties)
		message(FATAL_ERROR
			"audited consumer root is missing the circuit-IR compatibility guard")
	endif()
	get_property(
		unrelated_guard_is_set
		TARGET unrelated_consumer
		PROPERTY COMPATIBLE_INTERFACE_STRING
		SET
	)
	if(unrelated_guard_is_set)
		message(FATAL_ERROR
			"circuit-IR audit modified an unrelated consumer root")
	endif()
endif()

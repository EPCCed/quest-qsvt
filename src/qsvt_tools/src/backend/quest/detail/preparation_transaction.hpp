#pragma once

#include "native_cache.hpp"
#include "native_execution.hpp"
#include "numerical_proof.hpp"
#include "planning.hpp"
#include "prepared_storage.hpp"

#include <backend/quest_executor.hpp>

#include <circuit/circuit.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>

namespace qsvt_tools::backend::quest::detail {

struct PreparedStorageSnapshot;

/** Half-open instruction range within one fully preflighted prepared program.
 */
struct PreparedInstructionRange final {
	std::size_t offset{};
	std::size_t count{};
	auto operator==(PreparedInstructionRange const&) const -> bool = default;
};

enum class PreparationStage : std::uint8_t {
	environment_and_epsilon,
	lowering,
	validation,
	planning,
	storage_and_reserve_factories,
	materialize_metadata,
	prove_materialized_values,
	publish_native_owners_and_scratch,
};

struct PreparationObserverRef final {
	void* context{};
	void (*stage)(void*, PreparationStage) noexcept {};
	void (*validated_instruction)(void*, std::size_t) noexcept {};
	void (*storage_rejected)(void*, PreparedStorageIssue const&) noexcept {};
	void (*storage_finalized)(void*, PreparedStorageSnapshot const&) noexcept {};
	void (*validation_released)(void*, bool) noexcept {};
	void (*native_publication_started)(void*) noexcept {};

	void enter(PreparationStage selected) const noexcept {
		if (stage != nullptr) {
			stage(context, selected);
		}
	}

	[[nodiscard]] auto validation_observer() const noexcept
			-> ValidationObserverRef {
		return {.context = context, .instruction_validated = validated_instruction};
	}

	void reject_storage(PreparedStorageIssue const& issue) const noexcept {
		if (storage_rejected != nullptr) {
			storage_rejected(context, issue);
		}
	}

	void finalize_storage(
			PreparedStorageSnapshot const& snapshot) const noexcept {
		if (storage_finalized != nullptr) {
			storage_finalized(context, snapshot);
		}
	}

	void release_validation(bool lease_active) const noexcept {
		if (validation_released != nullptr) {
			validation_released(context, lease_active);
		}
	}

	void start_native_publication() const noexcept {
		if (native_publication_started != nullptr) {
			native_publication_started(context);
		}
	}
};

struct PreparationControls final {
	PreparedStorageLimits storage_limits{};
	ContentCatalogLimits content_catalog_limits{};
	ProgramPlannerFunctions planners{};
	PreparationObserverRef observer{};
	NativeLifetimeObserverRef native_lifetime{};
	ScratchFactoryObserverRef scratch_factory{};
};

struct VectorStorageSnapshot final {
	void const* data_identity{};
	std::size_t size{};
	std::size_t capacity{};
	std::size_t element_bytes{};
	auto operator==(VectorStorageSnapshot const&) const -> bool = default;
};

struct PreparedStorageSnapshot final {
	std::size_t implementation_object_bytes{};
	VectorStorageSnapshot lowered_instructions{};
	VectorStorageSnapshot lowered_targets{};
	VectorStorageSnapshot lowered_controls{};
	VectorStorageSnapshot lowered_scalars{};
	VectorStorageSnapshot lowered_payloads{};
	VectorStorageSnapshot bindings{};
	VectorStorageSnapshot metadata{};
	VectorStorageSnapshot targets{};
	VectorStorageSnapshot controls{};
	VectorStorageSnapshot states{};
	VectorStorageSnapshot structural_controls{};
	VectorStorageSnapshot structural_states{};
	testing::NativeCacheStorageSnapshot cache{};
	testing::CoordinateCoverStorageSnapshot coordinate_covers{};
	testing::CoordinateStorageSnapshot coordinate{};
	testing::ScratchStorageSnapshot scratch{};
	auto operator==(PreparedStorageSnapshot const&) const -> bool = default;
};

namespace testing {

enum class PreparedPreflightFault : std::uint8_t {
	malformed_target_slice,
	target_out_of_range,
	control_out_of_range,
	target_control_overlap,
};

}  // namespace testing

struct PreparationTransactionAccess final {
	[[nodiscard]] static auto prepare(circuit::SemanticCircuitView,
	                                  PreparationControls = {})
			-> std::expected<PreparedCircuit, PrepareError>;
	[[nodiscard]] static auto execute_cold(circuit::SemanticCircuitView,
	                                       Qureg&,
	                                       PreparationControls = {},
	                                       NativeExecutionRef const* = nullptr)
			-> std::expected<ExecutionStats, ExecutionError>;
	[[nodiscard]] static auto execute_prepared(PreparedCircuit&,
	                                           Qureg&,
	                                           NativeExecutionRef)
			-> std::expected<ExecutionStats, ExecutionError>;
	[[nodiscard]] static auto execute_preflighted_range(PreparedCircuit&,
	                                                    Qureg&,
	                                                    PreparedInstructionRange,
	                                                    NativeExecutionRef)
			-> std::expected<ExecutionStats, ExecutionError>;
	[[nodiscard]] static auto execute_preflighted_range(PreparedCircuit&,
	                                                    Qureg&,
	                                                    PreparedInstructionRange)
			-> std::expected<ExecutionStats, ExecutionError>;
	[[nodiscard]] static auto preflight_prepared(PreparedCircuit const&,
	                                             Qureg const&)
			-> std::expected<void, ExecutionError>;
	[[nodiscard]] static auto storage_snapshot(PreparedCircuit const&) noexcept
			-> PreparedStorageSnapshot;
	[[nodiscard]] static auto content_catalog_active(
			PreparedCircuit const&) noexcept -> bool;
	[[nodiscard]] static auto content_catalog_backing_blocks(
			PreparedCircuit const&) noexcept -> std::size_t;
	[[nodiscard]] static auto scratch_pristine(PreparedCircuit const&) noexcept
			-> bool;
	[[nodiscard]] static auto inject_preflight_fault(
			PreparedCircuit&,
			testing::PreparedPreflightFault) noexcept -> bool;
};

namespace testing {

template <circuit::CircuitCapabilities Caps>
[[nodiscard]] auto prepare(circuit::Circuit<Caps> const& circuit,
                           PreparationControls controls)
		-> std::expected<PreparedCircuit, PrepareError> {
	return PreparationTransactionAccess::prepare(circuit::semantic_view(circuit),
	                                             controls);
}

template <circuit::CircuitCapabilities Caps>
[[nodiscard]] auto execute_cold(circuit::Circuit<Caps> const& circuit,
                                Qureg& target,
                                PreparationControls controls)
		-> std::expected<ExecutionStats, ExecutionError> {
	return PreparationTransactionAccess::execute_cold(
			circuit::semantic_view(circuit), target, controls);
}

template <circuit::CircuitCapabilities Caps, class Api>
	requires std::constructible_from<NativeExecutionRef, Api&>
[[nodiscard]] auto execute_cold(circuit::Circuit<Caps> const& circuit,
                                Qureg& target,
                                PreparationControls controls,
                                Api& application_api)
		-> std::expected<ExecutionStats, ExecutionError> {
	auto application = NativeExecutionRef{application_api};
	return PreparationTransactionAccess::execute_cold(
			circuit::semantic_view(circuit), target, controls,
			std::addressof(application));
}

[[nodiscard]] inline auto storage_snapshot(
		PreparedCircuit const& prepared) noexcept -> PreparedStorageSnapshot {
	return PreparationTransactionAccess::storage_snapshot(prepared);
}

[[nodiscard]] inline auto content_catalog_active(
		PreparedCircuit const& prepared) noexcept -> bool {
	return PreparationTransactionAccess::content_catalog_active(prepared);
}

[[nodiscard]] inline auto content_catalog_backing_blocks(
		PreparedCircuit const& prepared) noexcept -> std::size_t {
	return PreparationTransactionAccess::content_catalog_backing_blocks(prepared);
}

[[nodiscard]] inline auto scratch_pristine(
		PreparedCircuit const& prepared) noexcept -> bool {
	return PreparationTransactionAccess::scratch_pristine(prepared);
}

[[nodiscard]] inline auto inject_preflight_fault(
		PreparedCircuit& prepared,
		PreparedPreflightFault fault) noexcept -> bool {
	return PreparationTransactionAccess::inject_preflight_fault(prepared, fault);
}

}  // namespace testing
}  // namespace qsvt_tools::backend::quest::detail

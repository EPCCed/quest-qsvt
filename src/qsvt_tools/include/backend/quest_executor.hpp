#pragma once

#include <circuit/ir_family.hpp>
#include <circuit/circuit.hpp>

#include <quest.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace qsvt_tools::backend::quest {

namespace detail {
struct PreparationTransactionAccess;
}

enum class PrepareErrorCode : std::uint8_t {
	environment_inactive,
	lowering_failed,
	size_overflow,
	quest_validation_incompatible,
};

struct PrepareError final {
	PrepareErrorCode code{};
	std::optional<std::size_t> instruction_index{};
	std::string detail;
};

enum class ExecutionErrorCode : std::uint8_t {
	invalid_prepared_circuit,
	environment_inactive,
	invalid_qureg,
	insufficient_qubits,
	distributed_matrix_too_large,
	numeric_environment_changed,
	validation_epsilon_changed,
	preparation_failed,
};

enum class QuregScalarInvariant : std::uint8_t {
	nonpositive_num_qubits,
	invalid_density_flag,
	amplitude_exponent_overflow,
	amplitude_count_mismatch,
};

struct ExecutionError final {
	ExecutionErrorCode code{};
	std::optional<std::size_t> instruction_index{};
	std::optional<QuregScalarInvariant> qureg_invariant{};
	std::optional<PrepareError> preparation_cause{};
	std::string detail;
};

struct ExecutionStats final {
	std::size_t instructions_applied{};
	std::size_t preparation_storage_blocks{};
	std::size_t application_storage_blocks{};
	std::size_t native_matrix_compilations{};
	std::size_t scratch_refills{};
	std::size_t scratch_syncs{};
	std::size_t coordinate_native_calls{};
};

struct PreparedHostCapacityBytes final {
	std::size_t implementation_object_bytes{};
	std::size_t lowered_program_capacity_bytes{};
	std::size_t native_binding_capacity_bytes{};
	std::size_t application_metadata_capacity_bytes{};
	std::size_t execution_workspace_capacity_bytes{};
	std::size_t native_cache_owner_capacity_bytes{};
	std::size_t native_cache_lookup_capacity_bytes{};
	std::size_t scratch_entry_capacity_bytes{};
	std::size_t coordinate_workspace_capacity_bytes{};
	std::size_t coordinate_cover_capacity_bytes{};
};

struct PreparedCircuitStats final {
	std::size_t instruction_count{};
	PreparedHostCapacityBytes host_capacity_bytes{};
	std::size_t native_matrix_compilations{};
	std::size_t native_matrix_cache_hits{};
	std::size_t native_host_element_bytes{};
	std::optional<std::size_t> modeled_native_device_element_bytes{};
	std::size_t peak_native_host_element_bytes{};
	std::optional<std::size_t> peak_modeled_native_device_element_bytes{};
	std::size_t structured_scratch_matrices{};
	std::size_t resident_scratch_element_bytes{};
	std::size_t largest_scratch_element_bytes{};
	std::size_t coordinate_projector_compilations{};
	std::size_t coordinate_projector_cache_hits{};
	std::size_t coordinate_cover_cubes{};
	std::size_t coordinate_cover_cube_capacity{};
	std::size_t coordinate_uncompressed_selected_count{};
	std::size_t predicted_coordinate_native_calls{};
	std::size_t live_native_handles{};
	std::size_t total_modeled_prepared_host_bytes{};
	bool host_model_arithmetic_complete{true};
	bool device_model_available{false};
	bool overflow{false};
};

/**
 * Move-only prepared QuEST execution plan with stable native ownership.
 *
 * A prepared circuit owns its lowered semantic program, retained payload
 * lifetimes, and native execution storage; the source Circuit therefore
 * remains immutable and may be read concurrently. It borrows the caller's
 * already-active QuEST environment and must be destroyed before that
 * environment is finalized.
 *
 * Moving transfers that ownership. A moved-from object is invalid:
 * valid() is false, stats() is value-initialized, required_qubits() is
 * std::nullopt, and execute() reports invalid_prepared_circuit without reading
 * or mutating its Qureg argument.
 */
class PreparedCircuit final {
 public:
	~PreparedCircuit();
	PreparedCircuit(PreparedCircuit&&) noexcept;
	auto operator=(PreparedCircuit&&) noexcept -> PreparedCircuit&;
	PreparedCircuit(PreparedCircuit const&) = delete;
	auto operator=(PreparedCircuit const&) -> PreparedCircuit& = delete;

	[[nodiscard]] auto execute(Qureg&)
			-> std::expected<ExecutionStats, ExecutionError>;
	[[nodiscard]] auto valid() const noexcept -> bool;
	[[nodiscard]] auto stats() const noexcept -> PreparedCircuitStats;
	[[nodiscard]] auto required_qubits() const noexcept
			-> std::optional<std::uint32_t>;

 private:
	struct Impl;
	explicit PreparedCircuit(std::unique_ptr<Impl> implementation) noexcept;
	std::unique_ptr<Impl> impl_;
	friend class QuESTExecutor;
	friend struct detail::PreparationTransactionAccess;
};

/**
 * Stateless entry point for cold and prepared QuEST execution.
 *
 * The executor borrows an already-active QuEST environment. It never
 * initializes or finalizes that environment, changes its process-global error
 * handler or validation configuration, or uses hidden thread-local state.
 *
 * The caller must externally synchronize prepare(), execute(), movement and
 * destruction of prepared objects, environment finalization, and changes to
 * QuEST validation or error-handler configuration.
 */
class QuESTExecutor final {
 public:
	template <circuit::CircuitCapabilities Caps>
	[[nodiscard]] auto execute(circuit::Circuit<Caps> const& circuit,
	                           Qureg& target) const
			-> std::expected<ExecutionStats, ExecutionError> {
		return execute_erased(circuit::semantic_view_v1(circuit), target);
	}

	template <circuit::CircuitCapabilities Caps>
	[[nodiscard]] auto prepare(circuit::Circuit<Caps> const& circuit) const
			-> std::expected<PreparedCircuit, PrepareError> {
		return prepare_erased(circuit::semantic_view_v1(circuit));
	}

 private:
	[[nodiscard]] auto execute_erased(circuit::SemanticCircuitViewV1,
	                                  Qureg&) const
			-> std::expected<ExecutionStats, ExecutionError>;
	[[nodiscard]] auto prepare_erased(circuit::SemanticCircuitViewV1) const
			-> std::expected<PreparedCircuit, PrepareError>;
};

}  // namespace qsvt_tools::backend::quest

#pragma once

#include <backend/quest_executor.hpp>
#include <gqsvt.hpp>
#include <transform.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <variant>

namespace qsvt_tools::backend::quest {

/** QuEST failure retained beneath its backend-neutral transform context. */
struct QuestTransformError final {
	qsvt_tools::TransformExecutionError context;
	std::variant<std::monostate, PrepareError, ExecutionError> cause;
};

struct PreparedTransformStats final {
	std::size_t prepared_programs{};
	std::size_t logical_unitary_stages{};
	std::size_t main_instruction_count{};
	std::size_t continuation_instruction_count{};
	std::size_t unique_projectors{};
	std::size_t projector_cache_hits{};
	std::size_t native_projector_compilations{};
	std::size_t native_projector_host_element_bytes{};
	std::size_t structured_scratch_matrices{};
	std::size_t resident_scratch_element_bytes{};
	/** Heap-owned transform/layout/projector shells, excluding native elements.
	 */
	std::size_t transform_owner_host_bytes{};
	/** Shared program plus transform owners and native projector elements. */
	std::size_t total_modeled_prepared_host_bytes{};
	/** Shared-program and projector native host elements, counted once. */
	std::size_t total_native_host_element_bytes{};
	bool host_model_arithmetic_complete{true};
	bool overflow{false};
	PreparedCircuitStats shared_program{};
	ExecutionStats last_execution{};
};

/**
 * Move-only prepared unitary-and-postselection stage plan.
 *
 * The object owns all compiled native matrices but borrows the continuously
 * active QuEST environment in which they were created. It must be destroyed
 * before `finalizeQuESTEnv()`. Preparation, execution, movement, destruction,
 * QuEST validation-setting changes, and environment finalization require
 * external synchronization. `execute()` runs the admitted main, projection,
 * and continuation stages and returns absolute probability evidence without
 * conditioning the register. A moved-from object is invalid and reports a
 * structured error instead of touching the supplied register.
 */
class PreparedTransform final {
 public:
	~PreparedTransform();
	PreparedTransform(PreparedTransform&&) noexcept;
	auto operator=(PreparedTransform&&) noexcept -> PreparedTransform&;
	PreparedTransform(PreparedTransform const&) = delete;
	auto operator=(PreparedTransform const&) -> PreparedTransform& = delete;

	[[nodiscard]] auto execute(Qureg&)
			-> std::expected<PostselectionResult, QuestTransformError>;
	[[nodiscard]] auto valid() const noexcept -> bool;
	[[nodiscard]] auto stats() const noexcept -> PreparedTransformStats;
	[[nodiscard]] auto required_qubits() const noexcept
			-> std::optional<std::uint32_t>;

 private:
	struct Impl;
	explicit PreparedTransform(std::unique_ptr<Impl> implementation) noexcept;
	std::unique_ptr<Impl> impl_;

	friend auto prepare(QuESTExecutor const&, GQSVTTransform const&)
			-> std::expected<PreparedTransform, QuestTransformError>;
};

/** Prepare every unitary, projector, and continuation in one owned stage plan. */
[[nodiscard]] auto prepare(QuESTExecutor const&, GQSVTTransform const&)
		-> std::expected<PreparedTransform, QuestTransformError>;

/** Cold prepare-and-execute convenience preserving absolute postselection mass. */
[[nodiscard]] auto execute(QuESTExecutor const&, GQSVTTransform const&, Qureg&)
		-> std::expected<PostselectionResult, QuestTransformError>;

/**
 * Normalize a pure-state register using previously returned absolute evidence.
 *
 * The function validates finite nonnegative inputs, rejects zero success, and
 * rereads the register's current total probability. It mutates the register
 * only when that value agrees with `result.output_probability` within the
 * supplied finite nonnegative tolerance, so stale evidence is rejected. A
 * density-matrix register is not a supported conditioning target.
 */
[[nodiscard]] auto condition(Qureg&,
                             PostselectionResult const&,
                             double tolerance = 1e-15)
		-> std::expected<void, QuestTransformError>;

}  // namespace qsvt_tools::backend::quest

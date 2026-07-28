#pragma once

#include <backend/quest_executor.hpp>
#include <gqsvt.hpp>
#include <transform.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>

namespace qsvt_tools::backend::quest {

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
 * external synchronization.
 */
class PreparedTransform final {
 public:
	~PreparedTransform();
	PreparedTransform(PreparedTransform&&) noexcept;
	auto operator=(PreparedTransform&&) noexcept -> PreparedTransform&;
	PreparedTransform(PreparedTransform const&) = delete;
	auto operator=(PreparedTransform const&) -> PreparedTransform& = delete;

	[[nodiscard]] auto execute(Qureg&)
			-> std::expected<PostselectionResult, TransformExecutionError>;
	[[nodiscard]] auto valid() const noexcept -> bool;
	[[nodiscard]] auto stats() const noexcept -> PreparedTransformStats;
	[[nodiscard]] auto required_qubits() const noexcept
			-> std::optional<std::uint32_t>;

 private:
	struct Impl;
	explicit PreparedTransform(std::unique_ptr<Impl> implementation) noexcept;
	std::unique_ptr<Impl> impl_;

	friend auto prepare(QuESTExecutor const&, GQSVTTransform const&)
			-> std::expected<PreparedTransform, TransformExecutionError>;
};

[[nodiscard]] auto prepare(QuESTExecutor const&, GQSVTTransform const&)
		-> std::expected<PreparedTransform, TransformExecutionError>;

[[nodiscard]] auto execute(QuESTExecutor const&, GQSVTTransform const&, Qureg&)
		-> std::expected<PostselectionResult, TransformExecutionError>;

[[nodiscard]] auto condition(Qureg&,
                             PostselectionResult const&,
                             double tolerance = 1e-15)
		-> std::expected<void, TransformExecutionError>;

}  // namespace qsvt_tools::backend::quest

#pragma once

#include "instruction_validation.hpp"
#include "lowering.hpp"

#include <circuit/numeric_environment.hpp>

#include <array>
#include <cassert>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <variant>

namespace qsvt_tools::backend::quest::detail {

struct ScratchIssue;

enum class InstructionField : std::uint8_t {
	ordinal,
	targets,
	controls,
	scalars,
	payloads,
	qubit,
	control_state,
	overlap,
	matrix_dimension,
	pauli_mask,
	prepared_value,
	numerical_proof,
	projector_generation,
	coefficient,
};

enum class InstructionIssueCode : std::uint8_t {
	invalid,
	size_overflow,
};

struct InstructionIssue final {
	InstructionIssueCode code{};
	InstructionField field{};
	std::size_t instruction_index{};
	std::array<std::uint64_t, 4> context{};
	std::uint8_t context_size{};
	auto operator==(InstructionIssue const&) const -> bool = default;
};

enum class PayloadIssueCode : std::uint8_t {
	null_handle,
	numeric_environment_mismatch,
};

struct PayloadIssue final {
	PayloadIssueCode code{};
	std::size_t payload_index{};
	std::size_t alternative{};
	auto operator==(PayloadIssue const&) const -> bool = default;
};

using ProgramIssue = std::variant<InstructionIssue, PayloadIssue>;

struct InstructionView final {
	std::size_t instruction_index{};
	std::reference_wrapper<LoweredInstruction const> instruction;
	std::span<circuit::Qubit const> targets;
	std::span<circuit::Control const> controls;
	std::span<double const> scalars;
	std::span<PreparedPayloadHandle const> payloads;
};

struct ValidationObserverRef final {
	void* context{};
	void (*instruction_validated)(void*, std::size_t) noexcept {};

	constexpr void observe(std::size_t instruction) const noexcept {
		if (instruction_validated != nullptr) {
			instruction_validated(context, instruction);
		}
	}
};

enum class NativeRepresentation : std::uint8_t {
	dense,
	diagonal,
};

struct PayloadIdentity final {
	std::uintptr_t value{};
	auto operator<=>(PayloadIdentity const&) const = default;
};

struct NativeRequest final {
	NativeRepresentation representation{};
	PayloadIdentity identity{};
	auto operator==(NativeRequest const&) const -> bool = default;
};

using NumericEnvironmentFingerprint = circuit::NumericEnvironmentFingerprint;

class ValidatedLoweredProgram final {
 public:
	ValidatedLoweredProgram(ValidatedLoweredProgram const&) = delete;
	ValidatedLoweredProgram(ValidatedLoweredProgram&& other) noexcept
			: program_{std::exchange(other.program_, nullptr)},
				generation_{std::exchange(other.generation_, 0U)} {}
	auto operator=(ValidatedLoweredProgram const&)
			-> ValidatedLoweredProgram& = delete;
	auto operator=(ValidatedLoweredProgram&&)
			-> ValidatedLoweredProgram& = delete;
	~ValidatedLoweredProgram() noexcept {
		if (program_ != nullptr) {
			program_->release_validation_lease(generation_);
		}
	}
	[[nodiscard]] auto program() const noexcept -> LoweredProgram const& {
		assert(authorizes());
		return *program_;
	}
	[[nodiscard]] auto instruction(std::size_t) const noexcept -> InstructionView;

 private:
	explicit ValidatedLoweredProgram(LoweredProgram const& program) noexcept
			: program_{std::addressof(program)},
				generation_{program.acquire_validation_lease()} {}
	[[nodiscard]] auto authorizes() const noexcept -> bool {
		return program_ != nullptr &&
		       program_->authorizes_validation_lease(generation_);
	}
	LoweredProgram const* program_{};
	std::uint64_t generation_{};
	friend auto validate_lowered_program(LoweredProgram const&,
	                                     NumericEnvironmentFingerprint const&)
			-> std::expected<ValidatedLoweredProgram, ProgramIssue>;
	friend auto validate_lowered_program(LoweredProgram const&,
	                                     NumericEnvironmentFingerprint const&,
	                                     ValidationObserverRef)
			-> std::expected<ValidatedLoweredProgram, ProgramIssue>;
	friend struct testing::ValidationLeaseProbe;
};

namespace testing {

struct ValidationLeaseState final {
	std::size_t live_leases{};
	std::uint64_t generation{};
	friend auto operator==(ValidationLeaseState const&,
	                       ValidationLeaseState const&) -> bool = default;
};

struct ValidationLeaseProbe final {
	[[nodiscard]] static auto snapshot(LoweredProgram const& program) noexcept
			-> ValidationLeaseState {
		return ValidationLeaseState{
				.live_leases = program.validation_lease_active_ ? 1U : 0U,
				.generation = program.validation_generation_,
		};
	}
	[[nodiscard]] static auto authorizes(
			ValidatedLoweredProgram const& validated) noexcept -> bool {
		return validated.authorizes();
	}
};

[[nodiscard]] auto projector_issue_as_instruction(
		ScratchIssue const&,
		std::size_t instruction) noexcept -> InstructionIssue;

}  // namespace testing

[[nodiscard]] auto checked_instruction(LoweredProgram const&,
                                       std::size_t instruction_index) noexcept
		-> std::expected<InstructionView, InstructionIssue>;
[[nodiscard]] auto classify_native_request(PreparedPayloadHandle const&,
                                           std::size_t payload_index) noexcept
		-> std::expected<std::optional<NativeRequest>, PayloadIssue>;
[[nodiscard]] auto validate_lowered_program(
		LoweredProgram const&,
		NumericEnvironmentFingerprint const&)
		-> std::expected<ValidatedLoweredProgram, ProgramIssue>;
[[nodiscard]] auto validate_lowered_program(
		LoweredProgram const&,
		NumericEnvironmentFingerprint const&,
		ValidationObserverRef)
		-> std::expected<ValidatedLoweredProgram, ProgramIssue>;
auto validate_lowered_program(LoweredProgram&&,
                              NumericEnvironmentFingerprint const&) = delete;
auto validate_lowered_program(LoweredProgram const&&,
                              NumericEnvironmentFingerprint const&) = delete;

}  // namespace qsvt_tools::backend::quest::detail

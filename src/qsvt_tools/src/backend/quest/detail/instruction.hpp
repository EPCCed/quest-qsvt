#pragma once

#include <circuit/payloads.hpp>
#include <circuit/values.hpp>
#include <gates/traits.hpp>

#include <cassert>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace qsvt_tools::backend::quest::detail {

class ValidatedLoweredProgram;
namespace testing {
struct ValidationLeaseProbe;
}

struct Slice32 {
	std::uint32_t offset{};
	std::uint32_t count{};
	auto operator==(Slice32 const&) const -> bool = default;
};

using PreparedPayloadHandle = std::variant<circuit::UnitaryHandle,
                                           circuit::IsometryHandle,
                                           circuit::DiagonalHandle,
                                           circuit::PauliHandle,
                                           circuit::DenseProjectorHandle,
                                           circuit::ProjectorHandle>;

struct LoweredInstruction {
	std::uint16_t gate_ordinal{};
	Slice32 targets{};
	Slice32 controls{};
	Slice32 scalars{};
	Slice32 payloads{};
	gates::Orientation orientation{};
	auto operator==(LoweredInstruction const&) const -> bool = default;
};

struct LoweredProgram {
	LoweredProgram() = default;
	LoweredProgram(LoweredProgram const& other) {
		assert(!other.validation_lease_active_);
		instructions = other.instructions;
		targets = other.targets;
		controls = other.controls;
		scalars = other.scalars;
		payloads = other.payloads;
		required_qubits = other.required_qubits;
	}
	LoweredProgram(LoweredProgram&& other) noexcept {
		assert(!other.validation_lease_active_);
		instructions = std::move(other.instructions);
		targets = std::move(other.targets);
		controls = std::move(other.controls);
		scalars = std::move(other.scalars);
		payloads = std::move(other.payloads);
		required_qubits = other.required_qubits;
	}
	auto operator=(LoweredProgram const& other) -> LoweredProgram& {
		assert(!validation_lease_active_);
		assert(!other.validation_lease_active_);
		if (this == std::addressof(other)) {
			return *this;
		}
		instructions = other.instructions;
		targets = other.targets;
		controls = other.controls;
		scalars = other.scalars;
		payloads = other.payloads;
		required_qubits = other.required_qubits;
		return *this;
	}
	auto operator=(LoweredProgram&& other) noexcept -> LoweredProgram& {
		assert(!validation_lease_active_);
		assert(!other.validation_lease_active_);
		if (this == std::addressof(other)) {
			return *this;
		}
		instructions = std::move(other.instructions);
		targets = std::move(other.targets);
		controls = std::move(other.controls);
		scalars = std::move(other.scalars);
		payloads = std::move(other.payloads);
		required_qubits = other.required_qubits;
		return *this;
	}
	~LoweredProgram() noexcept { assert(!validation_lease_active_); }

	std::vector<LoweredInstruction> instructions;
	std::vector<circuit::Qubit> targets;
	std::vector<circuit::Control> controls;
	std::vector<double> scalars;
	std::vector<PreparedPayloadHandle> payloads;
	std::uint32_t required_qubits{};

 private:
	[[nodiscard]] auto acquire_validation_lease() const noexcept
			-> std::uint64_t {
		assert(!validation_lease_active_);
		validation_generation_ =
				validation_generation_ == std::numeric_limits<std::uint64_t>::max()
						? 1U
						: validation_generation_ + 1U;
		validation_lease_active_ = true;
		return validation_generation_;
	}
	void release_validation_lease(
			[[maybe_unused]] std::uint64_t generation) const noexcept {
		assert(validation_lease_active_);
		assert(validation_generation_ == generation);
		validation_lease_active_ = false;
	}
	[[nodiscard]] auto authorizes_validation_lease(
			std::uint64_t generation) const noexcept -> bool {
		return validation_lease_active_ && validation_generation_ == generation;
	}

	mutable std::uint64_t validation_generation_{};
	mutable bool validation_lease_active_{};
	friend class ValidatedLoweredProgram;
	friend auto validation_lease_active(LoweredProgram const&) noexcept -> bool;
	friend struct testing::ValidationLeaseProbe;
};

[[nodiscard]] inline auto validation_lease_active(
		LoweredProgram const& program) noexcept -> bool {
	return program.validation_lease_active_;
}

enum class OperandBank : std::uint8_t {
	targets,
	controls,
	scalars,
	payloads,
};

struct OperandBankOverflow {
	inline static constexpr std::string_view name = "operand_bank_overflow";
	OperandBank bank{};
	std::size_t current_size{};
	std::size_t append_count{};
	std::optional<std::size_t> logical_instruction{};
	std::string_view gate{};
};

}  // namespace qsvt_tools::backend::quest::detail

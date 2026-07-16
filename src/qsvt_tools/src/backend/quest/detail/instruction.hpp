#pragma once

#include <circuit/payloads.hpp>
#include <circuit/values.hpp>
#include <gates/traits.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <variant>
#include <vector>

namespace qsvt_tools::backend::quest::detail {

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
	std::vector<LoweredInstruction> instructions;
	std::vector<circuit::Qubit> targets;
	std::vector<circuit::Control> controls;
	std::vector<double> scalars;
	std::vector<PreparedPayloadHandle> payloads;
	std::uint32_t required_qubits{};
};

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

#pragma once

#include <circuit/ir_family.hpp>

#include <fmt/format.h>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace qsvt_tools::circuit {

enum class BuildErrorCode : std::uint8_t {
	unsupported_numeric_environment,
	duplicate_control,
	duplicate_target,
	empty_targets,
	nonfinite_parameter,
	invalid_axis,
	invalid_pauli_word,
	invalid_payload,
	invalid_matrix_dimension,
	nonunitary_matrix,
	invalid_isometry,
	invalid_projector,
	arithmetic_overflow,
};

struct BuildError {
	BuildErrorCode code;
	std::array<std::int64_t, 4> context{};
	std::uint8_t context_size{};
	auto operator==(BuildError const&) const -> bool = default;
};

enum class FreezeErrorCode : std::uint8_t {
	invalid_gate,
	qubit_out_of_register,
	duplicate_target,
	conflicting_control,
	control_target_overlap,
	negative_shift,
	qubit_overflow,
	node_id_overflow,
	segment_slot_overflow,
	pool_offset_overflow,
	byte_count_overflow,
};

struct ExpressionPath {
	std::vector<std::uint32_t> elements;
	auto operator==(ExpressionPath const&) const -> bool = default;
};

struct FreezeError {
	FreezeErrorCode code;
	ExpressionPath path;
	std::string_view gate{};
	std::array<std::int64_t, 4> context{};
	std::uint8_t context_size{};
	std::optional<BuildError> cause;
	auto operator==(FreezeError const&) const -> bool = default;
};

[[nodiscard]] auto format_as(BuildError const&) -> std::string;
[[nodiscard]] auto format_as(FreezeError const&) -> std::string;

}  // namespace qsvt_tools::circuit

template <>
struct fmt::formatter<qsvt_tools::circuit::BuildError> {
	constexpr auto parse(fmt::format_parse_context& context) {
		return context.begin();
	}

	template <typename FormatContext>
	auto format(qsvt_tools::circuit::BuildError const& error,
	            FormatContext& context) const {
		return fmt::format_to(context.out(), "{}",
		                      qsvt_tools::circuit::format_as(error));
	}
};

template <>
struct fmt::formatter<qsvt_tools::circuit::FreezeError> {
	constexpr auto parse(fmt::format_parse_context& context) {
		return context.begin();
	}

	template <typename FormatContext>
	auto format(qsvt_tools::circuit::FreezeError const& error,
	            FormatContext& context) const {
		return fmt::format_to(context.out(), "{}",
		                      qsvt_tools::circuit::format_as(error));
	}
};

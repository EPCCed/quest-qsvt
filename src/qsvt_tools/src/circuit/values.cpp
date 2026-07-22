#include <circuit/values.hpp>

#include <fmt/format.h>
#include <fmt/ranges.h>
#include <algorithm>
#include <cstddef>
#include <ranges>
#include <span>
#include <string_view>
#include <utility>

namespace qsvt_tools::circuit {
namespace {

constexpr auto name(BuildErrorCode code) noexcept -> std::string_view {
	switch (code) {
		case BuildErrorCode::unsupported_numeric_environment:
			return "unsupported_numeric_environment";
		case BuildErrorCode::duplicate_control:
			return "duplicate_control";
		case BuildErrorCode::duplicate_target:
			return "duplicate_target";
		case BuildErrorCode::empty_targets:
			return "empty_targets";
		case BuildErrorCode::nonfinite_parameter:
			return "nonfinite_parameter";
		case BuildErrorCode::invalid_axis:
			return "invalid_axis";
		case BuildErrorCode::invalid_pauli_word:
			return "invalid_pauli_word";
		case BuildErrorCode::invalid_payload:
			return "invalid_payload";
		case BuildErrorCode::invalid_matrix_dimension:
			return "invalid_matrix_dimension";
		case BuildErrorCode::nonunitary_matrix:
			return "nonunitary_matrix";
		case BuildErrorCode::invalid_isometry:
			return "invalid_isometry";
		case BuildErrorCode::invalid_projector:
			return "invalid_projector";
		case BuildErrorCode::arithmetic_overflow:
			return "arithmetic_overflow";
	}
	return "unknown";
}

constexpr auto name(FreezeErrorCode code) noexcept -> std::string_view {
	switch (code) {
		case FreezeErrorCode::invalid_gate:
			return "invalid_gate";
		case FreezeErrorCode::qubit_out_of_register:
			return "qubit_out_of_register";
		case FreezeErrorCode::duplicate_target:
			return "duplicate_target";
		case FreezeErrorCode::conflicting_control:
			return "conflicting_control";
		case FreezeErrorCode::control_target_overlap:
			return "control_target_overlap";
		case FreezeErrorCode::negative_shift:
			return "negative_shift";
		case FreezeErrorCode::qubit_overflow:
			return "qubit_overflow";
		case FreezeErrorCode::node_id_overflow:
			return "node_id_overflow";
		case FreezeErrorCode::segment_slot_overflow:
			return "segment_slot_overflow";
		case FreezeErrorCode::pool_offset_overflow:
			return "pool_offset_overflow";
		case FreezeErrorCode::byte_count_overflow:
			return "byte_count_overflow";
	}
	return "unknown";
}

auto active_context(std::array<std::int64_t, 4> const& values,
                    std::uint8_t size) noexcept
		-> std::span<std::int64_t const> {
	auto const active_size =
			std::min<std::size_t>(static_cast<std::size_t>(size), values.size());
	return {values.data(), active_size};
}

}  // namespace

Controls::Controls(std::vector<Control> values) : values_(std::move(values)) {}

auto Controls::make(std::span<Control const> controls)
		-> std::expected<Controls, BuildError> {
	auto values = std::vector<Control>{controls.begin(), controls.end()};
	std::ranges::stable_sort(
			values, {}, [](Control const& control) { return control.qubit.value; });

	auto const duplicate = std::ranges::adjacent_find(
			values, std::ranges::equal_to{}, &Control::qubit);
	if (duplicate != values.end()) {
		return std::unexpected(BuildError{
				.code = BuildErrorCode::duplicate_control,
				.context = {static_cast<std::int64_t>(duplicate->qubit.value)},
				.context_size = std::uint8_t{1},
		});
	}

	return Controls{std::move(values)};
}

auto Controls::values() const noexcept -> std::span<Control const> {
	return values_;
}

auto Controls::empty() const noexcept -> bool {
	return values_.empty();
}

auto Controls::size() const noexcept -> std::size_t {
	return values_.size();
}

auto format_as(BuildError const& error) -> std::string {
	return fmt::format(
			"BuildError{{code={}, context=[{}]}}", name(error.code),
			fmt::join(active_context(error.context, error.context_size), ", "));
}

auto format_as(FreezeError const& error) -> std::string {
	if (error.cause) {
		return fmt::format(
				"FreezeError{{code={}, path=[{}], gate={:?}, context=[{}], cause={}}}",
				name(error.code), fmt::join(error.path.elements, ", "), error.gate,
				fmt::join(active_context(error.context, error.context_size), ", "),
				*error.cause);
	}
	return fmt::format(
			"FreezeError{{code={}, path=[{}], gate={:?}, context=[{}]}}",
			name(error.code), fmt::join(error.path.elements, ", "), error.gate,
			fmt::join(active_context(error.context, error.context_size), ", "));
}

}  // namespace qsvt_tools::circuit

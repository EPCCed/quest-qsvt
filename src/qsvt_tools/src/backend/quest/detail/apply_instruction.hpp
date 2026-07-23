#pragma once

#include "application_traits.hpp"

#include <array>
#include <cstddef>
#include <expected>
#include <span>

namespace qsvt_tools::backend::quest::detail {

using PrepareInstructionFunction = auto (*)(InstructionView const&,
	                                           PreparationContext&,
	                                           PreparedInstruction&)
		-> std::expected<void, InstructionIssue>;
using ApplyInstructionFunction = auto (*)(ApplicationContext&,
	                                         PreparedInstruction const&)
		-> std::expected<void, ApplicationFailure>;

template <class... Gate>
[[nodiscard]] consteval auto make_preparation_dispatch(
		boost::mp11::mp_list<Gate...>) {
	return std::array<PrepareInstructionFunction, sizeof...(Gate)>{
			&application_traits<Gate>::prepare...};
}

template <class... Gate>
[[nodiscard]] consteval auto make_application_dispatch(
		boost::mp11::mp_list<Gate...>) {
	return std::array<ApplyInstructionFunction, sizeof...(Gate)>{
			&application_traits<Gate>::apply...};
}

template <class... Gate>
[[nodiscard]] consteval auto make_structural_workspace_dispatch(
		boost::mp11::mp_list<Gate...>) {
	return std::array<bool, sizeof...(Gate)>{
			uses_structural_control_workspace<Gate>...};
}

inline constexpr auto preparation_dispatch =
		make_preparation_dispatch(gates::gate_registry{});
inline constexpr auto application_dispatch =
		make_application_dispatch(gates::gate_registry{});
inline constexpr auto structural_workspace_dispatch =
		make_structural_workspace_dispatch(gates::gate_registry{});

static_assert(preparation_dispatch.size() ==
	          boost::mp11::mp_size<gates::gate_registry>::value);
static_assert(application_dispatch.size() ==
	          boost::mp11::mp_size<gates::gate_registry>::value);
static_assert(structural_workspace_dispatch.size() ==
	          boost::mp11::mp_size<gates::gate_registry>::value);

[[nodiscard]] inline auto apply_prepared_program(
		std::span<PreparedInstruction const> instructions,
		ApplicationContext& context)
		-> std::expected<std::size_t, ApplicationFailure> {
	auto applied = std::size_t{};
	for (auto const& instruction : instructions) {
		auto result = application_dispatch[instruction.gate_ordinal](context,
		                                                            instruction);
		if (!result) {
			return std::unexpected(result.error());
		}
		++applied;
	}
	return applied;
}

}  // namespace qsvt_tools::backend::quest::detail

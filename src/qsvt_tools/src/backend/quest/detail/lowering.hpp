#pragma once

#include "instruction.hpp"

#include <circuit/circuit.hpp>
#include <circuit/execution_walk.hpp>
#include <circuit/inspection.hpp>
#include <gates/registry.hpp>

#include <array>
#include <boost/mp11/algorithm.hpp>
#include <boost/mp11/list.hpp>
#include <boost/mp11/set.hpp>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <utility>
#include <variant>

namespace qsvt_tools::backend::quest::detail {

using TraversalLoweringError = circuit::detail::ExecutionFailure;
using LoweringError = std::variant<TraversalLoweringError, OperandBankOverflow>;

template <class Gate>
struct lowering_traits;

template <gates::UnitaryGate Gate>
struct lowering_traits<Gate> {
	static constexpr std::uint16_t gate_ordinal = static_cast<std::uint16_t>(
			boost::mp11::mp_find<gates::gate_registry, Gate>::value);
	template <class Sink>
	static auto lower(Sink& sink, circuit::detail::ExecutionEmission emission)
			-> decltype(sink.template append<Gate>(emission)) {
		return sink.template append<Gate>(emission);
	}
};

using lowering_gate_registry = gates::gate_registry;

struct LoweringTraitsProbe {
	template <gates::UnitaryGate Gate>
	auto append(circuit::detail::ExecutionEmission)
			-> std::expected<void, LoweringError>;
};

template <class Gate>
concept CompleteLoweringTraits = gates::UnitaryGate<Gate> && requires {
	{ lowering_traits<Gate>::gate_ordinal } -> std::convertible_to<std::uint16_t>;
	requires lowering_traits<Gate>::gate_ordinal ==
							 boost::mp11::mp_find<gates::gate_registry, Gate>::value;
	{
		lowering_traits<Gate>::lower(
				std::declval<LoweringTraitsProbe&>(),
				std::declval<circuit::detail::ExecutionEmission>())
	} -> std::same_as<std::expected<void, LoweringError>>;
};

template <class... Gate>
consteval auto complete_lowering_traits(boost::mp11::mp_list<Gate...>) -> bool {
	return (CompleteLoweringTraits<Gate> && ...);
}

inline constexpr bool lowering_covers_registry =
		std::same_as<lowering_gate_registry, gates::gate_registry> &&
		std::same_as<boost::mp11::mp_unique<lowering_gate_registry>,
                 lowering_gate_registry> &&
		complete_lowering_traits(lowering_gate_registry{});

static_assert(lowering_covers_registry);

struct LoweringLimits {
	std::array<std::size_t, 4> operand_limits{
			std::numeric_limits<std::uint32_t>::max(),
			std::numeric_limits<std::uint32_t>::max(),
			std::numeric_limits<std::uint32_t>::max(),
			std::numeric_limits<std::uint32_t>::max()};
	std::size_t instruction_limit{std::numeric_limits<std::size_t>::max()};
};

[[nodiscard]] auto lower_program_semantic(
		circuit::detail::FrozenGraph const& graph,
		LoweringLimits limits) -> std::expected<LoweredProgram, LoweringError>;

[[nodiscard]] auto lower_program(circuit::SemanticCircuitView const&)
		-> std::expected<LoweredProgram, LoweringError>;

template <circuit::CircuitCapabilities Caps>
[[nodiscard]] auto lower_program(circuit::Circuit<Caps> const& circuit)
		-> std::expected<LoweredProgram, LoweringError> {
	return lower_program(circuit::semantic_view(circuit));
}

}  // namespace qsvt_tools::backend::quest::detail

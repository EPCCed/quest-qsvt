#pragma once

#include "instruction.hpp"

#include <circuit/circuit.hpp>
#include <circuit/execution_walk_v1.hpp>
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

using TraversalLoweringError = circuit::detail::ExecutionFailureV1;
using LoweringError = std::variant<TraversalLoweringError, OperandBankOverflow>;

template <class Gate>
struct lowering_traits;

template <gates::UnitaryGate Gate>
struct lowering_traits<Gate> {
	inline static constexpr std::uint16_t gate_ordinal =
			static_cast<std::uint16_t>(
					boost::mp11::mp_find<gates::gate_registry, Gate>::value);
	template <class Sink>
	static auto lower(Sink& sink, circuit::detail::ExecutionEmissionV1 emission)
			-> decltype(sink.template append<Gate>(emission)) {
		return sink.template append<Gate>(emission);
	}
};

using lowering_gate_registry = gates::gate_registry;

struct LoweringTraitsProbe {
	template <gates::UnitaryGate Gate>
	auto append(circuit::detail::ExecutionEmissionV1)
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
				std::declval<circuit::detail::ExecutionEmissionV1>())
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

[[nodiscard]] auto lower_program_semantic_v1(
		circuit::detail::FrozenGraph const& graph,
		LoweringLimits limits) -> std::expected<LoweredProgram, LoweringError>;

[[nodiscard]] auto lower_program(circuit::SemanticCircuitViewV1 const&)
		-> std::expected<LoweredProgram, LoweringError>;

template <circuit::CircuitCapabilities Caps>
[[nodiscard]] auto lower_program(circuit::Circuit<Caps> const& circuit)
		-> std::expected<LoweredProgram, LoweringError> {
	return lower_program(circuit::semantic_view_v1(circuit));
}

namespace testing {

struct AtomicOperandAppendProbe {
	std::expected<void, OperandBankOverflow> result;
	std::array<std::size_t, 4> before{};
	std::array<std::size_t, 4> after{};
	std::size_t instructions_before{};
	std::size_t instructions_after{};
};

[[nodiscard]] auto retain_traversal_failure(
		TraversalLoweringError failure) noexcept -> LoweringError;
[[nodiscard]] auto probe_checked_slice(OperandBank bank,
                                       std::size_t current_size,
                                       std::size_t append_count,
                                       std::size_t limit,
                                       std::size_t instruction,
                                       std::string_view gate)
		-> std::expected<Slice32, OperandBankOverflow>;
[[nodiscard]] auto probe_atomic_operand_append(OperandBank failing_bank)
		-> AtomicOperandAppendProbe;

template <circuit::CircuitCapabilities Caps>
[[nodiscard]] auto lower_program_with_limits(
		circuit::Circuit<Caps> const& circuit,
		LoweringLimits limits) -> std::expected<LoweredProgram, LoweringError> {
	auto const view = circuit::semantic_view_v1(circuit);
	auto const& graph = circuit::detail::SemanticCircuitViewAccessV1::graph(view);
	auto lowered = lower_program_semantic_v1(graph, limits);
	if (lowered) {
		lowered->required_qubits = graph.shape().qubits;
	}
	return lowered;
}

}  // namespace testing

}  // namespace qsvt_tools::backend::quest::detail

#pragma once

#include <gates/registry.hpp>

#include <boost/mp11/algorithm.hpp>
#include <boost/mp11/list.hpp>
#include <concepts>
#include <cstddef>
#include <limits>
#include <optional>
#include <type_traits>

namespace qsvt_tools::backend::quest::detail {

template <class Gate>
inline constexpr auto uses_structural_control_workspace =
		std::same_as<Gate, gates::MultiQubitPhaseFlip> ||
		std::same_as<Gate, gates::MultiQubitPhaseShift>;

[[nodiscard]] constexpr auto structural_control_count(
		std::size_t target_count,
		std::size_t outer_controls,
		std::size_t limit =
				static_cast<std::size_t>(std::numeric_limits<int>::max())) noexcept
		-> std::optional<std::size_t> {
	if (target_count == 0U) {
		return std::nullopt;
	}
	auto const derived = target_count - 1U;
	if (derived > limit || outer_controls > limit - derived) {
		return std::nullopt;
	}
	return outer_controls + derived;
}

struct NoPayloadValidation final {
	[[nodiscard]] static constexpr auto accepts(std::size_t count) noexcept
			-> bool {
		return count == 0U;
	}
};

struct PauliPayloadValidation final {
	[[nodiscard]] static constexpr auto accepts(std::size_t count) noexcept
			-> bool {
		return count == 1U;
	}
};

struct DiagonalPayloadValidation final {
	[[nodiscard]] static constexpr auto accepts(std::size_t count) noexcept
			-> bool {
		return count == 1U;
	}
};

struct DensePayloadValidation final {
	[[nodiscard]] static constexpr auto accepts(std::size_t count) noexcept
			-> bool {
		return count == 1U;
	}
};

struct ProjectorPayloadValidation final {
	[[nodiscard]] static constexpr auto accepts(std::size_t count) noexcept
			-> bool {
		return count == 1U || count == 2U;
	}
};

using instruction_payload_validation_rules =
		boost::mp11::mp_list<NoPayloadValidation,
                         PauliPayloadValidation,
                         DiagonalPayloadValidation,
                         DensePayloadValidation,
                         ProjectorPayloadValidation>;

template <class Gate>
struct instruction_validation_traits;

template <class PayloadValidation>
struct InstructionValidationSemantics {
	using payload_validation = PayloadValidation;
	[[nodiscard]] static constexpr auto accepts_payload_count(
			std::size_t count) noexcept -> bool {
		return PayloadValidation::accepts(count);
	}
};

#define QSVT_QUEST_INSTRUCTION_VALIDATION_SPECS(X)     \
	X(gates::GQSVTRotation, NoPayloadValidation)         \
	X(gates::PauliX, NoPayloadValidation)                \
	X(gates::PauliY, NoPayloadValidation)                \
	X(gates::PauliZ, NoPayloadValidation)                \
	X(gates::Hadamard, NoPayloadValidation)              \
	X(gates::Phase, NoPayloadValidation)                 \
	X(gates::TGate, NoPayloadValidation)                 \
	X(gates::RotateX, NoPayloadValidation)               \
	X(gates::RotateY, NoPayloadValidation)               \
	X(gates::RotateZ, NoPayloadValidation)               \
	X(gates::AxisRotation, NoPayloadValidation)          \
	X(gates::Swap, NoPayloadValidation)                  \
	X(gates::SqrtSwap, NoPayloadValidation)              \
	X(gates::MultiQubitPhaseFlip, NoPayloadValidation)   \
	X(gates::MultiQubitPhaseShift, NoPayloadValidation)  \
	X(gates::PhaseGadget, NoPayloadValidation)           \
	X(gates::PauliString, PauliPayloadValidation)        \
	X(gates::PauliGadget, PauliPayloadValidation)        \
	X(gates::DiagonalUnitary, DiagonalPayloadValidation) \
	X(gates::DenseUnitary, DensePayloadValidation)       \
	X(gates::ProjectorPhase, ProjectorPayloadValidation) \
	X(gates::ProjectorReflection, ProjectorPayloadValidation)

#define QSVT_QUEST_DECLARE_INSTRUCTION_VALIDATION(Gate, PayloadValidation) \
	template <>                                                              \
	struct instruction_validation_traits<Gate>                               \
			: InstructionValidationSemantics<PayloadValidation> {};
QSVT_QUEST_INSTRUCTION_VALIDATION_SPECS(
		QSVT_QUEST_DECLARE_INSTRUCTION_VALIDATION)
#undef QSVT_QUEST_DECLARE_INSTRUCTION_VALIDATION

#define QSVT_QUEST_INSTRUCTION_VALIDATION_GATE(Gate, PayloadValidation) Gate,
using instruction_validation_registry = boost::mp11::mp_pop_back<
		boost::mp11::mp_list<QSVT_QUEST_INSTRUCTION_VALIDATION_SPECS(
				QSVT_QUEST_INSTRUCTION_VALIDATION_GATE) void>>;
#undef QSVT_QUEST_INSTRUCTION_VALIDATION_GATE
#undef QSVT_QUEST_INSTRUCTION_VALIDATION_SPECS

template <class Gate>
concept CompleteInstructionValidationTraits =
		gates::UnitaryGate<Gate> && requires(std::size_t count) {
			typename instruction_validation_traits<Gate>::payload_validation;
			requires boost::mp11::mp_contains<instruction_payload_validation_rules,
	                                      typename instruction_validation_traits<
																						Gate>::payload_validation>::value;
			{
				instruction_validation_traits<Gate>::accepts_payload_count(count)
			} -> std::same_as<bool>;
		};

template <class... Gate>
[[nodiscard]] consteval auto complete_instruction_validation_traits(
		boost::mp11::mp_list<Gate...>) -> bool {
	return (CompleteInstructionValidationTraits<Gate> && ...);
}

inline constexpr auto instruction_validation_covers_registry =
		std::same_as<instruction_validation_registry, gates::gate_registry> &&
		std::same_as<boost::mp11::mp_unique<instruction_validation_registry>,
                 instruction_validation_registry> &&
		complete_instruction_validation_traits(instruction_validation_registry{});

static_assert(instruction_validation_covers_registry);

}  // namespace qsvt_tools::backend::quest::detail

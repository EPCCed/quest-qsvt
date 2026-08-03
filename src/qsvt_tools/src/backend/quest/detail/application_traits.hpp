#pragma once

#include "instruction.hpp"
#include "native_api.hpp"
#include "native_cache.hpp"
#include "native_execution.hpp"
#include "numerical_proof.hpp"
#include "structured_scratch.hpp"
#include "unitary_certificate.hpp"
#include "validation.hpp"

#include <gates/registry.hpp>

#include <boost/mp11/algorithm.hpp>
#include <boost/mp11/list.hpp>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <type_traits>
#include <variant>

namespace qsvt_tools::backend::quest::detail {

enum class DenseMixProfile : std::uint8_t { none, one, two, dynamic };

struct OperandShape final {
	std::size_t minimum_targets{};
	std::optional<std::size_t> exact_targets{};
	std::size_t scalars{};
	std::size_t minimum_payloads{};
	std::size_t maximum_payloads{};
};

enum class NamedOperation : std::uint8_t {
	pauli_x,
	pauli_y,
	pauli_z,
	phase_s,
	swap,
	phase_gadget,
	pauli_string,
	pauli_gadget,
};

struct PreparedNamed final {
	NamedOperation operation{};
	double angle{};
	PauliStr pauli{};
};

struct PreparedInlineComp1 final {
	PreparedCompMatr1 value{};
	std::optional<UnitaryProof> proof;
};

struct PreparedInlineComp2 final {
	PreparedCompMatr2 value{};
	std::optional<UnitaryProof> proof;
};

struct PreparedInlineDiag1 final {
	PreparedDiagMatr1 value{};
	std::optional<UnitaryProof> proof;
};

struct PreparedCachedDense final {
	std::size_t binding_index{};
	ApplicationKey application{};
	std::optional<UnitaryProof> proof;
};

struct PreparedCachedDiagonal final {
	std::size_t binding_index{};
	ApplicationKey application{};
	std::optional<UnitaryProof> proof;
};

struct PreparedStructuralPhase final {
	PreparedDiagMatr1 value{};
	std::optional<UnitaryProof> proof;
};

struct PreparedCoordinateProjector final {
	DecodedCoordinateProjector decoded;
	ApplicationKey application{};
	std::size_t cover_index{};
	std::size_t predicted_native_calls{};
};

struct PreparedStructuredProjector final {
	DecodedStructuredProjector decoded;
	ApplicationKey application{};
	std::optional<UnitaryProof> proof;
};

using PreparedOperation = std::variant<PreparedNamed,
                                       PreparedInlineComp1,
                                       PreparedInlineComp2,
                                       PreparedInlineDiag1,
                                       PreparedCachedDense,
                                       PreparedCachedDiagonal,
                                       PreparedStructuralPhase,
                                       PreparedCoordinateProjector,
                                       PreparedStructuredProjector>;

struct PreparedInstruction final {
	std::uint16_t gate_ordinal{};
	std::size_t instruction_index{};
	Slice32 targets{};
	Slice32 controls{};
	gates::Orientation orientation{};
	DenseMixProfile dense_mix{DenseMixProfile::none};
	PreparedOperation operation{};
};

struct PreparationContext;
struct ApplicationContext;

enum class ApplicationFailureCode : std::uint8_t {
	native,
	scratch,
	certificate,
};

struct ApplicationFailure final {
	ApplicationFailureCode code{};
	std::size_t instruction_index{};
	std::variant<NativeError, ScratchIssue, CertificateIssue> cause;
};

template <class Gate>
[[nodiscard]] auto prepare_application(InstructionView const&,
                                       PreparationContext&,
                                       PreparedInstruction&)
		-> std::expected<void, InstructionIssue>;

template <class Gate>
[[nodiscard]] auto apply_application(ApplicationContext&,
                                     PreparedInstruction const&)
		-> std::expected<void, ApplicationFailure>;

template <class Gate>
struct application_traits;  // deliberately incomplete

template <gates::UnitaryGate Gate>
struct registered_application_traits {
	using gate_traits = gates::gate_traits<Gate>;
	using arity = typename gate_traits::arity;

	inline static constexpr OperandShape shape = [] {
		auto result = OperandShape{
				.scalars = gate_traits::scalar_names.size(),
		};
		if constexpr (requires { arity::value; }) {
			result.minimum_targets = arity::value;
			result.exact_targets = arity::value;
		} else {
			result.minimum_targets = arity::minimum;
		}
		using PayloadRule =
				typename instruction_validation_traits<Gate>::payload_validation;
		if constexpr (std::same_as<PayloadRule, NoPayloadValidation>) {
			result.minimum_payloads = 0U;
			result.maximum_payloads = 0U;
		} else if constexpr (std::same_as<PayloadRule,
		                                  ProjectorPayloadValidation>) {
			result.minimum_payloads = 1U;
			result.maximum_payloads = 2U;
		} else {
			result.minimum_payloads = 1U;
			result.maximum_payloads = 1U;
		}
		return result;
	}();

	[[nodiscard]] static auto prepare(InstructionView const& view,
	                                  PreparationContext& context,
	                                  PreparedInstruction& prepared)
			-> std::expected<void, InstructionIssue> {
		return prepare_application<Gate>(view, context, prepared);
	}

	[[nodiscard]] static auto apply(ApplicationContext& context,
	                                PreparedInstruction const& prepared)
			-> std::expected<void, ApplicationFailure> {
		return apply_application<Gate>(context, prepared);
	}
};

template <>
struct application_traits<gates::GQSVTRotation>
		: registered_application_traits<gates::GQSVTRotation> {};
template <>
struct application_traits<gates::PauliX>
		: registered_application_traits<gates::PauliX> {};
template <>
struct application_traits<gates::PauliY>
		: registered_application_traits<gates::PauliY> {};
template <>
struct application_traits<gates::PauliZ>
		: registered_application_traits<gates::PauliZ> {};
template <>
struct application_traits<gates::Hadamard>
		: registered_application_traits<gates::Hadamard> {};
template <>
struct application_traits<gates::Phase>
		: registered_application_traits<gates::Phase> {};
template <>
struct application_traits<gates::TGate>
		: registered_application_traits<gates::TGate> {};
template <>
struct application_traits<gates::RotateX>
		: registered_application_traits<gates::RotateX> {};
template <>
struct application_traits<gates::RotateY>
		: registered_application_traits<gates::RotateY> {};
template <>
struct application_traits<gates::RotateZ>
		: registered_application_traits<gates::RotateZ> {};
template <>
struct application_traits<gates::AxisRotation>
		: registered_application_traits<gates::AxisRotation> {};
template <>
struct application_traits<gates::Swap>
		: registered_application_traits<gates::Swap> {};
template <>
struct application_traits<gates::SqrtSwap>
		: registered_application_traits<gates::SqrtSwap> {};
template <>
struct application_traits<gates::MultiQubitPhaseFlip>
		: registered_application_traits<gates::MultiQubitPhaseFlip> {};
template <>
struct application_traits<gates::MultiQubitPhaseShift>
		: registered_application_traits<gates::MultiQubitPhaseShift> {};
template <>
struct application_traits<gates::PhaseGadget>
		: registered_application_traits<gates::PhaseGadget> {};
template <>
struct application_traits<gates::PauliString>
		: registered_application_traits<gates::PauliString> {};
template <>
struct application_traits<gates::PauliGadget>
		: registered_application_traits<gates::PauliGadget> {};
template <>
struct application_traits<gates::DiagonalUnitary>
		: registered_application_traits<gates::DiagonalUnitary> {};
template <>
struct application_traits<gates::DenseUnitary>
		: registered_application_traits<gates::DenseUnitary> {};
template <>
struct application_traits<gates::ProjectorPhase>
		: registered_application_traits<gates::ProjectorPhase> {};
template <>
struct application_traits<gates::ProjectorReflection>
		: registered_application_traits<gates::ProjectorReflection> {};

template <class Gate>
concept CompleteApplicationTraits =
		gates::UnitaryGate<Gate> &&
		requires(InstructionView const& view,
             PreparationContext& preparation,
             ApplicationContext& application,
             PreparedInstruction& mutable_prepared,
             PreparedInstruction const& immutable_prepared) {
			{ application_traits<Gate>::shape } -> std::convertible_to<OperandShape>;
			{
				application_traits<Gate>::prepare(view, preparation, mutable_prepared)
			} -> std::same_as<std::expected<void, InstructionIssue>>;
			{
				application_traits<Gate>::apply(application, immutable_prepared)
			} -> std::same_as<std::expected<void, ApplicationFailure>>;
		};

template <class... Gate>
[[nodiscard]] consteval auto complete_application_traits(
		boost::mp11::mp_list<Gate...>) -> bool {
	return (CompleteApplicationTraits<Gate> && ...);
}

static_assert(complete_application_traits(gates::gate_registry{}));
static_assert(std::same_as<boost::mp11::mp_unique<gates::gate_registry>,
                           gates::gate_registry>);

}  // namespace qsvt_tools::backend::quest::detail

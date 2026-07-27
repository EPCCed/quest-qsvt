#pragma once

#include <circuit/ir_family.hpp>
#include <circuit/capabilities.hpp>
#include <circuit/errors.hpp>
#include <gates/gates.hpp>

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

namespace qsvt_tools::gates {

enum class Orientation : std::uint8_t { forward, adjoint };

template <std::size_t N>
struct fixed_arity : std::integral_constant<std::size_t, N> {};

template <std::size_t Minimum = 1>
struct dynamic_arity {
	static constexpr std::size_t minimum = Minimum;
};

struct self_adjoint_rule {};
struct oriented_adjoint_rule {};

using validation_result = std::expected<void, circuit::BuildError>;

template <class>
struct gate_traits;

namespace detail {

#define QSVT_DECLARE_GATE_VALIDATION(Type) \
	auto validate_gate(Type const&) -> validation_result

QSVT_DECLARE_GATE_VALIDATION(GQSVTRotation);
QSVT_DECLARE_GATE_VALIDATION(PauliX);
QSVT_DECLARE_GATE_VALIDATION(PauliY);
QSVT_DECLARE_GATE_VALIDATION(PauliZ);
QSVT_DECLARE_GATE_VALIDATION(Hadamard);
QSVT_DECLARE_GATE_VALIDATION(Phase);
QSVT_DECLARE_GATE_VALIDATION(TGate);
QSVT_DECLARE_GATE_VALIDATION(RotateX);
QSVT_DECLARE_GATE_VALIDATION(RotateY);
QSVT_DECLARE_GATE_VALIDATION(RotateZ);
QSVT_DECLARE_GATE_VALIDATION(AxisRotation);
QSVT_DECLARE_GATE_VALIDATION(Swap);
QSVT_DECLARE_GATE_VALIDATION(SqrtSwap);
QSVT_DECLARE_GATE_VALIDATION(MultiQubitPhaseFlip);
QSVT_DECLARE_GATE_VALIDATION(MultiQubitPhaseShift);
QSVT_DECLARE_GATE_VALIDATION(PhaseGadget);
QSVT_DECLARE_GATE_VALIDATION(PauliString);
QSVT_DECLARE_GATE_VALIDATION(PauliGadget);
QSVT_DECLARE_GATE_VALIDATION(DiagonalUnitary);
QSVT_DECLARE_GATE_VALIDATION(DenseUnitary);
QSVT_DECLARE_GATE_VALIDATION(ProjectorPhase);
QSVT_DECLARE_GATE_VALIDATION(ProjectorReflection);

#undef QSVT_DECLARE_GATE_VALIDATION

constexpr auto adjoint_orientation(self_adjoint_rule, Orientation) noexcept
		-> Orientation {
	return Orientation::forward;
}

constexpr auto adjoint_orientation(oriented_adjoint_rule,
                                   Orientation orientation) noexcept
		-> Orientation {
	return orientation == Orientation::forward ? Orientation::adjoint
	                                           : Orientation::forward;
}

template <class T>
struct is_approved_arity : std::false_type {};

template <std::size_t N>
struct is_approved_arity<fixed_arity<N>> : std::bool_constant<(N > 0U)> {};

template <std::size_t Minimum>
struct is_approved_arity<dynamic_arity<Minimum>>
		: std::bool_constant<(Minimum > 0U)> {};

template <class T>
struct double_array_size;

template <std::size_t N>
struct double_array_size<std::array<double, N>>
		: std::integral_constant<std::size_t, N> {};

template <class T>
concept double_array =
		requires { double_array_size<std::remove_cv_t<T>>::value; };

template <class T>
struct string_array_size;

template <std::size_t N>
struct string_array_size<std::array<std::string_view, N>>
		: std::integral_constant<std::size_t, N> {};

template <class T>
concept string_array =
		requires { string_array_size<std::remove_cv_t<T>>::value; };

struct payload_probe {
	template <class Handle>
		requires(
				std::same_as<std::remove_cvref_t<Handle>, circuit::UnitaryHandle> ||
				std::same_as<std::remove_cvref_t<Handle>, circuit::IsometryHandle> ||
				std::same_as<std::remove_cvref_t<Handle>, circuit::DiagonalHandle> ||
				std::same_as<std::remove_cvref_t<Handle>, circuit::PauliHandle> ||
				std::same_as<std::remove_cvref_t<Handle>,
	                   circuit::DenseProjectorHandle> ||
				std::same_as<std::remove_cvref_t<Handle>, circuit::ProjectorHandle>)
	constexpr void operator()(std::string_view, Handle const&) const noexcept {}
};

template <class G>
consteval auto scalar_names_unique() -> bool {
	auto const& names = gate_traits<G>::scalar_names;
	for (std::size_t first = 0; first < names.size(); ++first) {
		if (names[first].empty()) {
			return false;
		}
		for (std::size_t second = first + 1U; second < names.size(); ++second) {
			if (names[first] == names[second]) {
				return false;
			}
		}
	}
	return true;
}

template <class G>
consteval auto complete_metadata() -> bool {
	using traits = gate_traits<G>;
	using scalar_names_type = std::remove_cv_t<decltype(traits::scalar_names)>;
	using scalar_values_type = std::remove_cv_t<decltype(traits::scalar_values(
			std::declval<G const&>()))>;
	return is_approved_arity<typename traits::arity>::value &&
	       std::same_as<typename traits::capabilities,
	                    circuit::unitary_capabilities> &&
	       (std::same_as<typename traits::adjoint_rule, self_adjoint_rule> ||
	        std::same_as<typename traits::adjoint_rule, oriented_adjoint_rule>) &&
	       !traits::name.empty() && string_array<scalar_names_type> &&
	       double_array<scalar_values_type> &&
	       string_array_size<scalar_names_type>::value ==
	           double_array_size<scalar_values_type>::value &&
	       scalar_names_unique<G>();
}

template <class Visitor>
constexpr void visit_projector_payloads(
		circuit::ProjectorHandle const& projector,
		Visitor&& visitor) {
	visitor(std::string_view{"projector"}, projector);
	if (!projector) {
		return;
	}
	std::visit(
			[&visitor](auto const& value) {
				using value_type = std::remove_cvref_t<decltype(value)>;
				if constexpr (std::same_as<value_type, circuit::IsometryProjector>) {
					visitor(std::string_view{"isometry"}, value.isometry);
				} else if constexpr (std::same_as<value_type,
		                                      circuit::DenseProjector>) {
					visitor(std::string_view{"dense_projector"}, value.projector);
				}
			},
			*projector);
}

}  // namespace detail

#define QSVT_TRAIT_COMMON(Type, Arity, Rule, Name)                            \
	using arity = Arity;                                                        \
	using capabilities = circuit::unitary_capabilities;                         \
	using adjoint_rule = Rule;                                                  \
	inline static constexpr std::string_view name = Name;                       \
	static auto targets(Type const& gate) noexcept                              \
			-> std::span<circuit::Qubit const> {                                    \
		return gate.targets();                                                    \
	}                                                                           \
	static auto validate(Type const& gate) -> validation_result {               \
		return detail::validate_gate(gate);                                       \
	}                                                                           \
	static constexpr auto adjoint_orientation(Orientation orientation) noexcept \
			-> Orientation {                                                        \
		return detail::adjoint_orientation(adjoint_rule{}, orientation);          \
	}

#define QSVT_ZERO_PAYLOAD_VISIT(Type) \
	template <class Visitor>            \
	static constexpr void visit_payloads(Type const&, Visitor&&) {}

#define QSVT_NO_SCALAR_TRAIT(Type, Arity, Rule, Name)                          \
	template <>                                                                  \
	struct gate_traits<Type> {                                                   \
		QSVT_TRAIT_COMMON(Type, Arity, Rule, Name);                                \
		inline static constexpr std::array<std::string_view, 0> scalar_names{};    \
		static auto scalar_values(Type const&) noexcept -> std::array<double, 0> { \
			return {};                                                               \
		}                                                                          \
		QSVT_ZERO_PAYLOAD_VISIT(Type);                                             \
	}

#define QSVT_ANGLE_TRAIT(Type, Arity, Name)                      \
	template <>                                                    \
	struct gate_traits<Type> {                                     \
		QSVT_TRAIT_COMMON(Type, Arity, oriented_adjoint_rule, Name); \
		inline static constexpr std::array scalar_names{             \
				std::string_view{"angle"}};                              \
		static auto scalar_values(Type const& gate) noexcept         \
				-> std::array<double, 1> {                               \
			return {gate.angle().value};                               \
		}                                                            \
		QSVT_ZERO_PAYLOAD_VISIT(Type);                               \
	}

template <>
struct gate_traits<GQSVTRotation> {
	QSVT_TRAIT_COMMON(GQSVTRotation,
	                  fixed_arity<1>,
	                  oriented_adjoint_rule,
	                  "gqsvt_rotation");
	inline static constexpr std::array scalar_names{std::string_view{"theta"},
	                                                std::string_view{"phi"},
	                                                std::string_view{"lambda"}};
	static auto scalar_values(GQSVTRotation const& gate) noexcept
			-> std::array<double, 3> {
		return {gate.theta().value, gate.phi().value, gate.lambda().value};
	}
	QSVT_ZERO_PAYLOAD_VISIT(GQSVTRotation);
};

QSVT_NO_SCALAR_TRAIT(PauliX, fixed_arity<1>, self_adjoint_rule, "pauli_x");
QSVT_NO_SCALAR_TRAIT(PauliY, fixed_arity<1>, self_adjoint_rule, "pauli_y");
QSVT_NO_SCALAR_TRAIT(PauliZ, fixed_arity<1>, self_adjoint_rule, "pauli_z");
QSVT_NO_SCALAR_TRAIT(Hadamard, fixed_arity<1>, self_adjoint_rule, "hadamard");
QSVT_NO_SCALAR_TRAIT(Phase, fixed_arity<1>, oriented_adjoint_rule, "phase");
QSVT_NO_SCALAR_TRAIT(TGate, fixed_arity<1>, oriented_adjoint_rule, "t_gate");
QSVT_ANGLE_TRAIT(RotateX, fixed_arity<1>, "rotate_x");
QSVT_ANGLE_TRAIT(RotateY, fixed_arity<1>, "rotate_y");
QSVT_ANGLE_TRAIT(RotateZ, fixed_arity<1>, "rotate_z");

template <>
struct gate_traits<AxisRotation> {
	QSVT_TRAIT_COMMON(AxisRotation,
	                  fixed_arity<1>,
	                  oriented_adjoint_rule,
	                  "axis_rotation");
	inline static constexpr std::array scalar_names{
			std::string_view{"angle"}, std::string_view{"axis_x"},
			std::string_view{"axis_y"}, std::string_view{"axis_z"}};
	static auto scalar_values(AxisRotation const& gate) noexcept
			-> std::array<double, 4> {
		return {gate.angle().value, gate.axis().x(), gate.axis().y(),
		        gate.axis().z()};
	}
	QSVT_ZERO_PAYLOAD_VISIT(AxisRotation);
};

QSVT_NO_SCALAR_TRAIT(Swap, fixed_arity<2>, self_adjoint_rule, "swap");
QSVT_NO_SCALAR_TRAIT(SqrtSwap,
                     fixed_arity<2>,
                     oriented_adjoint_rule,
                     "sqrt_swap");
QSVT_NO_SCALAR_TRAIT(MultiQubitPhaseFlip,
                     dynamic_arity<1>,
                     self_adjoint_rule,
                     "multi_qubit_phase_flip");
QSVT_ANGLE_TRAIT(MultiQubitPhaseShift,
                 dynamic_arity<1>,
                 "multi_qubit_phase_shift");
QSVT_ANGLE_TRAIT(PhaseGadget, dynamic_arity<1>, "phase_gadget");

template <>
struct gate_traits<PauliString> {
	QSVT_TRAIT_COMMON(PauliString,
	                  dynamic_arity<1>,
	                  self_adjoint_rule,
	                  "pauli_string");
	inline static constexpr std::array<std::string_view, 0> scalar_names{};
	static auto scalar_values(PauliString const&) noexcept
			-> std::array<double, 0> {
		return {};
	}
	template <class Visitor>
	static constexpr void visit_payloads(PauliString const& gate,
	                                     Visitor&& visitor) {
		visitor(std::string_view{"pauli"}, gate.pauli());
	}
};

template <>
struct gate_traits<PauliGadget> {
	QSVT_TRAIT_COMMON(PauliGadget,
	                  dynamic_arity<1>,
	                  oriented_adjoint_rule,
	                  "pauli_gadget");
	inline static constexpr std::array scalar_names{std::string_view{"angle"}};
	static auto scalar_values(PauliGadget const& gate) noexcept
			-> std::array<double, 1> {
		return {gate.angle().value};
	}
	template <class Visitor>
	static constexpr void visit_payloads(PauliGadget const& gate,
	                                     Visitor&& visitor) {
		visitor(std::string_view{"pauli"}, gate.pauli());
	}
};

template <>
struct gate_traits<DiagonalUnitary> {
	QSVT_TRAIT_COMMON(DiagonalUnitary,
	                  dynamic_arity<1>,
	                  oriented_adjoint_rule,
	                  "diagonal_unitary");
	inline static constexpr std::array<std::string_view, 0> scalar_names{};
	static auto scalar_values(DiagonalUnitary const&) noexcept
			-> std::array<double, 0> {
		return {};
	}
	template <class Visitor>
	static constexpr void visit_payloads(DiagonalUnitary const& gate,
	                                     Visitor&& visitor) {
		visitor(std::string_view{"diagonal"}, gate.diagonal());
	}
};

template <>
struct gate_traits<DenseUnitary> {
	QSVT_TRAIT_COMMON(DenseUnitary,
	                  dynamic_arity<1>,
	                  oriented_adjoint_rule,
	                  "dense_unitary");
	inline static constexpr std::array<std::string_view, 0> scalar_names{};
	static auto scalar_values(DenseUnitary const&) noexcept
			-> std::array<double, 0> {
		return {};
	}
	template <class Visitor>
	static constexpr void visit_payloads(DenseUnitary const& gate,
	                                     Visitor&& visitor) {
		visitor(std::string_view{"unitary"}, gate.unitary());
	}
};

template <>
struct gate_traits<ProjectorPhase> {
	QSVT_TRAIT_COMMON(ProjectorPhase,
	                  dynamic_arity<1>,
	                  oriented_adjoint_rule,
	                  "projector_phase");
	inline static constexpr std::array scalar_names{std::string_view{"phase"}};
	static auto scalar_values(ProjectorPhase const& gate) noexcept
			-> std::array<double, 1> {
		return {gate.phase().value};
	}
	template <class Visitor>
	static constexpr void visit_payloads(ProjectorPhase const& gate,
	                                     Visitor&& visitor) {
		detail::visit_projector_payloads(gate.projector(),
		                                 std::forward<Visitor>(visitor));
	}
};

template <>
struct gate_traits<ProjectorReflection> {
	QSVT_TRAIT_COMMON(ProjectorReflection,
	                  dynamic_arity<1>,
	                  oriented_adjoint_rule,
	                  "projector_reflection");
	inline static constexpr std::array<std::string_view, 0> scalar_names{};
	static auto scalar_values(ProjectorReflection const&) noexcept
			-> std::array<double, 0> {
		return {};
	}
	template <class Visitor>
	static constexpr void visit_payloads(ProjectorReflection const& gate,
	                                     Visitor&& visitor) {
		detail::visit_projector_payloads(gate.projector(),
		                                 std::forward<Visitor>(visitor));
	}
};

#undef QSVT_ANGLE_TRAIT
#undef QSVT_NO_SCALAR_TRAIT
#undef QSVT_ZERO_PAYLOAD_VISIT
#undef QSVT_TRAIT_COMMON

template <class G>
concept CompleteGateTraits = requires(G const& gate) {
	typename gate_traits<G>::arity;
	typename gate_traits<G>::capabilities;
	typename gate_traits<G>::adjoint_rule;
	{ gate_traits<G>::name } -> std::convertible_to<std::string_view>;
	gate_traits<G>::scalar_names;
	{
		gate_traits<G>::targets(gate)
	} -> std::same_as<std::span<circuit::Qubit const>>;
	{ gate_traits<G>::validate(gate) } -> std::same_as<validation_result>;
	{
		gate_traits<G>::adjoint_orientation(Orientation::forward)
	} -> std::same_as<Orientation>;
	gate_traits<G>::scalar_values(gate);
	gate_traits<G>::visit_payloads(gate, detail::payload_probe{});
} && detail::complete_metadata<G>();

}  // namespace qsvt_tools::gates

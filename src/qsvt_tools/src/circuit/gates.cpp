#include <gates/traits.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <type_traits>
#include <variant>

namespace qsvt_tools::gates::detail {
namespace {

auto error(circuit::BuildErrorCode code) -> circuit::BuildError {
	return circuit::BuildError{.code = code};
}

auto error(circuit::BuildErrorCode code, std::int64_t first)
		-> circuit::BuildError {
	return circuit::BuildError{
			.code = code, .context = {first}, .context_size = std::uint8_t{1}};
}

auto error(circuit::BuildErrorCode code,
           std::int64_t first,
           std::int64_t second) -> circuit::BuildError {
	return circuit::BuildError{.code = code,
	                           .context = {first, second},
	                           .context_size = std::uint8_t{2}};
}

auto error(circuit::BuildErrorCode code,
           std::int64_t first,
           std::int64_t second,
           std::int64_t third) -> circuit::BuildError {
	return circuit::BuildError{.code = code,
	                           .context = {first, second, third},
	                           .context_size = std::uint8_t{3}};
}

auto context_value(std::size_t value) -> std::int64_t {
	constexpr auto maximum =
			static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max());
	return static_cast<std::int64_t>(std::min(value, maximum));
}

auto validate_targets(std::span<circuit::Qubit const> targets,
                      std::size_t minimum) -> validation_result {
	if (targets.size() < minimum) {
		return std::unexpected{error(circuit::BuildErrorCode::empty_targets)};
	}
	for (std::size_t duplicate = 1; duplicate < targets.size(); ++duplicate) {
		for (std::size_t first = 0; first < duplicate; ++first) {
			if (targets[first] == targets[duplicate]) {
				return std::unexpected{
						error(circuit::BuildErrorCode::duplicate_target,
				          static_cast<std::int64_t>(targets[duplicate].value),
				          context_value(first), context_value(duplicate))};
			}
		}
	}
	return {};
}

template <std::size_t N>
auto validate_scalars(std::array<double, N> const& scalars)
		-> validation_result {
	for (std::size_t ordinal = 0; ordinal < scalars.size(); ++ordinal) {
		if (!std::isfinite(scalars[ordinal])) {
			return std::unexpected{error(circuit::BuildErrorCode::nonfinite_parameter,
			                             context_value(ordinal))};
		}
	}
	return {};
}

template <class G>
auto validate_common(G const& gate) -> validation_result {
	using traits = gate_traits<G>;
	if (auto const targets =
	        validate_targets(traits::targets(gate), traits::arity::value);
	    !targets) {
		return targets;
	}
	return validate_scalars(traits::scalar_values(gate));
}

template <class G>
auto validate_dynamic_common(G const& gate) -> validation_result {
	using traits = gate_traits<G>;
	if (auto const targets =
	        validate_targets(traits::targets(gate), traits::arity::minimum);
	    !targets) {
		return targets;
	}
	return validate_scalars(traits::scalar_values(gate));
}

auto expected_dimension(std::size_t target_count)
		-> std::expected<std::size_t, circuit::BuildError> {
	if (target_count >= std::numeric_limits<std::size_t>::digits) {
		return std::unexpected{
				error(circuit::BuildErrorCode::arithmetic_overflow, 0)};
	}
	return std::size_t{1} << target_count;
}

auto validate_dimension(std::size_t target_count, std::size_t actual)
		-> validation_result {
	auto const expected = expected_dimension(target_count);
	if (!expected) {
		return std::unexpected{expected.error()};
	}
	if (expected.value() != actual) {
		return std::unexpected{
				error(circuit::BuildErrorCode::invalid_matrix_dimension,
		          context_value(expected.value()), context_value(actual))};
	}
	return {};
}

auto validate_coordinate(circuit::CoordinateProjector const& projector)
		-> validation_result {
	if (projector.dimension == 0U || !std::has_single_bit(projector.dimension)) {
		return std::unexpected{
				error(circuit::BuildErrorCode::invalid_matrix_dimension,
		          context_value(projector.dimension))};
	}
	for (std::size_t position = 0; position < projector.basis_indices.size();
	     ++position) {
		if (projector.basis_indices[position] >= projector.dimension) {
			return std::unexpected{error(circuit::BuildErrorCode::invalid_projector,
			                             3, context_value(position))};
		}
		for (std::size_t first = 0; first < position; ++first) {
			if (projector.basis_indices[first] == projector.basis_indices[position]) {
				return std::unexpected{error(circuit::BuildErrorCode::invalid_projector,
				                             4, context_value(position))};
			}
		}
	}
	return {};
}

auto projector_dimension(circuit::Projector const& projector)
		-> std::expected<std::size_t, circuit::BuildError> {
	return std::visit(
			[](auto const& value) -> std::expected<std::size_t, circuit::BuildError> {
				using value_type = std::remove_cvref_t<decltype(value)>;
				if constexpr (std::same_as<value_type, circuit::CoordinateProjector>) {
					return value.dimension;
				} else if constexpr (std::same_as<value_type,
		                                      circuit::IsometryProjector>) {
					if (!value.isometry) {
						return std::unexpected{
								error(circuit::BuildErrorCode::invalid_projector, 5)};
					}
					return static_cast<std::size_t>(value.isometry->value().rows());
				} else {
					if (!value.projector) {
						return std::unexpected{
								error(circuit::BuildErrorCode::invalid_projector, 5)};
					}
					return static_cast<std::size_t>(value.projector->value().rows());
				}
			},
			projector);
}

auto validate_projector_contents(circuit::Projector const& projector)
		-> validation_result {
	return std::visit(
			[](auto const& value) -> validation_result {
				using value_type = std::remove_cvref_t<decltype(value)>;
				if constexpr (std::same_as<value_type, circuit::CoordinateProjector>) {
					return validate_coordinate(value);
				}
				return {};
			},
			projector);
}

template <class G>
auto validate_projector_gate(G const& gate) -> validation_result {
	if (auto const common = validate_dynamic_common(gate); !common) {
		return common;
	}
	if (!gate.projector()) {
		return std::unexpected{error(circuit::BuildErrorCode::invalid_payload, 0)};
	}
	auto const actual = projector_dimension(*gate.projector());
	if (!actual) {
		return std::unexpected{actual.error()};
	}
	auto const expected = expected_dimension(gate.targets().size());
	if (!expected) {
		return std::unexpected{expected.error()};
	}
	if (expected.value() != actual.value()) {
		return std::unexpected{error(circuit::BuildErrorCode::invalid_projector, 6,
		                             context_value(expected.value()),
		                             context_value(actual.value()))};
	}
	return validate_projector_contents(*gate.projector());
}

}  // namespace

#define QSVT_VALIDATE_FIXED(Type)                             \
	auto validate_gate(Type const& gate) -> validation_result { \
		return validate_common(gate);                             \
	}

QSVT_VALIDATE_FIXED(GQSVTRotation)
QSVT_VALIDATE_FIXED(PauliX)
QSVT_VALIDATE_FIXED(PauliY)
QSVT_VALIDATE_FIXED(PauliZ)
QSVT_VALIDATE_FIXED(Hadamard)
QSVT_VALIDATE_FIXED(Phase)
QSVT_VALIDATE_FIXED(TGate)
QSVT_VALIDATE_FIXED(RotateX)
QSVT_VALIDATE_FIXED(RotateY)
QSVT_VALIDATE_FIXED(RotateZ)

auto validate_gate(AxisRotation const& gate) -> validation_result {
	if (auto const common = validate_common(gate); !common) {
		return common;
	}
	auto const norm = gate.axis().norm();
	auto const residual = std::abs(norm - 1.0);
	if (!std::isfinite(norm) || !std::isfinite(residual) ||
	    residual > 1e-10 * std::max(1.0, norm)) {
		return std::unexpected{error(circuit::BuildErrorCode::invalid_axis)};
	}
	return {};
}

QSVT_VALIDATE_FIXED(Swap)
QSVT_VALIDATE_FIXED(SqrtSwap)

#undef QSVT_VALIDATE_FIXED

#define QSVT_VALIDATE_DYNAMIC(Type)                           \
	auto validate_gate(Type const& gate) -> validation_result { \
		return validate_dynamic_common(gate);                     \
	}

QSVT_VALIDATE_DYNAMIC(MultiQubitPhaseFlip)
QSVT_VALIDATE_DYNAMIC(MultiQubitPhaseShift)
QSVT_VALIDATE_DYNAMIC(PhaseGadget)

#undef QSVT_VALIDATE_DYNAMIC

auto validate_gate(PauliString const& gate) -> validation_result {
	if (auto const common = validate_dynamic_common(gate); !common) {
		return common;
	}
	if (!gate.pauli()) {
		return std::unexpected{error(circuit::BuildErrorCode::invalid_payload, 0)};
	}
	if (gate.pauli()->value().size() != gate.targets().size()) {
		return std::unexpected{error(circuit::BuildErrorCode::invalid_pauli_word,
		                             context_value(gate.pauli()->value().size()),
		                             context_value(gate.targets().size()))};
	}
	return {};
}

auto validate_gate(PauliGadget const& gate) -> validation_result {
	if (auto const common = validate_dynamic_common(gate); !common) {
		return common;
	}
	if (!gate.pauli()) {
		return std::unexpected{error(circuit::BuildErrorCode::invalid_payload, 0)};
	}
	if (gate.pauli()->value().size() != gate.targets().size()) {
		return std::unexpected{error(circuit::BuildErrorCode::invalid_pauli_word,
		                             context_value(gate.pauli()->value().size()),
		                             context_value(gate.targets().size()))};
	}
	return {};
}

auto validate_gate(DiagonalUnitary const& gate) -> validation_result {
	if (auto const common = validate_dynamic_common(gate); !common) {
		return common;
	}
	if (!gate.diagonal()) {
		return std::unexpected{error(circuit::BuildErrorCode::invalid_payload, 0)};
	}
	return validate_dimension(
			gate.targets().size(),
			static_cast<std::size_t>(gate.diagonal()->value().size()));
}

auto validate_gate(DenseUnitary const& gate) -> validation_result {
	if (auto const common = validate_dynamic_common(gate); !common) {
		return common;
	}
	if (!gate.unitary()) {
		return std::unexpected{error(circuit::BuildErrorCode::invalid_payload, 0)};
	}
	return validate_dimension(
			gate.targets().size(),
			static_cast<std::size_t>(gate.unitary()->value().rows()));
}

auto validate_gate(ProjectorPhase const& gate) -> validation_result {
	return validate_projector_gate(gate);
}

auto validate_gate(ProjectorReflection const& gate) -> validation_result {
	return validate_projector_gate(gate);
}

}  // namespace qsvt_tools::gates::detail

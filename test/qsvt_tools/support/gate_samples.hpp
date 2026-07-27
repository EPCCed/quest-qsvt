#pragma once

#include "dense_circuit_reference.hpp"

#include <circuit/payloads.hpp>
#include <circuit/values.hpp>
#include <gates/gates.hpp>
#include <gates/registry.hpp>

#include <complex>
#include <cstddef>
#include <Eigen/Core>
#include <string_view>
#include <utility>
#include <vector>

namespace qsvt_tools::test {

template <gates::UnitaryGate Gate>
struct GateSample final {
	std::string_view label;
	Gate gate;
	Eigen::MatrixXcd local_matrix;
	std::vector<int> targets;
	std::string_view recorded_name;
	std::vector<double> recorded_scalars;
	std::size_t recorded_payload_keys{};
};

// Intentionally incomplete: adding a registry gate without an explicit sample
// is a compile-time failure in the registry-driven differential test.
template <gates::UnitaryGate Gate>
struct gate_samples;

template <>
struct gate_samples<gates::GQSVTRotation> final {
	static auto make() -> std::vector<GateSample<gates::GQSVTRotation>> {
		using namespace dense_reference;
		return {
				{"default",
		     gates::GQSVTRotation{circuit::Qubit{0U}, circuit::Radians{theta},
		                          circuit::Radians{phi}, circuit::Radians{lambda}},
		     gqsvt_rotation(theta, phi, lambda),
		     {0},
		     "gqsvt_rotation",
		     {theta, phi, lambda},
		     0U}};
	}
};

#define QSVT_SINGLE_GATE_SAMPLE(Type, RecordedName, MatrixExpression) \
	template <>                                                         \
	struct gate_samples<gates::Type> final {                            \
		static auto make() -> std::vector<GateSample<gates::Type>> {      \
			return {{"default",                                             \
			         gates::Type{circuit::Qubit{0U}},                       \
			         MatrixExpression,                                      \
			         {0},                                                   \
			         RecordedName,                                          \
			         {},                                                    \
			         0U}};                                                  \
		}                                                                 \
	}

QSVT_SINGLE_GATE_SAMPLE(PauliX, "pauli_x", dense_reference::pauli_matrix('X'));
QSVT_SINGLE_GATE_SAMPLE(PauliY, "pauli_y", dense_reference::pauli_matrix('Y'));
QSVT_SINGLE_GATE_SAMPLE(PauliZ, "pauli_z", dense_reference::pauli_matrix('Z'));
QSVT_SINGLE_GATE_SAMPLE(Hadamard,
                        "hadamard",
                        (Eigen::Matrix2cd{} << 1.0, 1.0, 1.0, -1.0).finished() /
                            std::sqrt(2.0));
QSVT_SINGLE_GATE_SAMPLE(
		Phase,
		"phase",
		(Eigen::Matrix2cd{} << 1.0, 0.0, 0.0, std::complex<double>{0.0, 1.0})
				.finished());
QSVT_SINGLE_GATE_SAMPLE(TGate,
                        "t_gate",
                        (Eigen::Matrix2cd{} << 1.0,
                         0.0,
                         0.0,
                         std::polar(1.0, std::numbers::pi / 4.0))
                            .finished());

#undef QSVT_SINGLE_GATE_SAMPLE

template <>
struct gate_samples<gates::RotateX> final {
	static auto make() -> std::vector<GateSample<gates::RotateX>> {
		using namespace dense_reference;
		return {{"default",
		         gates::RotateX{circuit::Qubit{0U}, circuit::Radians{rx_angle}},
		         axis_rotation(rx_angle, Eigen::Vector3d::UnitX()),
		         {0},
		         "rotate_x",
		         {rx_angle},
		         0U}};
	}
};

template <>
struct gate_samples<gates::RotateY> final {
	static auto make() -> std::vector<GateSample<gates::RotateY>> {
		using namespace dense_reference;
		return {{"default",
		         gates::RotateY{circuit::Qubit{0U}, circuit::Radians{ry_angle}},
		         axis_rotation(ry_angle, Eigen::Vector3d::UnitY()),
		         {0},
		         "rotate_y",
		         {ry_angle},
		         0U}};
	}
};

template <>
struct gate_samples<gates::RotateZ> final {
	static auto make() -> std::vector<GateSample<gates::RotateZ>> {
		using namespace dense_reference;
		return {{"default",
		         gates::RotateZ{circuit::Qubit{0U}, circuit::Radians{rz_angle}},
		         axis_rotation(rz_angle, Eigen::Vector3d::UnitZ()),
		         {0},
		         "rotate_z",
		         {rz_angle},
		         0U}};
	}
};

template <>
struct gate_samples<gates::AxisRotation> final {
	static auto make() -> std::vector<GateSample<gates::AxisRotation>> {
		using namespace dense_reference;
		auto const rotation_axis = axis();
		return {
				{"default",
		     gates::AxisRotation{circuit::Qubit{0U}, circuit::Radians{axis_angle},
		                         rotation_axis},
		     axis_rotation(axis_angle, rotation_axis),
		     {0},
		     "axis_rotation",
		     {axis_angle, rotation_axis.x(), rotation_axis.y(), rotation_axis.z()},
		     0U}};
	}
};

template <>
struct gate_samples<gates::Swap> final {
	static auto make() -> std::vector<GateSample<gates::Swap>> {
		return {{"ordered_targets",
		         gates::Swap{circuit::Qubit{1U}, circuit::Qubit{0U}},
		         dense_reference::swap_matrix(),
		         {1, 0},
		         "swap",
		         {},
		         0U}};
	}
};

template <>
struct gate_samples<gates::SqrtSwap> final {
	static auto make() -> std::vector<GateSample<gates::SqrtSwap>> {
		return {{"ordered_targets",
		         gates::SqrtSwap{circuit::Qubit{1U}, circuit::Qubit{0U}},
		         dense_reference::sqrt_swap_matrix(),
		         {1, 0},
		         "sqrt_swap",
		         {},
		         0U}};
	}
};

template <>
struct gate_samples<gates::MultiQubitPhaseFlip> final {
	static auto make() -> std::vector<GateSample<gates::MultiQubitPhaseFlip>> {
		return {
				{"ordered_targets",
		     gates::MultiQubitPhaseFlip{{circuit::Qubit{1U}, circuit::Qubit{0U}}},
		     dense_reference::all_ones_phase(2U, -1.0),
		     {1, 0},
		     "multi_qubit_phase_flip",
		     {},
		     0U}};
	}
};

template <>
struct gate_samples<gates::MultiQubitPhaseShift> final {
	static auto make() -> std::vector<GateSample<gates::MultiQubitPhaseShift>> {
		using namespace dense_reference;
		return {
				{"ordered_targets",
		     gates::MultiQubitPhaseShift{{circuit::Qubit{1U}, circuit::Qubit{0U}},
		                                 circuit::Radians{phase_shift}},
		     all_ones_phase(2U, std::polar(1.0, phase_shift)),
		     {1, 0},
		     "multi_qubit_phase_shift",
		     {phase_shift},
		     0U}};
	}
};

template <>
struct gate_samples<gates::PhaseGadget> final {
	static auto make() -> std::vector<GateSample<gates::PhaseGadget>> {
		using namespace dense_reference;
		return {{"ordered_targets",
		         gates::PhaseGadget{{circuit::Qubit{1U}, circuit::Qubit{0U}},
		                            circuit::Radians{phase_gadget}},
		         phase_gadget_matrix(2U, phase_gadget),
		         {1, 0},
		         "phase_gadget",
		         {phase_gadget},
		         0U}};
	}
};

template <>
struct gate_samples<gates::PauliString> final {
	static auto make() -> std::vector<GateSample<gates::PauliString>> {
		auto pauli = circuit::make_pauli_word("XZ").value();
		return {{"ordered_targets",
		         gates::PauliString{{circuit::Qubit{1U}, circuit::Qubit{0U}},
		                            std::move(pauli)},
		         dense_reference::pauli_word_matrix("XZ"),
		         {1, 0},
		         "pauli_string",
		         {},
		         1U}};
	}
};

template <>
struct gate_samples<gates::PauliGadget> final {
	static auto make() -> std::vector<GateSample<gates::PauliGadget>> {
		using namespace dense_reference;
		auto pauli = circuit::make_pauli_word("XZ").value();
		return {{"ordered_targets",
		         gates::PauliGadget{{circuit::Qubit{1U}, circuit::Qubit{0U}},
		                            std::move(pauli),
		                            circuit::Radians{pauli_gadget}},
		         pauli_gadget_matrix("XZ", pauli_gadget),
		         {1, 0},
		         "pauli_gadget",
		         {pauli_gadget},
		         1U}};
	}
};

template <>
struct gate_samples<gates::DiagonalUnitary> final {
	static auto make() -> std::vector<GateSample<gates::DiagonalUnitary>> {
		using namespace dense_reference;
		auto diagonal = diagonal_values();
		auto standard = circuit::make_diagonal(Eigen::VectorXcd{diagonal}).value();
		auto const global = std::polar(1.0, controlled_global_phase);
		auto global_values = Eigen::VectorXcd::Constant(2, global);
		auto global_payload = circuit::make_diagonal(global_values).value();
		return {{"ordered_targets",
		         gates::DiagonalUnitary{{circuit::Qubit{1U}, circuit::Qubit{0U}},
		                                std::move(standard)},
		         diagonal.asDiagonal().toDenseMatrix(),
		         {1, 0},
		         "diagonal_unitary",
		         {},
		         1U},
		        {"controlled_global_phase",
		         gates::DiagonalUnitary{{circuit::Qubit{0U}},
		                                std::move(global_payload)},
		         global_phase_matrix(),
		         {0},
		         "diagonal_unitary",
		         {},
		         1U}};
	}
};

template <>
struct gate_samples<gates::DenseUnitary> final {
	static auto make() -> std::vector<GateSample<gates::DenseUnitary>> {
		auto matrix = dense_reference::dense_unitary_matrix();
		auto payload = circuit::make_unitary(Eigen::MatrixXcd{matrix}).value();
		return {{"ordered_targets",
		         gates::DenseUnitary{{circuit::Qubit{1U}, circuit::Qubit{0U}},
		                             std::move(payload)},
		         matrix,
		         {1, 0},
		         "dense_unitary",
		         {},
		         1U}};
	}
};

namespace detail {

inline auto projector_samples()
		-> std::vector<std::pair<std::string_view, circuit::ProjectorHandle>> {
	auto coordinate =
			circuit::make_projector(
					circuit::CoordinateProjector{.dimension = 4U, .basis_indices = {1U}})
					.value();
	auto isometry_payload =
			circuit::make_isometry(dense_reference::isometry_value()).value();
	auto isometry =
			circuit::make_projector(
					circuit::IsometryProjector{.isometry = std::move(isometry_payload)})
					.value();
	auto dense_payload =
			circuit::make_dense_projector(dense_reference::dense_projector_matrix())
					.value();
	auto dense =
			circuit::make_projector(
					circuit::DenseProjector{.projector = std::move(dense_payload)})
					.value();
	return {{"coordinate", std::move(coordinate)},
	        {"isometry", std::move(isometry)},
	        {"dense", std::move(dense)}};
}

inline auto projector_matrix(std::string_view label) -> Eigen::Matrix4cd {
	if (label == "coordinate") {
		return dense_reference::coordinate_projector_matrix();
	}
	if (label == "isometry") {
		return dense_reference::isometry_projector_matrix();
	}
	return dense_reference::dense_projector_matrix();
}

inline auto projector_payload_keys(std::string_view label) -> std::size_t {
	return label == "coordinate" ? 1U : 2U;
}

}  // namespace detail

template <>
struct gate_samples<gates::ProjectorPhase> final {
	static auto make() -> std::vector<GateSample<gates::ProjectorPhase>> {
		auto result = std::vector<GateSample<gates::ProjectorPhase>>{};
		for (auto& [label, projector] : detail::projector_samples()) {
			auto const matrix = detail::projector_matrix(label);
			result.push_back({label,
			                  gates::ProjectorPhase{
														{circuit::Qubit{1U}, circuit::Qubit{0U}},
														std::move(projector),
														circuit::Radians{dense_reference::projector_phase}},
			                  dense_reference::projector_phase_matrix(
														matrix, dense_reference::projector_phase),
			                  {1, 0},
			                  "projector_phase",
			                  {dense_reference::projector_phase},
			                  detail::projector_payload_keys(label)});
		}
		return result;
	}
};

template <>
struct gate_samples<gates::ProjectorReflection> final {
	static auto make() -> std::vector<GateSample<gates::ProjectorReflection>> {
		auto result = std::vector<GateSample<gates::ProjectorReflection>>{};
		for (auto& [label, projector] : detail::projector_samples()) {
			auto const matrix = detail::projector_matrix(label);
			result.push_back(
					{label,
			     gates::ProjectorReflection{{circuit::Qubit{1U}, circuit::Qubit{0U}},
			                                std::move(projector)},
			     dense_reference::projector_reflection_matrix(matrix),
			     {1, 0},
			     "projector_reflection",
			     {},
			     detail::projector_payload_keys(label)});
		}
		return result;
	}
};

}  // namespace qsvt_tools::test

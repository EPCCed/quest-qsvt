#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc2y-extensions"
#endif

#include "circuit.hpp"
#include "gates.hpp"

#include <quest.h>
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <complex>
#include <cstddef>
#include <Eigen/Eigen>
#include <memory>
#include <numbers>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using complex_t = std::complex<double>;
using qsvt_tools::circuit::Circuit;
namespace gates = qsvt_tools::gates;

constexpr double kTolerance = 2e-12;

class ScopedQureg {
 public:
	explicit ScopedQureg(int qubits) : value_(createQureg(qubits)) {}
	~ScopedQureg() { destroyQureg(value_); }

	ScopedQureg(ScopedQureg const&) = delete;
	auto operator=(ScopedQureg const&) -> ScopedQureg& = delete;

	[[nodiscard]] auto value() -> Qureg& { return value_; }

 private:
	Qureg value_;
};

auto deterministic_state(int qubits) -> Eigen::VectorXcd {
	auto const dimension = static_cast<Eigen::Index>(std::size_t{1} << qubits);
	Eigen::VectorXcd state(dimension);
	for (Eigen::Index index = 0; index < dimension; ++index) {
		auto const real = static_cast<double>((index * 7 + 3) % 19) - 9.0;
		auto const imag = static_cast<double>((index * 11 + 5) % 23) - 11.0;
		state(index) = complex_t{real + 0.25, imag - 0.5};
	}
	return state.normalized();
}

void set_state(Qureg& qureg, Eigen::VectorXcd const& state) {
	if (state.size() != qureg.numAmps) {
		throw std::runtime_error("state dimension does not match QuEST register");
	}
	std::vector<qcomp> amplitudes(static_cast<std::size_t>(state.size()));
	for (Eigen::Index index = 0; index < state.size(); ++index) {
		amplitudes[static_cast<std::size_t>(index)] = state(index);
	}
	setQuregAmps(qureg, 0, amplitudes);
}

auto get_state(Qureg qureg) -> Eigen::VectorXcd {
	auto const amplitudes = getQuregAmps(qureg, 0, qureg.numAmps);
	Eigen::VectorXcd state(qureg.numAmps);
	for (Eigen::Index index = 0; index < state.size(); ++index) {
		state(index) = amplitudes[static_cast<std::size_t>(index)];
	}
	return state;
}

auto execute(Circuit const& circuit,
	           int required_qubits,
	           Eigen::VectorXcd const& input) -> Eigen::VectorXcd {
	ScopedQureg qureg(required_qubits);
	set_state(qureg.value(), input);
	circuit.apply(qureg.value());
	return get_state(qureg.value());
}

void require_complex_state(Eigen::VectorXcd const& actual,
	                         Eigen::VectorXcd const& expected) {
	REQUIRE(actual.size() == expected.size());
	for (Eigen::Index index = 0; index < actual.size(); ++index) {
		CAPTURE(index);
		CHECK_THAT(actual(index).real(),
		           Catch::Matchers::WithinAbs(expected(index).real(), kTolerance));
		CHECK_THAT(actual(index).imag(),
		           Catch::Matchers::WithinAbs(expected(index).imag(), kTolerance));
	}
}

auto controls_match(std::size_t basis,
	                  std::span<int const> controls,
	                  std::span<int const> states) -> bool {
	for (std::size_t index = 0; index < controls.size(); ++index) {
		auto const bit = (basis >> static_cast<unsigned>(controls[index])) & 1U;
		if (bit != static_cast<std::size_t>(states[index])) {
			return false;
		}
	}
	return true;
}

auto local_basis(std::size_t global_basis, std::span<int const> targets)
		-> std::size_t {
	std::size_t local = 0;
	for (std::size_t bit = 0; bit < targets.size(); ++bit) {
		local |= ((global_basis >> static_cast<unsigned>(targets[bit])) & 1U)
		         << bit;
	}
	return local;
}

auto replace_local_basis(std::size_t global_basis,
	                       std::span<int const> targets,
	                       std::size_t local) -> std::size_t {
	auto result = global_basis;
	for (std::size_t bit = 0; bit < targets.size(); ++bit) {
		auto const mask = std::size_t{1}
		                  << static_cast<unsigned>(targets[bit]);
		result &= ~mask;
		if (((local >> bit) & 1U) != 0U) {
			result |= mask;
		}
	}
	return result;
}

auto apply_dense_reference(Eigen::VectorXcd const& input,
	                         Eigen::MatrixXcd const& matrix,
	                         std::span<int const> targets,
	                         std::span<int const> controls = {},
	                         std::span<int const> states = {})
		-> Eigen::VectorXcd {
	if (controls.size() != states.size()) {
		throw std::runtime_error("control and state counts differ");
	}
	auto const local_dimension = std::size_t{1} << targets.size();
	if (matrix.rows() != static_cast<Eigen::Index>(local_dimension) ||
	    matrix.cols() != static_cast<Eigen::Index>(local_dimension)) {
		throw std::runtime_error("reference matrix dimension is invalid");
	}

	Eigen::VectorXcd output = Eigen::VectorXcd::Zero(input.size());
	for (std::size_t column = 0; column < static_cast<std::size_t>(input.size());
	     ++column) {
		if (!controls_match(column, controls, states)) {
			output(static_cast<Eigen::Index>(column)) +=
					input(static_cast<Eigen::Index>(column));
			continue;
		}
		auto const local_column = local_basis(column, targets);
		for (std::size_t local_row = 0; local_row < local_dimension; ++local_row) {
			auto const row = replace_local_basis(column, targets, local_row);
			output(static_cast<Eigen::Index>(row)) +=
					matrix(static_cast<Eigen::Index>(local_row),
					       static_cast<Eigen::Index>(local_column)) *
					input(static_cast<Eigen::Index>(column));
		}
	}
	return output;
}

auto pauli_matrix(char pauli) -> Eigen::Matrix2cd {
	switch (pauli) {
		case 'X':
			return (Eigen::Matrix2cd{} << 0.0, 1.0, 1.0, 0.0).finished();
		case 'Y':
			return (Eigen::Matrix2cd{} << 0.0, -complex_t{0.0, 1.0},
			        complex_t{0.0, 1.0}, 0.0)
					.finished();
		case 'Z':
			return (Eigen::Matrix2cd{} << 1.0, 0.0, 0.0, -1.0).finished();
		default:
			return Eigen::Matrix2cd::Identity();
	}
}

auto pauli_word_matrix(std::string const& word) -> Eigen::MatrixXcd {
	auto const dimension = std::size_t{1} << word.size();
	Eigen::MatrixXcd matrix = Eigen::MatrixXcd::Zero(
			static_cast<Eigen::Index>(dimension),
			static_cast<Eigen::Index>(dimension));
	for (std::size_t column = 0; column < dimension; ++column) {
		auto row = column;
		complex_t coefficient{1.0, 0.0};
		for (std::size_t bit = 0; bit < word.size(); ++bit) {
			auto const set = ((column >> bit) & 1U) != 0U;
			switch (word[bit]) {
				case 'X':
					row ^= std::size_t{1} << bit;
					break;
				case 'Y':
					row ^= std::size_t{1} << bit;
					coefficient *= set ? complex_t{0.0, -1.0}
					                   : complex_t{0.0, 1.0};
					break;
				case 'Z':
					coefficient *= set ? -1.0 : 1.0;
					break;
				default:
					break;
			}
		}
		matrix(static_cast<Eigen::Index>(row),
		       static_cast<Eigen::Index>(column)) = coefficient;
	}
	return matrix;
}

auto axis_rotation(double angle, Eigen::Vector3d axis) -> Eigen::Matrix2cd {
	axis.normalize();
	auto const c = std::cos(angle / 2.0);
	auto const s = std::sin(angle / 2.0);
	Eigen::Matrix2cd const generator =
			axis.x() * pauli_matrix('X') + axis.y() * pauli_matrix('Y') +
			axis.z() * pauli_matrix('Z');
	Eigen::Matrix2cd const rotation =
			c * Eigen::Matrix2cd::Identity() - complex_t{0.0, s} * generator;
	return rotation;
}

auto gqsvt_rotation(double theta, double phi, double lambda)
		-> Eigen::Matrix2cd {
	complex_t const imaginary{0.0, 1.0};
	return (Eigen::Matrix2cd{}
	        << std::exp(imaginary * (phi + lambda)) * std::cos(theta),
	        std::exp(imaginary * phi) * std::sin(theta),
	        std::exp(imaginary * lambda) * std::sin(theta), -std::cos(theta))
			.finished();
}

auto swap_matrix() -> Eigen::Matrix4cd {
	return (Eigen::Matrix4cd{} << 1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0,
	        0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0)
			.finished();
}

auto sqrt_swap_matrix() -> Eigen::Matrix4cd {
	complex_t const plus{0.5, 0.5};
	complex_t const minus{0.5, -0.5};
	return (Eigen::Matrix4cd{} << 1.0, 0.0, 0.0, 0.0, 0.0, plus, minus,
	        0.0, 0.0, minus, plus, 0.0, 0.0, 0.0, 0.0, 1.0)
			.finished();
}

auto all_ones_phase(std::size_t qubits, complex_t phase) -> Eigen::MatrixXcd {
	auto const dimension = static_cast<Eigen::Index>(std::size_t{1} << qubits);
	Eigen::MatrixXcd matrix = Eigen::MatrixXcd::Identity(dimension, dimension);
	matrix(dimension - 1, dimension - 1) = phase;
	return matrix;
}

auto phase_gadget_matrix(std::size_t qubits, double angle)
		-> Eigen::MatrixXcd {
	auto const z_word = pauli_word_matrix(std::string(qubits, 'Z'));
	auto const dimension = z_word.rows();
	return std::cos(angle / 2.0) *
	               Eigen::MatrixXcd::Identity(dimension, dimension) -
	       complex_t{0.0, std::sin(angle / 2.0)} * z_word;
}

auto pauli_gadget_matrix(std::string const& word, double angle)
		-> Eigen::MatrixXcd {
	auto const pauli = pauli_word_matrix(word);
	return std::cos(angle / 2.0) *
	               Eigen::MatrixXcd::Identity(pauli.rows(), pauli.cols()) -
	       complex_t{0.0, std::sin(angle / 2.0)} * pauli;
}

auto fourier_matrix() -> Eigen::Matrix4cd {
	Eigen::Matrix4cd matrix;
	for (Eigen::Index row = 0; row < 4; ++row) {
		for (Eigen::Index column = 0; column < 4; ++column) {
			auto const phase = std::numbers::pi * static_cast<double>(row) *
			                   static_cast<double>(column) / 2.0;
			matrix(row, column) =
					std::polar(0.5, phase);
		}
	}
	return matrix;
}

auto generic_marker() -> Eigen::Matrix2cd {
	return std::polar(1.0, 0.19) *
	       axis_rotation(0.47, Eigen::Vector3d{0.31, -0.52, 0.79});
}

struct GateSpec {
	std::string name;
	Circuit circuit;
	std::vector<int> targets;
	Eigen::MatrixXcd matrix;
	int required_qubits;
};

auto make_spec(std::string name,
	             gates::QuantumGate gate,
	             std::vector<int> targets,
	             Eigen::MatrixXcd matrix) -> GateSpec {
	auto circuit = Circuit::from_gate(std::move(gate));
	if (!circuit) {
		throw std::runtime_error("failed to build legacy gate fixture");
	}
	auto const highest = *std::ranges::max_element(targets);
	return {.name = std::move(name),
	        .circuit = std::move(*circuit),
	        .targets = std::move(targets),
	        .matrix = std::move(matrix),
	        .required_qubits = highest + 1};
}

auto gate_specs() -> std::vector<GateSpec> {
	std::vector<GateSpec> specs;
	specs.reserve(22);
	auto add = [&](std::string name, auto gate, std::vector<int> targets,
	               Eigen::MatrixXcd matrix) {
		specs.push_back(make_spec(std::move(name), gates::QuantumGate{std::move(gate)},
		                          std::move(targets), std::move(matrix)));
	};

	double constexpr theta = 0.37;
	double constexpr phi = -0.29;
	double constexpr lambda = 0.23;
	add("GQSVT rotation", gates::RGateOperation(0, theta, phi, lambda), {0},
	    gqsvt_rotation(theta, phi, lambda));
	add("Pauli X", gates::PauliXOperation(0), {0}, pauli_matrix('X'));
	add("Pauli Y", gates::PauliYOperation(0), {0}, pauli_matrix('Y'));
	add("Pauli Z", gates::PauliZOperation(0), {0}, pauli_matrix('Z'));
	add("Hadamard", gates::HadamardOperation(0), {0},
	    (Eigen::Matrix2cd{} << 1.0, 1.0, 1.0, -1.0).finished() /
	        std::sqrt(2.0));
	add("phase", gates::PhaseOperation(0), {0},
	    (Eigen::Matrix2cd{} << 1.0, 0.0, 0.0, complex_t{0.0, 1.0})
	        .finished());
	add("T", gates::TGateOperation(0), {0},
	    (Eigen::Matrix2cd{} << 1.0, 0.0, 0.0,
	     std::polar(1.0, std::numbers::pi / 4.0))
	        .finished());

	double constexpr rotation_angle = -0.43;
	add("rotate X", gates::RotateXOperation(0, rotation_angle), {0},
	    axis_rotation(rotation_angle, Eigen::Vector3d::UnitX()));
	add("rotate Y", gates::RotateYOperation(0, rotation_angle), {0},
	    axis_rotation(rotation_angle, Eigen::Vector3d::UnitY()));
	add("rotate Z", gates::RotateZOperation(0, rotation_angle), {0},
	    axis_rotation(rotation_angle, Eigen::Vector3d::UnitZ()));
	Eigen::Vector3d const axis =
			Eigen::Vector3d{0.4, -0.7, 0.2}.normalized();
	add("axis rotation", gates::RotateAroundAxisOperation(0, 0.51, axis), {0},
	    axis_rotation(0.51, axis));

	add("swap", gates::SwapOperation(0, 1), {0, 1}, swap_matrix());
	add("square-root swap", gates::SqrtSwapOperation(0, 1), {0, 1},
	    sqrt_swap_matrix());
	add("multi-qubit phase flip",
	    gates::MultiQubitPhaseFlipOperation({0, 1, 2}), {0, 1, 2},
	    all_ones_phase(3, -1.0));
	add("multi-qubit phase shift",
	    gates::MultiQubitPhaseShiftOperation({0, 1, 2}, 0.31), {0, 1, 2},
	    all_ones_phase(3, std::polar(1.0, 0.31)));
	add("phase gadget", gates::PhaseGadgetOperation({0, 1, 2}, -0.38),
	    {0, 1, 2}, phase_gadget_matrix(3, -0.38));
	add("Pauli string", gates::PauliStringOperation("YZX", {0, 1, 2}),
	    {0, 1, 2}, pauli_word_matrix("YZX"));
	add("Pauli gadget",
	    gates::PauliGadgetOperation("XYZ", {0, 1, 2}, 0.42), {0, 1, 2},
	    pauli_gadget_matrix("XYZ", 0.42));

	Eigen::VectorXcd diagonal(8);
	for (Eigen::Index index = 0; index < diagonal.size(); ++index) {
		diagonal(index) =
				std::polar(1.0, -0.41 + 0.17 * static_cast<double>(index));
	}
	add("diagonal unitary",
	    gates::DiagonalMatrixOperation({0, 1, 2}, diagonal), {0, 1, 2},
	    diagonal.asDiagonal().toDenseMatrix());

	auto const dense = fourier_matrix();
	add("dense unitary",
	    gates::StateControlledUnitaryOperation({}, {}, {0, 1}, dense),
	    {0, 1}, dense);

	Eigen::MatrixXcd isometry = Eigen::MatrixXcd::Zero(4, 2);
	isometry(0, 0) = 1.0 / std::sqrt(2.0);
	isometry(2, 0) = complex_t{0.0, 1.0} / std::sqrt(2.0);
	isometry(1, 1) = 1.0 / std::sqrt(2.0);
	isometry(3, 1) = complex_t{0.0, -1.0} / std::sqrt(2.0);
	auto projector_payload = std::make_shared<
			qsvt_tools::circuit::MatrixPayload const>(
			qsvt_tools::circuit::MatrixPayload{isometry});
	auto projector = std::make_shared<
			qsvt_tools::circuit::ProjectorDescriptor const>(
			qsvt_tools::circuit::ProjectorDescriptor{
					qsvt_tools::circuit::IsometryProjector{projector_payload}});
	auto const dense_projector = (isometry * isometry.adjoint()).eval();
	double constexpr projector_phase = -0.34;
	auto const positive = std::polar(1.0, projector_phase);
	auto const negative = std::conj(positive);
	auto const projector_phase_matrix =
			(negative * Eigen::Matrix4cd::Identity() +
			 (positive - negative) * dense_projector)
					.eval();
	add("projector phase",
	    gates::ProjectorPhaseOperation({0, 1}, projector, projector_phase),
	    {0, 1}, projector_phase_matrix);
	add("projector reflection",
	    gates::ProjectorReflectionOperation({0, 1}, projector), {0, 1},
	    (2.0 * dense_projector - Eigen::Matrix4cd::Identity()).eval());

	return specs;
}

}  // namespace

TEST_CASE("legacy contract preserves every uncontrolled unitary gate semantic",
	          "[legacy-contract][circuit]") {
	auto marker_circuit = Circuit::from_gate(gates::StateControlledUnitaryOperation(
			{}, {}, {0}, generic_marker()));
	REQUIRE(marker_circuit);

	for (auto const& spec : gate_specs()) {
		DYNAMIC_SECTION(spec.name) {
			CAPTURE(spec.required_qubits);
			auto const base_input = deterministic_state(spec.required_qubits);
			auto const base_expected = apply_dense_reference(
					base_input, spec.matrix, spec.targets);
			auto const base_actual =
					execute(spec.circuit, spec.required_qubits, base_input);
			require_complex_state(base_actual, base_expected);
			CHECK_THAT(base_actual.squaredNorm(),
			           Catch::Matchers::WithinAbs(1.0, kTolerance));

			auto ordered = Circuit::from_sequence(
					std::array{*marker_circuit, spec.circuit});
			REQUIRE(ordered);
			auto const after_marker = apply_dense_reference(
					base_input, generic_marker(), std::array{0});
			auto const ordered_expected = apply_dense_reference(
					after_marker, spec.matrix, spec.targets);
			auto const reversed = apply_dense_reference(
					base_expected, generic_marker(), std::array{0});
			REQUIRE((ordered_expected - reversed).norm() > 1e-5);
			require_complex_state(
					execute(*ordered, spec.required_qubits, base_input),
					ordered_expected);

			auto const adjoint_expected = apply_dense_reference(
					base_input, spec.matrix.adjoint(), spec.targets);
			require_complex_state(
					execute(spec.circuit.adjoint(), spec.required_qubits, base_input),
					adjoint_expected);

			auto const wrapped_qubits = spec.required_qubits + 2;
			auto const wrapped_input = deterministic_state(wrapped_qubits);
			auto shifted_targets = spec.targets;
			std::ranges::transform(shifted_targets, shifted_targets.begin(),
			                       [](int target) { return target + 2; });
			auto const shifted_expected = apply_dense_reference(
					wrapped_input, spec.matrix, shifted_targets);
			require_complex_state(
					execute(spec.circuit.shifted(2), wrapped_qubits, wrapped_input),
					shifted_expected);

			auto controlled = spec.circuit.shifted(2).controlled({0, 1}, {0, 1});
			REQUIRE(controlled);
			auto const controlled_expected = apply_dense_reference(
					wrapped_input, spec.matrix, shifted_targets, std::array{0, 1},
					std::array{0, 1});
			require_complex_state(
					execute(*controlled, wrapped_qubits, wrapped_input),
					controlled_expected);
		}
	}
}

#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc2y-extensions"
#endif

#include <backend/quest_executor.hpp>

#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <circuit/payloads.hpp>
#include <circuit/values.hpp>
#include <gates/gates.hpp>
#include <gates/registry.hpp>

#include <boost/mp11/algorithm.hpp>
#include <boost/mp11/list.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <initializer_list>
#include <limits>
#include <numbers>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace qsvt_tools::backend::quest {
namespace {

using circuit::Control;
using circuit::Controls;
using circuit::Qubit;
using circuit::Radians;
using circuit::RegisterShape;
using complex_t = std::complex<double>;

class ScopedQureg final {
 public:
	explicit ScopedQureg(int qubits, bool density = false)
			: value_{density ? createDensityQureg(qubits) : createQureg(qubits)} {}
	~ScopedQureg() { destroyQureg(value_); }
	ScopedQureg(ScopedQureg const&) = delete;
	auto operator=(ScopedQureg const&) -> ScopedQureg& = delete;

	[[nodiscard]] auto get() noexcept -> Qureg& { return value_; }

 private:
	Qureg value_;
};

auto controls(std::initializer_list<Control> values) -> Controls {
	auto result = Controls::make(std::vector<Control>{values});
	REQUIRE(result);
	return *result;
}

template <class Expression>
auto frozen(Expression&& expression, std::uint32_t qubits)
		-> circuit::UnitaryCircuit {
	auto result = circuit::freeze(std::forward<Expression>(expression),
	                              RegisterShape{qubits});
	REQUIRE(result);
	return *result;
}

void check_complex(qcomp actual, qcomp expected, double margin = 2e-11) {
	CHECK(actual.real() == Catch::Approx(expected.real()).margin(margin));
	CHECK(actual.imag() == Catch::Approx(expected.imag()).margin(margin));
}

void check_same_state(std::vector<qcomp> const& actual,
                      std::vector<qcomp> const& expected) {
	REQUIRE(actual.size() == expected.size());
	for (std::size_t index = 0; index < actual.size(); ++index) {
		check_complex(actual[index], expected[index]);
	}
}

void check_same_density(std::vector<std::vector<qcomp>> const& actual,
                        std::vector<std::vector<qcomp>> const& expected) {
	REQUIRE(actual.size() == expected.size());
	for (std::size_t row = 0; row < actual.size(); ++row) {
		REQUIRE(actual[row].size() == expected[row].size());
		for (std::size_t column = 0; column < actual[row].size(); ++column) {
			check_complex(actual[row][column], expected[row][column]);
		}
	}
}

auto deterministic_state(std::uint32_t qubits) -> Eigen::VectorXcd {
	auto const dimension = static_cast<Eigen::Index>(std::size_t{1} << qubits);
	auto state = Eigen::VectorXcd{dimension};
	for (Eigen::Index index = 0; index < dimension; ++index) {
		auto const real = static_cast<double>((index * 7 + 3) % 19) - 8.75;
		auto const imag = static_cast<double>((index * 11 + 5) % 23) - 11.5;
		state(index) = complex_t{real, imag};
	}
	return state.normalized();
}

void set_state(Qureg& qureg, Eigen::VectorXcd const& state) {
	auto amplitudes = std::vector<qcomp>(static_cast<std::size_t>(state.size()));
	for (Eigen::Index index = 0; index < state.size(); ++index) {
		amplitudes[static_cast<std::size_t>(index)] = state(index);
	}
	setQuregAmps(qureg, 0, amplitudes);
}

auto density_values(Eigen::MatrixXcd const& density)
		-> std::vector<std::vector<qcomp>> {
	auto result = std::vector<std::vector<qcomp>>(
			static_cast<std::size_t>(density.rows()),
			std::vector<qcomp>(static_cast<std::size_t>(density.cols())));
	for (Eigen::Index row = 0; row < density.rows(); ++row) {
		for (Eigen::Index column = 0; column < density.cols(); ++column) {
			result[static_cast<std::size_t>(row)][static_cast<std::size_t>(column)] =
					density(row, column);
		}
	}
	return result;
}

auto controls_match(std::size_t basis, std::span<Control const> selected)
		-> bool {
	for (auto const& control : selected) {
		auto const bit =
				(basis >> static_cast<unsigned>(control.qubit.value)) & std::size_t{1};
		if (bit != static_cast<std::size_t>(control.on)) {
			return false;
		}
	}
	return true;
}

auto local_basis(std::size_t global_basis, std::span<int const> targets)
		-> std::size_t {
	auto local = std::size_t{};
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
		auto const mask = std::size_t{1} << static_cast<unsigned>(targets[bit]);
		result &= ~mask;
		if (((local >> bit) & 1U) != 0U) {
			result |= mask;
		}
	}
	return result;
}

auto full_reference_matrix(Eigen::MatrixXcd const& local,
                           std::span<int const> targets,
                           std::span<Control const> selected_controls,
                           std::uint32_t qubits) -> Eigen::MatrixXcd {
	auto const dimension = std::size_t{1} << qubits;
	auto const local_dimension = std::size_t{1} << targets.size();
	REQUIRE(local.rows() == static_cast<Eigen::Index>(local_dimension));
	REQUIRE(local.cols() == static_cast<Eigen::Index>(local_dimension));
	Eigen::MatrixXcd result =
			Eigen::MatrixXcd::Zero(static_cast<Eigen::Index>(dimension),
	                           static_cast<Eigen::Index>(dimension));
	for (std::size_t column = 0; column < dimension; ++column) {
		if (!controls_match(column, selected_controls)) {
			result(static_cast<Eigen::Index>(column),
			       static_cast<Eigen::Index>(column)) = 1.0;
			continue;
		}
		auto const local_column = local_basis(column, targets);
		for (std::size_t local_row = 0; local_row < local_dimension; ++local_row) {
			auto const row = replace_local_basis(column, targets, local_row);
			result(static_cast<Eigen::Index>(row),
			       static_cast<Eigen::Index>(column)) =
					local(static_cast<Eigen::Index>(local_row),
			          static_cast<Eigen::Index>(local_column));
		}
	}
	return result;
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
	Eigen::MatrixXcd result =
			Eigen::MatrixXcd::Zero(static_cast<Eigen::Index>(dimension),
	                           static_cast<Eigen::Index>(dimension));
	for (std::size_t column = 0; column < dimension; ++column) {
		auto row = column;
		auto coefficient = complex_t{1.0, 0.0};
		for (std::size_t bit = 0; bit < word.size(); ++bit) {
			auto const set = ((column >> bit) & 1U) != 0U;
			switch (word[bit]) {
				case 'X':
					row ^= std::size_t{1} << bit;
					break;
				case 'Y':
					row ^= std::size_t{1} << bit;
					coefficient *= set ? complex_t{0.0, -1.0} : complex_t{0.0, 1.0};
					break;
				case 'Z':
					coefficient *= set ? -1.0 : 1.0;
					break;
				default:
					break;
			}
		}
		result(static_cast<Eigen::Index>(row), static_cast<Eigen::Index>(column)) =
				coefficient;
	}
	return result;
}

auto axis_rotation(double angle, Eigen::Vector3d axis) -> Eigen::Matrix2cd {
	axis.normalize();
	auto const cosine = std::cos(angle / 2.0);
	auto const sine = std::sin(angle / 2.0);
	auto const generator = Eigen::Matrix2cd{axis.x() * pauli_matrix('X') +
	                                        axis.y() * pauli_matrix('Y') +
	                                        axis.z() * pauli_matrix('Z')};
	return cosine * Eigen::Matrix2cd::Identity() -
	       complex_t{0.0, sine} * generator;
}

auto gqsvt_rotation(double theta, double phi, double lambda)
		-> Eigen::Matrix2cd {
	auto constexpr imaginary = complex_t{0.0, 1.0};
	return (Eigen::Matrix2cd{}
	            << std::exp(imaginary * (phi + lambda)) * std::cos(theta),
	        std::exp(imaginary * phi) * std::sin(theta),
	        std::exp(imaginary * lambda) * std::sin(theta), -std::cos(theta))
	    .finished();
}

auto swap_matrix() -> Eigen::Matrix4cd {
	return (Eigen::Matrix4cd{} << 1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0,
	        1.0, 0.0, 0.0, 0.0, 0.0, 0.0, 1.0)
	    .finished();
}

auto sqrt_swap_matrix() -> Eigen::Matrix4cd {
	auto constexpr plus = complex_t{0.5, 0.5};
	auto constexpr minus = complex_t{0.5, -0.5};
	return (Eigen::Matrix4cd{} << 1.0, 0.0, 0.0, 0.0, 0.0, plus, minus, 0.0, 0.0,
	        minus, plus, 0.0, 0.0, 0.0, 0.0, 1.0)
	    .finished();
}

auto all_ones_phase(std::size_t qubits, complex_t phase) -> Eigen::MatrixXcd {
	auto const dimension = static_cast<Eigen::Index>(std::size_t{1} << qubits);
	Eigen::MatrixXcd result = Eigen::MatrixXcd::Identity(dimension, dimension);
	result(dimension - 1, dimension - 1) = phase;
	return result;
}

auto phase_gadget_matrix(std::size_t qubits, double angle) -> Eigen::MatrixXcd {
	auto const z_word = pauli_word_matrix(std::string(qubits, 'Z'));
	return std::cos(angle / 2.0) *
	           Eigen::MatrixXcd::Identity(z_word.rows(), z_word.cols()) -
	       complex_t{0.0, std::sin(angle / 2.0)} * z_word;
}

auto pauli_gadget_matrix(std::string const& word, double angle)
		-> Eigen::MatrixXcd {
	auto const pauli = pauli_word_matrix(word);
	return std::cos(angle / 2.0) *
	           Eigen::MatrixXcd::Identity(pauli.rows(), pauli.cols()) -
	       complex_t{0.0, std::sin(angle / 2.0)} * pauli;
}

auto projector_matrix(circuit::ProjectorHandle const& projector)
		-> Eigen::MatrixXcd {
	return std::visit(
			[](auto const& value) -> Eigen::MatrixXcd {
				using Projector = std::remove_cvref_t<decltype(value)>;
				if constexpr (std::same_as<Projector, circuit::CoordinateProjector>) {
					Eigen::MatrixXcd result = Eigen::MatrixXcd::Zero(
							static_cast<Eigen::Index>(value.dimension),
							static_cast<Eigen::Index>(value.dimension));
					for (auto const index : value.basis_indices) {
						result(static_cast<Eigen::Index>(index),
				           static_cast<Eigen::Index>(index)) = 1.0;
					}
					return result;
				} else if constexpr (std::same_as<Projector,
		                                      circuit::IsometryProjector>) {
					return (value.isometry->value() * value.isometry->value().adjoint())
			        .eval();
				} else {
					return value.projector->value();
				}
			},
			*projector);
}

auto projector_phase_matrix(Eigen::MatrixXcd const& projector, double phase)
		-> Eigen::MatrixXcd {
	auto const positive = std::polar(1.0, phase);
	auto const negative = std::conj(positive);
	return (negative *
	            Eigen::MatrixXcd::Identity(projector.rows(), projector.cols()) +
	        (positive - negative) * projector)
	    .eval();
}

auto projector_reflection_matrix(Eigen::MatrixXcd const& projector)
		-> Eigen::MatrixXcd {
	return (2.0 * projector -
	        Eigen::MatrixXcd::Identity(projector.rows(), projector.cols()))
	    .eval();
}

struct PayloadFixtures final {
	circuit::PauliHandle pauli;
	circuit::DiagonalHandle diagonal;
	circuit::UnitaryHandle dense;
	circuit::ProjectorHandle coordinate;
	circuit::ProjectorHandle isometry;
	circuit::ProjectorHandle dense_projector;
};

auto payload_fixtures() -> PayloadFixtures {
	auto pauli = circuit::make_pauli_word("XZ");
	auto diagonal = circuit::make_diagonal(Eigen::Vector4cd{
			qcomp{1.0, 0.0}, qcomp{0.0, 1.0}, qcomp{-1.0, 0.0}, qcomp{0.0, -1.0}});
	Eigen::Matrix4cd permutation = Eigen::Matrix4cd::Zero();
	permutation(1, 0) = 1.0;
	permutation(3, 1) = 1.0;
	permutation(0, 2) = 1.0;
	permutation(2, 3) = 1.0;
	auto dense = circuit::make_unitary(std::move(permutation));
	auto coordinate = circuit::make_projector(
			circuit::CoordinateProjector{.dimension = 4U, .basis_indices = {1U}});
	constexpr auto inv_sqrt_two = 1.0 / std::numbers::sqrt2;
	Eigen::MatrixXcd isometry_value = Eigen::MatrixXcd::Zero(4, 1);
	isometry_value(1, 0) = qcomp{inv_sqrt_two, 0.0};
	isometry_value(2, 0) = qcomp{0.0, inv_sqrt_two};
	auto isometry_payload = circuit::make_isometry(std::move(isometry_value));
	REQUIRE(isometry_payload);
	auto isometry = circuit::make_projector(
			circuit::IsometryProjector{.isometry = *isometry_payload});
	Eigen::Matrix4cd projector_matrix = Eigen::Matrix4cd::Zero();
	projector_matrix(1, 1) = 0.5;
	projector_matrix(1, 2) = qcomp{0.0, -0.5};
	projector_matrix(2, 1) = qcomp{0.0, 0.5};
	projector_matrix(2, 2) = 0.5;
	auto dense_payload =
			circuit::make_dense_projector(std::move(projector_matrix));
	REQUIRE(dense_payload);
	auto dense_projector = circuit::make_projector(
			circuit::DenseProjector{.projector = *dense_payload});
	REQUIRE(pauli);
	REQUIRE(diagonal);
	REQUIRE(dense);
	REQUIRE(coordinate);
	REQUIRE(isometry);
	REQUIRE(dense_projector);
	return {*pauli, *diagonal, *dense, *coordinate, *isometry, *dense_projector};
}

inline constexpr auto mixed_reference_controls =
		std::array{Control{Qubit{2U}, false}, Control{Qubit{3U}, true}};
inline constexpr auto wrong_reference_controls =
		std::array{Control{Qubit{2U}, true}, Control{Qubit{3U}, false}};

template <bool Adjoint, bool Controlled, gates::UnitaryGate Gate>
void check_public_reference(std::string_view name,
                            Gate gate_value,
                            Eigen::MatrixXcd local,
                            std::vector<int> targets) {
	CAPTURE(name, Adjoint, Controlled);
	auto expression = [&] {
		if constexpr (Adjoint) {
			return circuit::adjoint(circuit::gate(std::move(gate_value)));
		} else {
			return circuit::gate(std::move(gate_value));
		}
	}();
	auto source = [&] {
		if constexpr (Controlled) {
			return frozen(circuit::control(std::move(expression),
			                               controls({mixed_reference_controls[0],
			                                         mixed_reference_controls[1]})),
			              4U);
		} else {
			return frozen(std::move(expression), 4U);
		}
	}();
	if constexpr (Adjoint) {
		local = local.adjoint().eval();
	}
	auto const selected_controls = [&] -> std::span<Control const> {
		if constexpr (Controlled) {
			return mixed_reference_controls;
		} else {
			return {};
		}
	}();
	auto const full =
			full_reference_matrix(local, targets, selected_controls, 4U);
	if constexpr (Controlled) {
		auto const uncontrolled = full_reference_matrix(local, targets, {}, 4U);
		auto const wrong =
				full_reference_matrix(local, targets, wrong_reference_controls, 4U);
		REQUIRE((full - uncontrolled).norm() > 1e-6);
		REQUIRE((full - wrong).norm() > 1e-6);
	}

	auto const input = deterministic_state(4U);
	auto const expected_state = (full * input).eval();
	ScopedQureg state_register{4};
	set_state(state_register.get(), input);
	auto state_result = QuESTExecutor{}.execute(source, state_register.get());
	REQUIRE(state_result);
	CHECK(state_result->instructions_applied == 1U);
	auto const actual_state = getQuregAmps(state_register.get(), 0, 16);
	REQUIRE(actual_state.size() ==
	        static_cast<std::size_t>(expected_state.size()));
	for (Eigen::Index index = 0; index < expected_state.size(); ++index) {
		CAPTURE(index);
		check_complex(actual_state[static_cast<std::size_t>(index)],
		              expected_state(index));
	}

	auto const input_density = (input * input.adjoint()).eval();
	auto const expected_density = (full * input_density * full.adjoint()).eval();
	auto const left_only = (full * input_density).eval();
	REQUIRE((expected_density - left_only).norm() > 1e-6);
	ScopedQureg density_register{4, true};
	setDensityQuregAmps(density_register.get(), 0, 0,
	                    density_values(input_density));
	auto density_result = QuESTExecutor{}.execute(source, density_register.get());
	REQUIRE(density_result);
	CHECK(density_result->instructions_applied == 1U);
	check_same_density(getDensityQuregAmps(density_register.get(), 0, 0, 16, 16),
	                   density_values(expected_density));
}

template <gates::UnitaryGate Gate>
void check_all_public_references(std::string_view name,
                                 Gate gate_value,
                                 Eigen::MatrixXcd local,
                                 std::vector<int> targets) {
	check_public_reference<false, false>(name, gate_value, local, targets);
	check_public_reference<true, false>(name, gate_value, local, targets);
	check_public_reference<false, true>(name, gate_value, local, targets);
	check_public_reference<true, true>(name, std::move(gate_value),
	                                   std::move(local), std::move(targets));
}

auto all_registered_gate_pairs(PayloadFixtures const& payloads, bool active)
		-> circuit::UnitaryCircuit {
	auto const control = controls({Control{Qubit{2U}, active}});
	auto const forward_and_adjoint = circuit::sequence(
			circuit::gate(gates::GQSVTRotation{Qubit{0U}, Radians{0.31},
	                                       Radians{-0.27}, Radians{0.19}}),
			circuit::adjoint(circuit::gate(gates::GQSVTRotation{
					Qubit{0U}, Radians{0.31}, Radians{-0.27}, Radians{0.19}})),
			circuit::gate(gates::PauliX{Qubit{0U}}),
			circuit::adjoint(circuit::gate(gates::PauliX{Qubit{0U}})),
			circuit::gate(gates::PauliY{Qubit{0U}}),
			circuit::adjoint(circuit::gate(gates::PauliY{Qubit{0U}})),
			circuit::gate(gates::PauliZ{Qubit{0U}}),
			circuit::adjoint(circuit::gate(gates::PauliZ{Qubit{0U}})),
			circuit::gate(gates::Hadamard{Qubit{0U}}),
			circuit::adjoint(circuit::gate(gates::Hadamard{Qubit{0U}})),
			circuit::gate(gates::Phase{Qubit{0U}}),
			circuit::adjoint(circuit::gate(gates::Phase{Qubit{0U}})),
			circuit::gate(gates::TGate{Qubit{0U}}),
			circuit::adjoint(circuit::gate(gates::TGate{Qubit{0U}})),
			circuit::gate(gates::RotateX{Qubit{0U}, Radians{0.41}}),
			circuit::adjoint(circuit::gate(gates::RotateX{Qubit{0U}, Radians{0.41}})),
			circuit::gate(gates::RotateY{Qubit{0U}, Radians{-0.42}}),
			circuit::adjoint(
					circuit::gate(gates::RotateY{Qubit{0U}, Radians{-0.42}})),
			circuit::gate(gates::RotateZ{Qubit{0U}, Radians{0.43}}),
			circuit::adjoint(circuit::gate(gates::RotateZ{Qubit{0U}, Radians{0.43}})),
			circuit::gate(
					gates::AxisRotation{Qubit{0U}, Radians{0.44},
	                            Eigen::Vector3d{1.0, 2.0, -2.0}.normalized()}),
			circuit::adjoint(circuit::gate(
					gates::AxisRotation{Qubit{0U}, Radians{0.44},
	                            Eigen::Vector3d{1.0, 2.0, -2.0}.normalized()})),
			circuit::gate(gates::Swap{Qubit{0U}, Qubit{1U}}),
			circuit::adjoint(circuit::gate(gates::Swap{Qubit{0U}, Qubit{1U}})),
			circuit::gate(gates::SqrtSwap{Qubit{0U}, Qubit{1U}}),
			circuit::adjoint(circuit::gate(gates::SqrtSwap{Qubit{0U}, Qubit{1U}})),
			circuit::gate(gates::MultiQubitPhaseFlip{{Qubit{0U}, Qubit{1U}}}),
			circuit::adjoint(
					circuit::gate(gates::MultiQubitPhaseFlip{{Qubit{0U}, Qubit{1U}}})),
			circuit::gate(
					gates::MultiQubitPhaseShift{{Qubit{0U}, Qubit{1U}}, Radians{0.51}}),
			circuit::adjoint(circuit::gate(
					gates::MultiQubitPhaseShift{{Qubit{0U}, Qubit{1U}}, Radians{0.51}})),
			circuit::gate(gates::PhaseGadget{{Qubit{0U}, Qubit{1U}}, Radians{-0.52}}),
			circuit::adjoint(circuit::gate(
					gates::PhaseGadget{{Qubit{0U}, Qubit{1U}}, Radians{-0.52}})),
			circuit::gate(gates::PauliString{{Qubit{1U}, Qubit{0U}}, payloads.pauli}),
			circuit::adjoint(circuit::gate(
					gates::PauliString{{Qubit{1U}, Qubit{0U}}, payloads.pauli})),
			circuit::gate(gates::PauliGadget{
					{Qubit{1U}, Qubit{0U}}, payloads.pauli, Radians{0.53}}),
			circuit::adjoint(circuit::gate(gates::PauliGadget{
					{Qubit{1U}, Qubit{0U}}, payloads.pauli, Radians{0.53}})),
			circuit::gate(
					gates::DiagonalUnitary{{Qubit{1U}, Qubit{0U}}, payloads.diagonal}),
			circuit::adjoint(circuit::gate(
					gates::DiagonalUnitary{{Qubit{1U}, Qubit{0U}}, payloads.diagonal})),
			circuit::gate(
					gates::DenseUnitary{{Qubit{1U}, Qubit{0U}}, payloads.dense}),
			circuit::adjoint(circuit::gate(
					gates::DenseUnitary{{Qubit{1U}, Qubit{0U}}, payloads.dense})),
			circuit::gate(gates::ProjectorPhase{
					{Qubit{1U}, Qubit{0U}}, payloads.coordinate, Radians{0.54}}),
			circuit::adjoint(circuit::gate(gates::ProjectorPhase{
					{Qubit{1U}, Qubit{0U}}, payloads.coordinate, Radians{0.54}})),
			circuit::gate(gates::ProjectorReflection{{Qubit{1U}, Qubit{0U}},
	                                             payloads.dense_projector}),
			circuit::adjoint(circuit::gate(gates::ProjectorReflection{
					{Qubit{1U}, Qubit{0U}}, payloads.dense_projector})));
	return frozen(circuit::control(forward_and_adjoint, control), 3U);
}

auto projector_pair(circuit::ProjectorHandle projector, bool active)
		-> circuit::UnitaryCircuit {
	auto const control = controls({Control{Qubit{2U}, active}});
	auto sequence = circuit::sequence(
			circuit::gate(gates::ProjectorPhase{
					{Qubit{1U}, Qubit{0U}}, projector, Radians{0.37}}),
			circuit::adjoint(circuit::gate(gates::ProjectorPhase{
					{Qubit{1U}, Qubit{0U}}, projector, Radians{0.37}})),
			circuit::gate(
					gates::ProjectorReflection{{Qubit{1U}, Qubit{0U}}, projector}),
			circuit::adjoint(circuit::gate(
					gates::ProjectorReflection{{Qubit{1U}, Qubit{0U}}, projector})));
	return frozen(circuit::control(sequence, control), 3U);
}

template <class Expression>
void require_distributed_dense_rejection(Expression&& expression,
                                         std::uint32_t qubits) {
	auto source = frozen(std::forward<Expression>(expression), qubits);
	auto prepared = QuESTExecutor{}.prepare(source);
	REQUIRE(prepared);
	ScopedQureg register_owner{static_cast<int>(qubits)};
	initZeroState(register_owner.get());
	auto distributed = register_owner.get();
	distributed.isDistributed = 1;
	distributed.numAmpsPerNode = 1;
	auto result = prepared->execute(distributed);
	REQUIRE_FALSE(result);
	CHECK(result.error().code ==
	      ExecutionErrorCode::distributed_matrix_too_large);
}

template <class Candidate, class Sentinel>
void require_distributed_candidate_passes_preflight(
		Candidate&& candidate,
		Sentinel&& sentinel,
		std::uint32_t qubits,
		qindex node_local_amplitudes) {
	auto source = frozen(circuit::sequence(std::forward<Candidate>(candidate),
	                                       std::forward<Sentinel>(sentinel)),
	                     qubits);
	auto prepared = QuESTExecutor{}.prepare(source);
	REQUIRE(prepared);
	ScopedQureg register_owner{static_cast<int>(qubits)};
	initZeroState(register_owner.get());
	auto distributed = register_owner.get();
	distributed.isDistributed = 1;
	distributed.numAmpsPerNode = node_local_amplitudes;
	auto result = prepared->execute(distributed);
	REQUIRE_FALSE(result);
	CHECK(result.error().code ==
	      ExecutionErrorCode::distributed_matrix_too_large);
	CHECK(result.error().instruction_index == 1U);
}

template <class Candidate, class Sentinel>
void check_distributed_arity_boundaries(Candidate candidate,
                                        Sentinel sentinel,
                                        std::uint32_t qubits,
                                        qindex equality,
                                        qindex above) {
	auto forward_equality = candidate;
	auto forward_above = candidate;
	auto adjoint_equality = candidate;
	auto adjoint_above = std::move(candidate);
	require_distributed_candidate_passes_preflight(std::move(forward_equality),
	                                               sentinel, qubits, equality);
	require_distributed_candidate_passes_preflight(std::move(forward_above),
	                                               sentinel, qubits, above);
	require_distributed_candidate_passes_preflight(
			circuit::adjoint(std::move(adjoint_equality)), sentinel, qubits,
			equality);
	require_distributed_candidate_passes_preflight(
			circuit::adjoint(std::move(adjoint_above)), std::move(sentinel), qubits,
			above);
}

template <class Expression>
void require_real_pair(Expression expression,
                       Controls control,
                       std::uint32_t qubits) {
	auto inverse = expression;
	auto source = frozen(
			circuit::control(circuit::sequence(std::move(expression),
	                                       circuit::adjoint(std::move(inverse))),
	                     std::move(control)),
			qubits);
	auto prepared = QuESTExecutor{}.prepare(source);
	REQUIRE(prepared);
	ScopedQureg register_owner{static_cast<int>(qubits)};
	initPlusState(register_owner.get());
	auto const before =
			getQuregAmps(register_owner.get(), 0, qindex{1} << qubits);
	auto result = prepared->execute(register_owner.get());
	REQUIRE(result);
	CHECK(result->instructions_applied == 2U);
	check_same_state(getQuregAmps(register_owner.get(), 0, qindex{1} << qubits),
	                 before);
}

template <class Expression>
void require_real_uncontrolled_pair(Expression expression,
                                    std::uint32_t qubits) {
	auto inverse = expression;
	auto source = frozen(circuit::sequence(std::move(expression),
	                                       circuit::adjoint(std::move(inverse))),
	                     qubits);
	auto prepared = QuESTExecutor{}.prepare(source);
	REQUIRE(prepared);
	ScopedQureg register_owner{static_cast<int>(qubits)};
	initPlusState(register_owner.get());
	auto const before =
			getQuregAmps(register_owner.get(), 0, qindex{1} << qubits);
	auto result = prepared->execute(register_owner.get());
	REQUIRE(result);
	CHECK(result->instructions_applied == 2U);
	check_same_state(getQuregAmps(register_owner.get(), 0, qindex{1} << qubits),
	                 before);
}

TEST_CASE("Registered gates dispatch through QuEST in both orientations",
          "[quest_executor][gate_conformance][real_quest][registry]") {
	STATIC_REQUIRE(std::same_as<boost::mp11::mp_unique<gates::gate_registry>,
	                            gates::gate_registry>);
	constexpr auto registry_size =
			boost::mp11::mp_size<gates::gate_registry>::value;
	static_assert(registry_size == 22U);

	auto const payloads = payload_fixtures();
	for (auto const active : {false, true}) {
		auto source = all_registered_gate_pairs(payloads, active);
		auto prepared = QuESTExecutor{}.prepare(source);
		REQUIRE(prepared);

		ScopedQureg cold_state{3};
		ScopedQureg warm_state{3};
		initPlusState(cold_state.get());
		initPlusState(warm_state.get());
		auto const state_before = getQuregAmps(cold_state.get(), 0, 8);
		auto cold = QuESTExecutor{}.execute(source, cold_state.get());
		auto warm = prepared->execute(warm_state.get());
		REQUIRE(cold);
		REQUIRE(warm);
		CHECK(cold->instructions_applied == 2U * registry_size);
		CHECK(warm->instructions_applied == 2U * registry_size);
		check_same_state(getQuregAmps(cold_state.get(), 0, 8), state_before);
		check_same_state(getQuregAmps(warm_state.get(), 0, 8), state_before);
	}
}

TEST_CASE("Projector payload kinds round-trip through QuEST",
          "[quest_executor][gate_conformance][real_quest][projector]") {
	auto const payloads = payload_fixtures();
	for (auto const active : {false, true}) {
		for (auto const& projector :
		     {payloads.coordinate, payloads.isometry, payloads.dense_projector}) {
			auto source = projector_pair(projector, active);
			auto prepared = QuESTExecutor{}.prepare(source);
			REQUIRE(prepared);
			ScopedQureg register_owner{3};
			initPlusState(register_owner.get());
			auto const before = getQuregAmps(register_owner.get(), 0, 8);
			auto result = prepared->execute(register_owner.get());
			REQUIRE(result);
			CHECK(result->instructions_applied == 4U);
			check_same_state(getQuregAmps(register_owner.get(), 0, 8), before);
		}
	}
}

TEST_CASE(
		"Pauli target masks retain explicit target order and public mask "
		"bounds",
		"[quest_executor][gate_conformance][real_quest][pauli]") {
	auto pauli = circuit::make_pauli_word("XZ");
	auto single_pauli = circuit::make_pauli_word("X");
	REQUIRE(pauli);
	REQUIRE(single_pauli);
	auto ordered = frozen(
			circuit::gate(gates::PauliString{{Qubit{1U}, Qubit{0U}}, *pauli}), 2U);
	ScopedQureg register_owner{2};
	initZeroState(register_owner.get());
	REQUIRE(QuESTExecutor{}.execute(ordered, register_owner.get()));
	auto values = getQuregAmps(register_owner.get(), 0, 4);
	check_complex(values[2], qcomp{1.0, 0.0});

	auto highest = frozen(
			circuit::gate(gates::PauliString{{Qubit{63U}}, *single_pauli}), 64U);
	auto accepted = QuESTExecutor{}.prepare(highest);
	REQUIRE(accepted);

	auto beyond = frozen(
			circuit::gate(gates::PauliString{{Qubit{64U}}, *single_pauli}), 65U);
	auto rejected = QuESTExecutor{}.prepare(beyond);
	REQUIRE_FALSE(rejected);
	CHECK(rejected.error().code == PrepareErrorCode::lowering_failed);
}

TEST_CASE("Distributed dense operations enforce local arity limits",
          "[quest_executor][gate_conformance][real_quest][distributed]") {
	auto const payloads = payload_fixtures();
	auto structured = payloads.isometry;
	auto require_both_orientations = [](auto expression, std::uint32_t qubits) {
		auto forward = expression;
		require_distributed_dense_rejection(std::move(forward), qubits);
		require_distributed_dense_rejection(circuit::adjoint(std::move(expression)),
		                                    qubits);
	};
	require_both_orientations(
			circuit::gate(gates::GQSVTRotation{Qubit{0U}, Radians{0.1}, Radians{0.2},
	                                       Radians{0.3}}),
			2U);
	require_both_orientations(circuit::gate(gates::PauliX{Qubit{0U}}), 2U);
	require_both_orientations(circuit::gate(gates::PauliY{Qubit{0U}}), 2U);
	require_both_orientations(circuit::gate(gates::Hadamard{Qubit{0U}}), 2U);
	require_both_orientations(
			circuit::gate(gates::RotateX{Qubit{0U}, Radians{0.2}}), 2U);
	require_both_orientations(
			circuit::gate(gates::RotateY{Qubit{0U}, Radians{0.2}}), 2U);
	require_both_orientations(
			circuit::gate(gates::AxisRotation{Qubit{0U}, Radians{0.2},
	                                      Eigen::Vector3d::UnitY()}),
			2U);
	require_both_orientations(
			circuit::gate(gates::SqrtSwap{Qubit{0U}, Qubit{1U}}), 2U);
	require_both_orientations(circuit::gate(gates::DenseUnitary{
																{Qubit{1U}, Qubit{0U}}, payloads.dense}),
	                          2U);
	require_both_orientations(
			circuit::gate(gates::ProjectorPhase{
					{Qubit{1U}, Qubit{0U}}, structured, Radians{0.2}}),
			2U);
	require_both_orientations(circuit::gate(gates::ProjectorReflection{
																{Qubit{1U}, Qubit{0U}}, structured}),
	                          2U);

	auto dense_three = circuit::make_unitary(Eigen::MatrixXcd::Identity(8, 8));
	REQUIRE(dense_three);
	auto one_target_sentinel =
			circuit::gate(gates::SqrtSwap{Qubit{0U}, Qubit{1U}});
	auto three_target_sentinel = circuit::gate(
			gates::DenseUnitary{{Qubit{2U}, Qubit{1U}, Qubit{0U}}, *dense_three});

	// The candidate must pass before the later sentinel rejects, so these prove
	// equality and above-boundary admission without mutating a fake distributed
	// Qureg.
	auto require_one_target_boundaries = [&](auto candidate) {
		check_distributed_arity_boundaries(
				std::move(candidate), one_target_sentinel, 2U, qindex{2}, qindex{3});
	};
	require_one_target_boundaries(circuit::gate(gates::GQSVTRotation{
			Qubit{0U}, Radians{0.1}, Radians{0.2}, Radians{0.3}}));
	require_one_target_boundaries(circuit::gate(gates::PauliX{Qubit{0U}}));
	require_one_target_boundaries(circuit::gate(gates::PauliY{Qubit{0U}}));
	require_one_target_boundaries(circuit::gate(gates::Hadamard{Qubit{0U}}));
	require_one_target_boundaries(
			circuit::gate(gates::RotateX{Qubit{0U}, Radians{0.2}}));
	require_one_target_boundaries(
			circuit::gate(gates::RotateY{Qubit{0U}, Radians{0.2}}));
	require_one_target_boundaries(circuit::gate(
			gates::AxisRotation{Qubit{0U}, Radians{0.2}, Eigen::Vector3d::UnitY()}));

	auto require_multi_target_boundaries = [&](auto candidate) {
		check_distributed_arity_boundaries(
				std::move(candidate), three_target_sentinel, 3U, qindex{4}, qindex{5});
	};
	require_multi_target_boundaries(
			circuit::gate(gates::SqrtSwap{Qubit{0U}, Qubit{1U}}));
	require_multi_target_boundaries(circuit::gate(
			gates::DenseUnitary{{Qubit{1U}, Qubit{0U}}, payloads.dense}));
	require_multi_target_boundaries(circuit::gate(gates::ProjectorPhase{
			{Qubit{1U}, Qubit{0U}}, payloads.isometry, Radians{0.2}}));
	require_multi_target_boundaries(circuit::gate(
			gates::ProjectorReflection{{Qubit{1U}, Qubit{0U}}, payloads.isometry}));
	require_multi_target_boundaries(circuit::gate(gates::ProjectorPhase{
			{Qubit{1U}, Qubit{0U}}, payloads.dense_projector, Radians{0.2}}));
	require_multi_target_boundaries(circuit::gate(gates::ProjectorReflection{
			{Qubit{1U}, Qubit{0U}}, payloads.dense_projector}));

	// These diagonal and named bespoke paths must reach the later dense sentinel.
	require_distributed_candidate_passes_preflight(
			circuit::gate(gates::PauliZ{Qubit{0U}}), one_target_sentinel, 2U,
			qindex{1});
	require_distributed_candidate_passes_preflight(
			circuit::gate(gates::PhaseGadget{{Qubit{0U}, Qubit{1U}}, Radians{0.2}}),
			one_target_sentinel, 2U, qindex{1});
	require_distributed_candidate_passes_preflight(
			circuit::gate(
					gates::DiagonalUnitary{{Qubit{1U}, Qubit{0U}}, payloads.diagonal}),
			one_target_sentinel, 2U, qindex{1});
	require_distributed_candidate_passes_preflight(
			circuit::gate(gates::Swap{Qubit{0U}, Qubit{1U}}), one_target_sentinel, 2U,
			qindex{1});
	require_distributed_candidate_passes_preflight(
			circuit::gate(gates::PauliString{{Qubit{1U}, Qubit{0U}}, payloads.pauli}),
			one_target_sentinel, 2U, qindex{1});
	require_distributed_candidate_passes_preflight(
			circuit::gate(gates::PauliGadget{
					{Qubit{1U}, Qubit{0U}}, payloads.pauli, Radians{0.2}}),
			one_target_sentinel, 2U, qindex{1});
	require_distributed_candidate_passes_preflight(
			circuit::gate(gates::ProjectorPhase{
					{Qubit{1U}, Qubit{0U}}, payloads.coordinate, Radians{0.2}}),
			one_target_sentinel, 2U, qindex{1});
	require_distributed_candidate_passes_preflight(
			circuit::gate(gates::ProjectorReflection{{Qubit{1U}, Qubit{0U}},
	                                             payloads.coordinate}),
			one_target_sentinel, 2U, qindex{1});
}

TEST_CASE("QuEST primitives accept open and closed controls",
          "[quest_executor][gate_conformance][real_quest][controls]") {
	auto const payloads = payload_fixtures();
	auto const mixed =
			controls({Control{Qubit{2U}, false}, Control{Qubit{3U}, true}});
	auto exercise = [&](auto expression) {
		require_real_uncontrolled_pair(expression, 4U);
		require_real_pair(std::move(expression), mixed, 4U);
	};

	exercise(circuit::gate(gates::GQSVTRotation{Qubit{0U}, Radians{0.31},
	                                            Radians{-0.27}, Radians{0.19}}));
	exercise(circuit::gate(gates::PauliX{Qubit{0U}}));
	exercise(circuit::gate(gates::PauliY{Qubit{0U}}));
	exercise(circuit::gate(gates::PauliZ{Qubit{0U}}));
	exercise(circuit::gate(gates::Hadamard{Qubit{0U}}));
	exercise(circuit::gate(gates::Phase{Qubit{0U}}));
	exercise(circuit::gate(gates::TGate{Qubit{0U}}));
	exercise(circuit::gate(gates::RotateX{Qubit{0U}, Radians{0.41}}));
	exercise(circuit::gate(gates::RotateY{Qubit{0U}, Radians{-0.42}}));
	exercise(circuit::gate(gates::RotateZ{Qubit{0U}, Radians{0.43}}));
	exercise(circuit::gate(gates::AxisRotation{
			Qubit{0U}, Radians{0.44}, Eigen::Vector3d{1.0, 2.0, -2.0}.normalized()}));
	exercise(circuit::gate(gates::Swap{Qubit{0U}, Qubit{1U}}));
	exercise(circuit::gate(gates::SqrtSwap{Qubit{0U}, Qubit{1U}}));
	exercise(circuit::gate(gates::MultiQubitPhaseFlip{{Qubit{0U}, Qubit{1U}}}));
	exercise(
			circuit::gate(gates::PhaseGadget{{Qubit{0U}, Qubit{1U}}, Radians{0.21}}));
	exercise(circuit::gate(
			gates::PauliString{{Qubit{1U}, Qubit{0U}}, payloads.pauli}));
	exercise(circuit::gate(gates::PauliGadget{
			{Qubit{1U}, Qubit{0U}}, payloads.pauli, Radians{0.22}}));
	exercise(circuit::gate(
			gates::DiagonalUnitary{{Qubit{1U}, Qubit{0U}}, payloads.diagonal}));
	exercise(circuit::gate(
			gates::DenseUnitary{{Qubit{1U}, Qubit{0U}}, payloads.dense}));
	exercise(circuit::gate(gates::ProjectorPhase{
			{Qubit{1U}, Qubit{0U}}, payloads.coordinate, Radians{0.23}}));
	exercise(circuit::gate(
			gates::ProjectorReflection{{Qubit{1U}, Qubit{0U}}, payloads.coordinate}));
	exercise(circuit::gate(gates::ProjectorPhase{
			{Qubit{1U}, Qubit{0U}}, payloads.isometry, Radians{0.23}}));
	exercise(circuit::gate(
			gates::ProjectorReflection{{Qubit{1U}, Qubit{0U}}, payloads.isometry}));
	exercise(circuit::gate(gates::ProjectorPhase{
			{Qubit{1U}, Qubit{0U}}, payloads.dense_projector, Radians{0.23}}));
	exercise(circuit::gate(gates::ProjectorReflection{{Qubit{1U}, Qubit{0U}},
	                                                  payloads.dense_projector}));
	exercise(circuit::gate(
			gates::MultiQubitPhaseShift{{Qubit{0U}, Qubit{1U}}, Radians{0.24}}));
}

TEST_CASE("large GQSVT phases retain controlled rotation action",
          "[quest_executor][gate_conformance][real_quest][reference][large_angle]") {
	struct RotationCase {
		std::string_view name;
		double theta;
		double phi;
		double lambda;
	};
	constexpr auto largest = std::numeric_limits<double>::max();
	std::array const samples{
			RotationCase{"large phi and quarter-turn lambda", 0.0, 1e20,
			             std::numbers::pi / 2.0},
			RotationCase{"quarter-turn phi and large lambda", 0.31,
			             std::numbers::pi / 2.0, 1e20},
			RotationCase{"finite factors whose phase sum overflows", 0.31, largest,
			             largest},
	};
	for (auto const& sample : samples) {
		DYNAMIC_SECTION(sample.name) {
			auto const phi_phase =
					complex_t{std::cos(sample.phi), std::sin(sample.phi)};
			auto const lambda_phase =
					complex_t{std::cos(sample.lambda), std::sin(sample.lambda)};
			auto const left =
					(Eigen::Matrix2cd{} << phi_phase, 0.0, 0.0, 1.0).finished();
			auto const right =
					(Eigen::Matrix2cd{} << lambda_phase, 0.0, 0.0, 1.0).finished();
			auto const mixing =
					(Eigen::Matrix2cd{} << std::cos(sample.theta), std::sin(sample.theta),
					 std::sin(sample.theta), -std::cos(sample.theta))
							.finished();
			auto const expected = (left * mixing * right).eval();
			check_all_public_references(
					sample.name,
					gates::GQSVTRotation{Qubit{0U}, Radians{sample.theta},
					                     Radians{sample.phi}, Radians{sample.lambda}},
					expected, {0});
		}
	}
}

TEST_CASE("QuEST gates match independent state and density references",
          "[quest_executor][gate_conformance][real_quest][reference]") {
	constexpr auto theta = 0.31;
	constexpr auto phi = -0.27;
	constexpr auto lambda = 0.19;
	constexpr auto rx_angle = 0.41;
	constexpr auto ry_angle = -0.42;
	constexpr auto rz_angle = 0.43;
	constexpr auto axis_angle = 0.44;
	constexpr auto phase_shift = 0.51;
	constexpr auto phase_gadget = -0.52;
	constexpr auto pauli_gadget = 0.53;
	constexpr auto projector_phase = 0.54;
	auto const axis = Eigen::Vector3d{1.0, 2.0, -2.0}.normalized();
	auto const payloads = payload_fixtures();

	check_all_public_references(
			"GQSVTRotation",
			gates::GQSVTRotation{Qubit{0U}, Radians{theta}, Radians{phi},
	                         Radians{lambda}},
			gqsvt_rotation(theta, phi, lambda), {0});
	check_all_public_references("PauliX", gates::PauliX{Qubit{0U}},
	                            pauli_matrix('X'), {0});
	check_all_public_references("PauliY", gates::PauliY{Qubit{0U}},
	                            pauli_matrix('Y'), {0});
	check_all_public_references("PauliZ", gates::PauliZ{Qubit{0U}},
	                            pauli_matrix('Z'), {0});
	check_all_public_references(
			"Hadamard", gates::Hadamard{Qubit{0U}},
			(Eigen::Matrix2cd{} << 1.0, 1.0, 1.0, -1.0).finished() / std::sqrt(2.0),
			{0});
	check_all_public_references(
			"Phase", gates::Phase{Qubit{0U}},
			(Eigen::Matrix2cd{} << 1.0, 0.0, 0.0, complex_t{0.0, 1.0}).finished(),
			{0});
	check_all_public_references("TGate", gates::TGate{Qubit{0U}},
	                            (Eigen::Matrix2cd{} << 1.0, 0.0, 0.0,
	                             std::polar(1.0, std::numbers::pi / 4.0))
	                                .finished(),
	                            {0});
	check_all_public_references(
			"RotateX", gates::RotateX{Qubit{0U}, Radians{rx_angle}},
			axis_rotation(rx_angle, Eigen::Vector3d::UnitX()), {0});
	check_all_public_references(
			"RotateY", gates::RotateY{Qubit{0U}, Radians{ry_angle}},
			axis_rotation(ry_angle, Eigen::Vector3d::UnitY()), {0});
	check_all_public_references(
			"RotateZ", gates::RotateZ{Qubit{0U}, Radians{rz_angle}},
			axis_rotation(rz_angle, Eigen::Vector3d::UnitZ()), {0});
	check_all_public_references(
			"AxisRotation", gates::AxisRotation{Qubit{0U}, Radians{axis_angle}, axis},
			axis_rotation(axis_angle, axis), {0});
	check_all_public_references("Swap", gates::Swap{Qubit{0U}, Qubit{1U}},
	                            swap_matrix(), {0, 1});
	check_all_public_references("SqrtSwap", gates::SqrtSwap{Qubit{0U}, Qubit{1U}},
	                            sqrt_swap_matrix(), {0, 1});
	check_all_public_references(
			"MultiQubitPhaseFlip", gates::MultiQubitPhaseFlip{{Qubit{0U}, Qubit{1U}}},
			all_ones_phase(2U, -1.0), {0, 1});
	check_all_public_references(
			"MultiQubitPhaseShift",
			gates::MultiQubitPhaseShift{{Qubit{0U}, Qubit{1U}}, Radians{phase_shift}},
			all_ones_phase(2U, std::polar(1.0, phase_shift)), {0, 1});
	check_all_public_references(
			"PhaseGadget",
			gates::PhaseGadget{{Qubit{0U}, Qubit{1U}}, Radians{phase_gadget}},
			phase_gadget_matrix(2U, phase_gadget), {0, 1});
	check_all_public_references(
			"PauliString", gates::PauliString{{Qubit{1U}, Qubit{0U}}, payloads.pauli},
			pauli_word_matrix("XZ"), {1, 0});
	check_all_public_references(
			"PauliGadget",
			gates::PauliGadget{
					{Qubit{1U}, Qubit{0U}}, payloads.pauli, Radians{pauli_gadget}},
			pauli_gadget_matrix("XZ", pauli_gadget), {1, 0});
	check_all_public_references(
			"DiagonalUnitary",
			gates::DiagonalUnitary{{Qubit{1U}, Qubit{0U}}, payloads.diagonal},
			payloads.diagonal->value().asDiagonal().toDenseMatrix(), {1, 0});
	check_all_public_references(
			"DenseUnitary",
			gates::DenseUnitary{{Qubit{1U}, Qubit{0U}}, payloads.dense},
			payloads.dense->value(), {1, 0});

	for (auto const& projector :
	     {payloads.coordinate, payloads.isometry, payloads.dense_projector}) {
		auto const projected = projector_matrix(projector);
		check_all_public_references(
				"ProjectorPhase",
				gates::ProjectorPhase{
						{Qubit{1U}, Qubit{0U}}, projector, Radians{projector_phase}},
				projector_phase_matrix(projected, projector_phase), {1, 0});
		check_all_public_references(
				"ProjectorReflection",
				gates::ProjectorReflection{{Qubit{1U}, Qubit{0U}}, projector},
				projector_reflection_matrix(projected), {1, 0});
	}
}

}  // namespace
}  // namespace qsvt_tools::backend::quest

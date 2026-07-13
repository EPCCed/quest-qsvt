//
// Created by Codex on 22/04/2026.
//

#include "circuit.hpp"
#include "conversion.hpp"
#include "gates.hpp"
#include "test_helpers.hpp"

#include <quest.h>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>
#include <complex>
#include <cstdint>
#include <functional>
#include <utility>
#include <variant>
#include <vector>

namespace {

using complex_t = std::complex<double>;
using qsvt_tools::circuit::Circuit;
namespace gates = qsvt_tools::gates;

constexpr double kTol = 1e-12;

void set_qureg_state(Qureg& qureg, Eigen::VectorXcd const& state) {
	std::vector<qcomp> amps(static_cast<std::size_t>(qureg.numAmps),
	                        qcomp{0.0, 0.0});
	for (Eigen::Index idx = 0; idx < state.size(); ++idx) {
		amps[static_cast<std::size_t>(idx)] = state(idx);
	}
	setQuregAmps(qureg, 0, amps);
}

auto qureg_state(Qureg qureg) -> Eigen::VectorXcd {
	auto amps = getQuregAmps(qureg, 0, qureg.numAmps);
	Eigen::VectorXcd state(qureg.numAmps);
	for (Eigen::Index idx = 0; idx < state.size(); ++idx) {
		state(idx) = amps[static_cast<std::size_t>(idx)];
	}
	return state;
}

auto random_state(int num_qubits, std::uint64_t seed) -> Eigen::VectorXcd {
	auto rng = test::support::make_rng64(seed);
	return test::support::normalize(test::support::random_complex_vector(
			static_cast<Eigen::Index>(1ULL << num_qubits), rng));
}

auto embed_control_one(Eigen::VectorXcd const& state) -> Eigen::VectorXcd {
	Eigen::VectorXcd embedded =
			Eigen::VectorXcd::Zero(static_cast<Eigen::Index>(state.size() * 2));
	for (Eigen::Index idx = 0; idx < state.size(); ++idx) {
		embedded(static_cast<Eigen::Index>((static_cast<std::size_t>(idx) << 1U) |
		                                   std::size_t{1})) = state(idx);
	}
	return embedded;
}

auto axis_a() -> Eigen::Vector3d {
	return Eigen::Vector3d{1.0, -2.0, 0.5}.normalized();
}

auto axis_b() -> Eigen::Vector3d {
	return Eigen::Vector3d{-0.75, 0.4, 1.2}.normalized();
}

auto diag_a() -> Eigen::VectorXcd {
	Eigen::VectorXcd diagonal(4);
	diagonal << std::polar(1.0, 0.0), std::polar(1.0, 0.3), std::polar(1.0, -0.7),
			std::polar(1.0, 1.1);
	return diagonal;
}

auto diag_b() -> Eigen::VectorXcd {
	Eigen::VectorXcd diagonal(4);
	diagonal << std::polar(1.0, -0.4), std::polar(1.0, 0.8),
			std::polar(1.0, -1.2), std::polar(1.0, 0.55);
	return diagonal;
}

auto leaf_gates(Circuit const& circuit)
		-> std::vector<std::reference_wrapper<gates::QuantumGate const>> {
	std::vector<std::reference_wrapper<gates::QuantumGate const>> result;
	std::vector<qsvt_tools::circuit::CircuitNodeHandle> stack{
			circuit.root_handle()};
	while (!stack.empty()) {
		auto node = std::move(stack.back());
		stack.pop_back();
		std::visit(
				[&](auto const& value) {
					using value_type = std::remove_cvref_t<decltype(value)>;
					if constexpr (std::same_as<value_type,
			                               qsvt_tools::circuit::GateNode>) {
						result.emplace_back(value.gate);
					} else if constexpr (std::same_as<
																	 value_type,
																	 qsvt_tools::circuit::SequenceNode>) {
						std::ranges::copy(value.children | std::views::reverse,
				                      std::back_inserter(stack));
					} else if constexpr (requires { value.child; }) {
						stack.push_back(value.child);
					}
				},
				node->value);
	}
	return result;
}

void apply_diag_matr_2(Qureg& qureg,
                       std::vector<int> const& controls,
                       int target1,
                       int target2,
                       Eigen::VectorXcd const& diagonal) {
	Eigen::Vector<qcomp, 4> diag = diagonal;
	auto matr = conversion::eigen_to_diagmatr2(diag);
	if (controls.empty()) {
		applyDiagMatr2(qureg, target1, target2, matr);
		return;
	}
	if (controls.size() == 1U) {
		applyControlledDiagMatr2(qureg, controls.front(), target1, target2, matr);
		return;
	}
	applyMultiControlledDiagMatr2(qureg, controls, target1, target2, matr);
}

void require_same_state(Qureg lhs, Qureg rhs, double tol = kTol) {
	REQUIRE(lhs.numAmps == rhs.numAmps);
	REQUIRE_THAT(
			test::support::dense_abs_diffs(qureg_state(lhs), qureg_state(rhs)),
			Catch::Matchers::AllMatch(Catch::Matchers::WithinAbs(0.0, tol)));
}

template <typename... Operations>
auto circuit_of(Operations&&... operations) -> Circuit {
	std::vector<gates::QuantumGate> gates{
			gates::QuantumGate{std::forward<Operations>(operations)}...};
	std::vector<Circuit> leaves;
	leaves.reserve(gates.size());
	for (auto& gate : gates) {
		auto leaf = Circuit::from_gate(std::move(gate));
		if (!leaf) {
			return {};
		}
		leaves.push_back(std::move(*leaf));
	}
	return Circuit::from_sequence(leaves).value_or(Circuit{});
}

auto surface_circuit() -> Circuit {
	return circuit_of(
			gates::PauliYOperation(0), gates::PauliZOperation(1),
			gates::PhaseOperation(2), gates::TGateOperation(3),
			gates::CNOTOperation(4, 0), gates::ControlledPauliXOperation(0, {1, 2}),
			gates::ControlledPauliYOperation(2, {0, 1}),
			gates::ControlledPauliZOperation(3, {1}),
			gates::ControlledHadamardOperation(4, {2}),
			gates::ControlledPhaseOperation(0, {3}),
			gates::ControlledTGateOperation(1, {4}), gates::RotateXOperation(0, 0.21),
			gates::RotateYOperation(1, -0.32), gates::RotateZOperation(2, 0.41),
			gates::RotateAroundAxisOperation(3, -0.29, axis_a()),
			gates::ControlledRotateXOperation(4, {0}, 0.17),
			gates::ControlledRotateYOperation(3, {1, 2}, -0.11),
			gates::ControlledRotateZOperation(2, {4}, 0.07),
			gates::ControlledAxisRotationOperation(1, {0, 3}, 0.23, axis_b()),
			gates::SwapOperation(0, 1), gates::SqrtSwapOperation(2, 3),
			gates::ControlledSwapOperation(1, 4, {0}),
			gates::ControlledSqrtSwapOperation(0, 2, {3, 4}),
			gates::MultiQubitPhaseFlipOperation({1, 3}),
			gates::MultiQubitPhaseShiftOperation({0}, 0.13),
			gates::MultiQubitPhaseShiftOperation({0, 2, 4}, -0.22),
			gates::PhaseGadgetOperation({1, 2, 3}, 0.19),
			gates::ControlledPhaseGadgetOperation({4}, {0, 1, 2}, -0.16),
			gates::PauliStringOperation("XYZ", {0, 1, 2}),
			gates::ControlledPauliStringOperation({4}, "ZZ", {2, 3}),
			gates::PauliGadgetOperation("XZ", {1, 4}, 0.14),
			gates::ControlledPauliGadgetOperation({0, 2}, "YY", {3, 4}, -0.18),
			gates::DiagonalMatrixOperation({0, 1}, diag_a()),
			gates::ControlledDiagonalMatrixOperation({4}, {2, 3}, diag_b()),
			gates::BasisProjectorOperation({0, 4}, {1, 0}));
}

void apply_surface_reference(Qureg& qureg) {
	applyPauliY(qureg, 0);
	applyPauliZ(qureg, 1);
	applyS(qureg, 2);
	applyT(qureg, 3);
	applyControlledPauliX(qureg, 0, 4);
	applyMultiControlledPauliX(qureg, std::vector<int>{1, 2}, 0);
	applyMultiControlledPauliY(qureg, std::vector<int>{0, 1}, 2);
	applyControlledPauliZ(qureg, 1, 3);
	applyControlledHadamard(qureg, 2, 4);
	applyControlledS(qureg, 3, 0);
	applyControlledT(qureg, 4, 1);
	applyRotateX(qureg, 0, 0.21);
	applyRotateY(qureg, 1, -0.32);
	applyRotateZ(qureg, 2, 0.41);
	{
		auto axis = axis_a();
		applyRotateAroundAxis(qureg, 3, -0.29, axis.x(), axis.y(), axis.z());
	}
	applyControlledRotateX(qureg, 0, 4, 0.17);
	applyMultiControlledRotateY(qureg, std::vector<int>{1, 2}, 3, -0.11);
	applyControlledRotateZ(qureg, 4, 2, 0.07);
	{
		auto axis = axis_b();
		applyMultiControlledRotateAroundAxis(qureg, std::vector<int>{0, 3}, 1, 0.23,
		                                     axis.x(), axis.y(), axis.z());
	}
	applySwap(qureg, 0, 1);
	applySqrtSwap(qureg, 2, 3);
	applyControlledSwap(qureg, 0, 1, 4);
	applyMultiControlledSqrtSwap(qureg, std::vector<int>{3, 4}, 0, 2);
	applyTwoQubitPhaseFlip(qureg, 1, 3);
	applyPhaseShift(qureg, 0, 0.13);
	applyMultiQubitPhaseShift(qureg, std::vector<int>{0, 2, 4}, -0.22);
	applyPhaseGadget(qureg, std::vector<int>{1, 2, 3}, 0.19);
	applyControlledPhaseGadget(qureg, 4, std::vector<int>{0, 1, 2}, -0.16);
	applyPauliStr(qureg, getPauliStr("XYZ", std::vector<int>{0, 1, 2}));
	applyControlledPauliStr(qureg, 4, getPauliStr("ZZ", std::vector<int>{2, 3}));
	applyPauliGadget(qureg, getPauliStr("XZ", std::vector<int>{1, 4}), 0.14);
	applyMultiControlledPauliGadget(qureg, std::vector<int>{0, 2},
	                                getPauliStr("YY", std::vector<int>{3, 4}),
	                                -0.18);
	apply_diag_matr_2(qureg, {}, 0, 1, diag_a());
	apply_diag_matr_2(qureg, {4}, 2, 3, diag_b());
	applyMultiQubitProjector(qureg, std::vector<int>{0, 4},
	                         std::vector<int>{1, 0});
}

auto make_controlled_base() -> Circuit {
	return circuit_of(gates::PauliYOperation(0), gates::PauliZOperation(1),
	                  gates::HadamardOperation(2), gates::PhaseOperation(3),
	                  gates::TGateOperation(4), gates::CNOTOperation(4, 2),
	                  gates::RotateXOperation(0, 0.21),
	                  gates::RotateYOperation(1, -0.18),
	                  gates::RotateZOperation(2, 0.33),
	                  gates::RotateAroundAxisOperation(3, -0.27, axis_a()),
	                  gates::SwapOperation(0, 1), gates::SqrtSwapOperation(2, 3),
	                  gates::MultiQubitPhaseFlipOperation({1, 4}),
	                  gates::MultiQubitPhaseShiftOperation({0, 2, 4}, -0.22),
	                  gates::PhaseGadgetOperation({1, 2, 3}, 0.19),
	                  gates::PauliStringOperation("XYZ", {0, 1, 2}),
	                  gates::PauliGadgetOperation("XZ", {3, 4}, -0.18),
	                  gates::DiagonalMatrixOperation({0, 1}, diag_a()));
}

void apply_make_controlled_reference(Qureg& qureg) {
	applyMultiControlledPauliY(qureg, std::vector<int>{0}, 1);
	applyMultiControlledPauliZ(qureg, std::vector<int>{0}, 2);
	applyMultiControlledHadamard(qureg, std::vector<int>{0}, 3);
	applyMultiControlledS(qureg, std::vector<int>{0}, 4);
	applyMultiControlledT(qureg, std::vector<int>{0}, 5);
	applyMultiControlledPauliX(qureg, std::vector<int>{0, 3}, 5);
	applyMultiControlledRotateX(qureg, std::vector<int>{0}, 1, 0.21);
	applyMultiControlledRotateY(qureg, std::vector<int>{0}, 2, -0.18);
	applyMultiControlledRotateZ(qureg, std::vector<int>{0}, 3, 0.33);
	{
		auto axis = axis_a();
		applyMultiControlledRotateAroundAxis(qureg, std::vector<int>{0}, 4, -0.27,
		                                     axis.x(), axis.y(), axis.z());
	}
	applyMultiControlledSwap(qureg, std::vector<int>{0}, 1, 2);
	applyMultiControlledSqrtSwap(qureg, std::vector<int>{0}, 3, 4);
	applyMultiQubitPhaseFlip(qureg, std::vector<int>{0, 2, 5});
	applyMultiQubitPhaseShift(qureg, std::vector<int>{0, 1, 3, 5}, -0.22);
	applyControlledPhaseGadget(qureg, 0, std::vector<int>{2, 3, 4}, 0.19);
	applyControlledPauliStr(qureg, 0,
	                        getPauliStr("XYZ", std::vector<int>{1, 2, 3}));
	applyControlledPauliGadget(qureg, 0,
	                           getPauliStr("XZ", std::vector<int>{4, 5}), -0.18);
	apply_diag_matr_2(qureg, {0}, 1, 2, diag_a());
}

TEST_CASE("Circuit helper surface stores typed gate operations",
          "[unit][gates][surface]") {
	auto circuit = surface_circuit();

	auto const ops = leaf_gates(circuit);
	REQUIRE(ops.size() == 35U);
	CHECK(std::holds_alternative<gates::PauliYOperation>(ops[0].get()));
	CHECK(std::holds_alternative<gates::PauliZOperation>(ops[1].get()));
	CHECK(std::holds_alternative<gates::PhaseOperation>(ops[2].get()));
	CHECK(std::holds_alternative<gates::TGateOperation>(ops[3].get()));
	CHECK(std::holds_alternative<gates::CNOTOperation>(ops[4].get()));
	CHECK(std::holds_alternative<gates::ControlledPauliXOperation>(ops[5].get()));
	CHECK(std::holds_alternative<gates::ControlledPauliYOperation>(ops[6].get()));
	CHECK(std::holds_alternative<gates::ControlledPauliZOperation>(ops[7].get()));
	CHECK(
			std::holds_alternative<gates::ControlledHadamardOperation>(ops[8].get()));
	CHECK(std::holds_alternative<gates::ControlledPhaseOperation>(ops[9].get()));
	CHECK(std::holds_alternative<gates::ControlledTGateOperation>(ops[10].get()));
	CHECK(std::holds_alternative<gates::RotateXOperation>(ops[11].get()));
	CHECK(std::holds_alternative<gates::RotateYOperation>(ops[12].get()));
	CHECK(std::holds_alternative<gates::RotateZOperation>(ops[13].get()));
	CHECK(
			std::holds_alternative<gates::RotateAroundAxisOperation>(ops[14].get()));
	CHECK(
			std::holds_alternative<gates::ControlledRotateXOperation>(ops[15].get()));
	CHECK(
			std::holds_alternative<gates::ControlledRotateYOperation>(ops[16].get()));
	CHECK(
			std::holds_alternative<gates::ControlledRotateZOperation>(ops[17].get()));
	CHECK(std::holds_alternative<gates::ControlledAxisRotationOperation>(
			ops[18].get()));
	CHECK(std::holds_alternative<gates::SwapOperation>(ops[19].get()));
	CHECK(std::holds_alternative<gates::SqrtSwapOperation>(ops[20].get()));
	CHECK(std::holds_alternative<gates::ControlledSwapOperation>(ops[21].get()));
	CHECK(std::holds_alternative<gates::ControlledSqrtSwapOperation>(
			ops[22].get()));
	CHECK(std::holds_alternative<gates::MultiQubitPhaseFlipOperation>(
			ops[23].get()));
	CHECK(std::holds_alternative<gates::MultiQubitPhaseShiftOperation>(
			ops[24].get()));
	CHECK(std::holds_alternative<gates::MultiQubitPhaseShiftOperation>(
			ops[25].get()));
	CHECK(std::holds_alternative<gates::PhaseGadgetOperation>(ops[26].get()));
	CHECK(std::holds_alternative<gates::ControlledPhaseGadgetOperation>(
			ops[27].get()));
	CHECK(std::holds_alternative<gates::PauliStringOperation>(ops[28].get()));
	CHECK(std::holds_alternative<gates::ControlledPauliStringOperation>(
			ops[29].get()));
	CHECK(std::holds_alternative<gates::PauliGadgetOperation>(ops[30].get()));
	CHECK(std::holds_alternative<gates::ControlledPauliGadgetOperation>(
			ops[31].get()));
	CHECK(std::holds_alternative<gates::DiagonalMatrixOperation>(ops[32].get()));
	CHECK(std::holds_alternative<gates::ControlledDiagonalMatrixOperation>(
			ops[33].get()));
	CHECK(std::holds_alternative<gates::BasisProjectorOperation>(ops[34].get()));
}

TEST_CASE("State-list gate descriptions diagnose mismatched state counts",
          "[unit][gates][to-string]") {
	auto valid = gates::BasisProjectorOperation({0, 2}, {1, 0});
	CHECK(valid.to_string() == "Project [q0=1, q2=0]");

	auto mismatched = gates::BasisProjectorOperation({0, 2}, {1});
	CHECK(mismatched.to_string() ==
	      "Project [q0=1, q2=<missing>; mismatch qubits=2 states=1]");

	auto extra_state = gates::BasisProjectorOperation({0}, {1, 0});
	CHECK(extra_state.to_string() ==
	      "Project [q0=1; mismatch qubits=1 states=2]");
}

TEST_CASE("Expanded gate surface matches direct QuEST primitives",
          "[integration][gates][apply]") {
	auto const state = random_state(5, 4242U);

	Qureg actual = createQureg(5);
	Qureg expected = createQureg(5);
	set_qureg_state(actual, state);
	set_qureg_state(expected, state);

	auto circuit = surface_circuit();
	circuit.apply(actual);
	apply_surface_reference(expected);

	require_same_state(actual, expected);

	destroyQureg(actual);
	destroyQureg(expected);
}

TEST_CASE("make_controlled lifts new gate families correctly",
          "[integration][gates][controlled]") {
	auto base = make_controlled_base();
	auto controlled = base.shifted(1).controlled({0}, {1});
	REQUIRE(controlled.has_value());

	auto const state = embed_control_one(random_state(5, 1337U));

	Qureg actual = createQureg(6);
	Qureg expected = createQureg(6);
	set_qureg_state(actual, state);
	set_qureg_state(expected, state);

	controlled->apply(actual);
	apply_make_controlled_reference(expected);

	require_same_state(actual, expected);

	destroyQureg(actual);
	destroyQureg(expected);
}

TEST_CASE("Circuit append and shifted compose reusable subcircuits",
          "[integration][gates][composition]") {
	auto const state = random_state(4, 20260506U);

	Qureg actual = createQureg(4);
	Qureg expected = createQureg(4);
	set_qureg_state(actual, state);
	set_qureg_state(expected, state);

	auto subcircuit =
			circuit_of(gates::PauliXOperation(0), gates::CNOTOperation(1, 0));
	auto hadamard = circuit_of(gates::HadamardOperation(3));
	auto circuit =
			Circuit::from_sequence(std::array{hadamard, subcircuit.shifted(1)})
					.value();
	circuit.apply(actual);

	applyHadamard(expected, 3);
	applyPauliX(expected, 1);
	applyControlledPauliX(expected, 1, 2);

	require_same_state(actual, expected);

	destroyQureg(actual);
	destroyQureg(expected);
}

TEST_CASE("Circuit controlled supports arbitrary control states",
          "[integration][gates][composition]") {
	auto const state = random_state(3, 20260507U);

	Qureg actual = createQureg(3);
	Qureg expected = createQureg(3);
	set_qureg_state(actual, state);
	set_qureg_state(expected, state);

	auto base = circuit_of(gates::PauliXOperation(0));
	auto controlled = base.controlled({2}, {0});
	REQUIRE(controlled);
	controlled->apply(actual);

	applyPauliX(expected, 2);
	applyControlledPauliX(expected, 2, 0);
	applyPauliX(expected, 2);

	require_same_state(actual, expected);

	destroyQureg(actual);
	destroyQureg(expected);
}

TEST_CASE("Projector operations match direct QuEST projection",
          "[integration][gates][projector]") {
	SECTION("Basis projector") {
		auto const state = random_state(3, 8080U);
		Qureg actual = createQureg(3);
		Qureg expected = createQureg(3);
		set_qureg_state(actual, state);
		set_qureg_state(expected, state);

		auto circuit = circuit_of(gates::BasisProjectorOperation({0, 2}, {1, 0}));
		circuit.apply(actual);
		applyMultiQubitProjector(expected, std::vector<int>{0, 2},
		                         std::vector<int>{1, 0});

		require_same_state(actual, expected);

		destroyQureg(actual);
		destroyQureg(expected);
	}

	SECTION("Logical subspace projector") {
		auto const state = random_state(3, 9090U);
		Qureg actual = createQureg(3);
		Qureg expected = createQureg(3);
		set_qureg_state(actual, state);
		set_qureg_state(expected, state);

		Eigen::MatrixXcd isometry(2, 1);
		isometry << complex_t{1.0, 0.0}, complex_t{0.0, 0.0};

		auto circuit = Circuit::from_gate(gates::LogicalSubspaceProjectorOperation(
				std::vector<int>{0}, std::vector<int>{1}, std::vector<int>{1},
				isometry));
		REQUIRE(circuit);
		circuit->apply(actual);

		applyQubitProjector(expected, 0, 1);
		Eigen::Matrix2cd projector = Eigen::Matrix2cd::Zero();
		projector(0, 0) = 1.0;
		auto projector_matr = conversion::eigen_to_compmatr(projector);
		leftapplyCompMatr(expected, std::vector<int>{1}, projector_matr);
		destroyCompMatr(projector_matr);

		require_same_state(actual, expected);
		REQUIRE_THAT(std::abs(calcTotalProb(actual) - calcTotalProb(expected)),
		             Catch::Matchers::WithinAbs(0.0, kTol));

		destroyQureg(actual);
		destroyQureg(expected);
	}
}

}  // namespace

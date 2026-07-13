#include "circuit.hpp"

#include <array>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <complex>
#include <limits>
#include <memory>
#include <variant>

namespace {

using qsvt_tools::circuit::AdjointNode;
using qsvt_tools::circuit::Circuit;
using qsvt_tools::circuit::ControlledNode;
using qsvt_tools::circuit::GateNode;
using qsvt_tools::circuit::SequenceNode;
using qsvt_tools::circuit::ShiftedNode;

auto dense_oracle() -> Eigen::MatrixXcd {
	return (Eigen::Matrix2cd{} << std::complex<double>{0.0, 0.0},
	        std::complex<double>{1.0, 0.0}, std::complex<double>{1.0, 0.0},
	        std::complex<double>{0.0, 0.0})
	    .finished();
}

}  // namespace

TEST_CASE("immutable circuit nodes share dense payload identity",
          "[unit][circuit][dag][storage]") {
	auto payload = qsvt_tools::circuit::make_matrix_payload(dense_oracle());
	REQUIRE(payload);

	auto oracle =
			Circuit::from_gate(qsvt_tools::gates::StateControlledUnitaryOperation(
					{}, {}, {0}, *payload));
	REQUIRE(oracle);
	auto sequence =
			Circuit::from_sequence(std::array{*oracle, *oracle, oracle->adjoint()});
	REQUIRE(sequence);

	auto const initial = sequence->storage_stats();
	CHECK(initial.logical_operation_count == 3U);
	CHECK(initial.unique_dense_payload_count == 1U);
	CHECK(initial.unique_dense_payload_bytes ==
	      4U * sizeof(std::complex<double>));
	CHECK(std::holds_alternative<SequenceNode>(sequence->node().value));

	auto controlled = sequence->controlled({3}, {0});
	REQUIRE(controlled);
	auto transformed = controlled->shifted(2).adjoint();
	auto const transformed_stats = transformed.storage_stats();
	CHECK(transformed_stats.unique_dense_payload_count == 1U);
	CHECK(transformed_stats.unique_dense_payload_bytes ==
	      initial.unique_dense_payload_bytes);
	CHECK(transformed_stats.logical_operation_count == 3U);
	CHECK(std::holds_alternative<AdjointNode>(transformed.node().value));

	auto const& adjoint = std::get<AdjointNode>(transformed.node().value);
	REQUIRE(adjoint.child);
	CHECK(std::holds_alternative<ShiftedNode>(adjoint.child->value));
	auto const& shifted = std::get<ShiftedNode>(adjoint.child->value);
	REQUIRE(shifted.child);
	CHECK(std::holds_alternative<ControlledNode>(shifted.child->value));

	Circuit const copied = transformed;
	CHECK(copied.root_handle() == transformed.root_handle());
	CHECK(copied.storage_stats().unique_dense_payload_count == 1U);
}

TEST_CASE("immutable circuit construction rejects malformed controls",
          "[unit][circuit][dag][validation]") {
	auto gate = Circuit::from_gate(qsvt_tools::gates::PauliXOperation{0});
	REQUIRE(gate);
	auto controlled = gate->controlled({1, 2}, {1});
	REQUIRE_FALSE(controlled);
	CHECK(controlled.error() ==
	      qsvt_tools::circuit::CircuitBuildError::MismatchedControlState);
}

TEST_CASE("immutable controls cannot alias child qubits",
          "[unit][circuit][dag][validation]") {
	auto gate = Circuit::from_gate(qsvt_tools::gates::PauliXOperation{0});
	REQUIRE(gate);
	auto controlled = gate->controlled({0}, {1});
	REQUIRE_FALSE(controlled);
	CHECK(controlled.error() ==
	      qsvt_tools::circuit::CircuitBuildError::OverlappingControlsAndTargets);
}

TEST_CASE("immutable circuit validates dense gates at construction",
          "[unit][circuit][dag][validation]") {
	Eigen::Matrix2cd non_unitary = Eigen::Matrix2cd::Identity();
	non_unitary(0, 0) = 2.0;
	auto payload = qsvt_tools::circuit::make_matrix_payload(non_unitary);
	REQUIRE(payload);

	auto invalid =
			Circuit::from_gate(qsvt_tools::gates::StateControlledUnitaryOperation(
					{}, {}, {0}, *payload));
	REQUIRE_FALSE(invalid);
	CHECK(invalid.error() ==
	      qsvt_tools::circuit::CircuitBuildError::NonUnitaryMatrix);

	auto overlap =
			Circuit::from_gate(qsvt_tools::gates::StateControlledUnitaryOperation(
					{0}, {1}, {0},
					*qsvt_tools::circuit::make_matrix_payload(dense_oracle())));
	REQUIRE_FALSE(overlap);
	CHECK(overlap.error() ==
	      qsvt_tools::circuit::CircuitBuildError::OverlappingControlsAndTargets);
}

TEST_CASE("native dense matrices compile once per payload orientation",
          "[integration][circuit][dag][cache]") {
	auto payload = qsvt_tools::circuit::make_matrix_payload(dense_oracle());
	REQUIRE(payload);
	auto oracle =
			Circuit::from_gate(qsvt_tools::gates::StateControlledUnitaryOperation(
					{}, {}, {0}, *payload));
	REQUIRE(oracle);
	auto sequence = Circuit::from_sequence(
			std::array{*oracle, *oracle, oracle->adjoint(), oracle->adjoint()});
	REQUIRE(sequence);

	Qureg qureg = createQureg(1);
	initZeroState(qureg);
	auto const stats = sequence->apply_with_stats(qureg);
	CHECK(stats.native_matrix_compilations == 2U);
	CHECK(stats.native_matrix_cache_hits == 2U);
	destroyQureg(qureg);
}

TEST_CASE("structural projector descriptors are validated",
          "[unit][circuit][dag][projector][validation]") {
	using qsvt_tools::circuit::CoordinateProjector;
	using qsvt_tools::circuit::DenseProjector;
	using qsvt_tools::circuit::IsometryProjector;
	using qsvt_tools::circuit::MatrixPayload;
	using qsvt_tools::circuit::ProjectorDescriptor;

	auto descriptor = [](auto value) {
		return std::make_shared<ProjectorDescriptor const>(
				ProjectorDescriptor{std::move(value)});
	};
	auto invalid_coordinate =
			Circuit::from_gate(qsvt_tools::gates::ProjectorReflectionOperation(
					{0, 1}, descriptor(CoordinateProjector{.dimension = 4,
	                                               .basis_indices = {0, 4}})));
	REQUIRE_FALSE(invalid_coordinate);
	CHECK(invalid_coordinate.error() ==
	      qsvt_tools::circuit::CircuitBuildError::InvalidProjector);

	auto invalid_isometry_payload = std::make_shared<MatrixPayload const>(
			MatrixPayload{Eigen::MatrixXcd::Ones(4, 1)});
	auto invalid_isometry =
			Circuit::from_gate(qsvt_tools::gates::ProjectorReflectionOperation(
					{0, 1}, descriptor(IsometryProjector{invalid_isometry_payload})));
	REQUIRE_FALSE(invalid_isometry);
	CHECK(invalid_isometry.error() ==
	      qsvt_tools::circuit::CircuitBuildError::InvalidProjector);

	Eigen::Matrix2cd non_projector;
	non_projector << 1.0, 1.0, 0.0, 0.0;
	auto dense_payload =
			std::make_shared<MatrixPayload const>(MatrixPayload{non_projector});
	auto invalid_dense =
			Circuit::from_gate(qsvt_tools::gates::ProjectorReflectionOperation(
					{0}, descriptor(DenseProjector{dense_payload})));
	REQUIRE_FALSE(invalid_dense);
	CHECK(invalid_dense.error() ==
	      qsvt_tools::circuit::CircuitBuildError::InvalidProjector);

	auto nonfinite_phase =
			Circuit::from_gate(qsvt_tools::gates::ProjectorPhaseOperation(
					{0},
					descriptor(CoordinateProjector{.dimension = 2, .basis_indices = {0}}),
					std::numeric_limits<double>::quiet_NaN()));
	REQUIRE_FALSE(nonfinite_phase);
	CHECK(nonfinite_phase.error() ==
	      qsvt_tools::circuit::CircuitBuildError::InvalidProjector);
}

TEST_CASE("structured projectors share payloads and one bounded scratch matrix",
          "[integration][circuit][dag][projector][storage]") {
	using qsvt_tools::circuit::IsometryProjector;
	using qsvt_tools::circuit::MatrixPayload;
	using qsvt_tools::circuit::ProjectorDescriptor;
	Eigen::MatrixXcd isometry = Eigen::MatrixXcd::Zero(4, 1);
	isometry(0, 0) = 1.0 / std::sqrt(2.0);
	isometry(1, 0) = 1.0 / std::sqrt(2.0);
	auto payload =
			std::make_shared<MatrixPayload const>(MatrixPayload{std::move(isometry)});
	auto descriptor = std::make_shared<ProjectorDescriptor const>(
			ProjectorDescriptor{IsometryProjector{payload}});
	auto phase = Circuit::from_gate(
			qsvt_tools::gates::ProjectorPhaseOperation({0, 1}, descriptor, 0.23));
	auto reflection = Circuit::from_gate(
			qsvt_tools::gates::ProjectorReflectionOperation({0, 1}, descriptor));
	REQUIRE(phase);
	REQUIRE(reflection);
	auto sequence =
			Circuit::from_sequence(std::array{*phase, *reflection, phase->adjoint()});
	REQUIRE(sequence);
	auto const storage = sequence->storage_stats();
	CHECK(storage.unique_dense_payload_count == 1U);
	CHECK(storage.unique_dense_payload_bytes ==
	      4U * sizeof(std::complex<double>));

	Qureg qureg = createQureg(2);
	initPlusState(qureg);
	auto const execution = sequence->apply_with_stats(qureg);
	CHECK(execution.scratch_allocations == 1U);
	CHECK(execution.peak_scratch_bytes == 16U * sizeof(qcomp));
	destroyQureg(qureg);
}

TEST_CASE("coordinate projectors materialize no dense payload",
          "[unit][circuit][dag][projector][storage]") {
	using qsvt_tools::circuit::CoordinateProjector;
	using qsvt_tools::circuit::ProjectorDescriptor;
	auto descriptor =
			std::make_shared<ProjectorDescriptor const>(ProjectorDescriptor{
					CoordinateProjector{.dimension = 4, .basis_indices = {0, 2}}});
	auto phase = Circuit::from_gate(
			qsvt_tools::gates::ProjectorPhaseOperation({0, 1}, descriptor, -0.41));
	REQUIRE(phase);
	CHECK(phase->storage_stats().unique_dense_payload_count == 0U);
	CHECK(phase->storage_stats().unique_dense_payload_bytes == 0U);
}

TEST_CASE("adjoint nodes invert parameterized unitary gates",
          "[integration][circuit][dag][adjoint]") {
	auto make_gate = [](qsvt_tools::gates::QuantumGate gate) {
		return Circuit::from_gate(std::move(gate)).value();
	};
	auto circuit = Circuit::from_sequence(std::array{
			make_gate(qsvt_tools::gates::RGateOperation(0, 0.23, -0.41, 0.17)),
			make_gate(qsvt_tools::gates::PhaseOperation(0)),
			make_gate(qsvt_tools::gates::TGateOperation(0)),
			make_gate(qsvt_tools::gates::RotateXOperation(0, 0.31)),
			make_gate(qsvt_tools::gates::RotateYOperation(0, -0.22)),
			make_gate(qsvt_tools::gates::RotateZOperation(0, 0.19)),
	});
	REQUIRE(circuit);

	Qureg qureg = createQureg(1);
	initPlusState(qureg);
	auto const before = getQuregAmps(qureg, 0, qureg.numAmps);
	circuit->apply(qureg);
	circuit->adjoint().apply(qureg);
	auto const after = getQuregAmps(qureg, 0, qureg.numAmps);
	REQUIRE(after.size() == before.size());
	for (std::size_t index = 0; index < before.size(); ++index) {
		CHECK(std::abs(std::complex<double>{after[index]} -
		               std::complex<double>{before[index]}) < 1e-12);
	}
	destroyQureg(qureg);
}

TEST_CASE("adjoint nodes invert native square-root swap gates",
          "[integration][circuit][dag][adjoint]") {
	auto sqrt_swap =
			Circuit::from_gate(qsvt_tools::gates::SqrtSwapOperation(0, 1));
	auto controlled_sqrt_swap = Circuit::from_gate(
			qsvt_tools::gates::ControlledSqrtSwapOperation(0, 1, {2}));
	REQUIRE(sqrt_swap);
	REQUIRE(controlled_sqrt_swap);
	auto circuit =
			Circuit::from_sequence(std::array{*sqrt_swap, *controlled_sqrt_swap});
	REQUIRE(circuit);

	Qureg qureg = createQureg(3);
	initZeroState(qureg);
	applyPauliX(qureg, 0);
	applyPauliX(qureg, 2);
	auto const before = getQuregAmps(qureg, 0, qureg.numAmps);
	circuit->apply(qureg);
	circuit->adjoint().apply(qureg);
	auto const after = getQuregAmps(qureg, 0, qureg.numAmps);
	REQUIRE(after.size() == before.size());
	for (std::size_t index = 0; index < before.size(); ++index) {
		CHECK(std::abs(std::complex<double>{after[index]} -
		               std::complex<double>{before[index]}) < 1e-12);
	}
	destroyQureg(qureg);
}

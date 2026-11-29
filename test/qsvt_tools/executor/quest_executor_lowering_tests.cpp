#include <backend/quest/detail/instruction.hpp>
#include <backend/quest/detail/lowering.hpp>
#include <backend/quest/detail/structured_scratch.hpp>
#include <backend/quest/detail/validation.hpp>

#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <circuit/inspection.hpp>
#include <circuit/payloads.hpp>
#include <circuit/recording.hpp>
#include <circuit/values.hpp>
#include <gates/gates.hpp>
#include <gates/registry.hpp>

#include <catch2/catch_test_macros.hpp>

#include <Eigen/Core>

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace qsvt_tools::backend::quest::detail {
namespace {

using circuit::Control;
using circuit::Controls;
using circuit::Qubit;
using circuit::QubitOffset;
using circuit::Radians;
using circuit::RegisterShape;
using gates::DenseUnitary;
using gates::Orientation;
using gates::RotateX;
using gates::SqrtSwap;

struct GateSample {
	gates::Gate gate;
	std::vector<PreparedPayloadHandle> payloads;
};

template <class T>
auto operand_slice(std::vector<T> const& values, Slice32 slice)
		-> std::span<T const> {
	return std::span<T const>{values}.subspan(slice.offset, slice.count);
}

auto make_controls(std::initializer_list<Control> values) -> Controls {
	return Controls::make(std::vector<Control>{values}).value();
}

auto explicit_gate_samples() -> std::vector<GateSample> {
	auto isometry_value = Eigen::MatrixXcd{4, 2};
	isometry_value.setZero();
	isometry_value(0, 0) = 1.0;
	isometry_value(1, 1) = 1.0;
	auto isometry = circuit::make_isometry(std::move(isometry_value));
	auto pauli = circuit::make_pauli_word("XY");
	auto diagonal = circuit::make_diagonal(Eigen::VectorXcd::Ones(4));
	auto unitary = circuit::make_unitary(Eigen::MatrixXcd::Identity(4, 4));
	REQUIRE(isometry);
	REQUIRE(pauli);
	REQUIRE(diagonal);
	REQUIRE(unitary);
	auto projector =
			circuit::make_projector(circuit::IsometryProjector{*isometry});
	REQUIRE(projector);

	return {
			{gates::GQSVTRotation{Qubit{2U}, Radians{0.11}, Radians{0.22},
	                          Radians{0.33}},
	     {}},
			{gates::PauliX{Qubit{1U}}, {}},
			{gates::PauliY{Qubit{2U}}, {}},
			{gates::PauliZ{Qubit{3U}}, {}},
			{gates::Hadamard{Qubit{0U}}, {}},
			{gates::Phase{Qubit{1U}}, {}},
			{gates::TGate{Qubit{2U}}, {}},
			{gates::RotateX{Qubit{3U}, Radians{0.41}}, {}},
			{gates::RotateY{Qubit{2U}, Radians{0.42}}, {}},
			{gates::RotateZ{Qubit{1U}, Radians{0.43}}, {}},
			{gates::AxisRotation{Qubit{0U}, Radians{0.44}, Eigen::Vector3d::UnitX()},
	     {}},
			{gates::Swap{Qubit{3U}, Qubit{1U}}, {}},
			{gates::SqrtSwap{Qubit{2U}, Qubit{0U}}, {}},
			{gates::MultiQubitPhaseFlip{{Qubit{3U}, Qubit{1U}}}, {}},
			{gates::MultiQubitPhaseShift{{Qubit{2U}, Qubit{0U}}, Radians{0.51}}, {}},
			{gates::PhaseGadget{{Qubit{3U}, Qubit{0U}}, Radians{0.52}}, {}},
			{gates::PauliString{{Qubit{2U}, Qubit{1U}}, *pauli}, {*pauli}},
			{gates::PauliGadget{{Qubit{3U}, Qubit{1U}}, *pauli, Radians{0.53}},
	     {*pauli}},
			{gates::DiagonalUnitary{{Qubit{2U}, Qubit{0U}}, *diagonal}, {*diagonal}},
			{gates::DenseUnitary{{Qubit{3U}, Qubit{1U}}, *unitary}, {*unitary}},
			{gates::ProjectorPhase{{Qubit{2U}, Qubit{0U}}, *projector, Radians{0.54}},
	     {*projector, *isometry}},
			{gates::ProjectorReflection{{Qubit{3U}, Qubit{0U}}, *projector},
	     {*projector, *isometry}},
	};
}

TEST_CASE(
		"Lowering matches recording through wrappers and preserves target order",
		"[quest_executor][lowering][behavior]") {
	auto asymmetric = Eigen::MatrixXcd{Eigen::MatrixXcd::Zero(4, 4)};
	asymmetric(1, 0) = 1.0;
	asymmetric(3, 1) = 1.0;
	asymmetric(0, 2) = 1.0;
	asymmetric(2, 3) = 1.0;
	auto payload = circuit::make_unitary(std::move(asymmetric));
	REQUIRE(payload);

	auto frozen = circuit::freeze(
			circuit::sequence(
					circuit::shift(
							circuit::control(circuit::gate(RotateX{Qubit{0U}, Radians{0.25}}),
	                             make_controls({Control{Qubit{1U}, false}})),
							QubitOffset{2}),
					circuit::adjoint(circuit::gate(SqrtSwap{Qubit{4U}, Qubit{1U}})),
					circuit::gate(DenseUnitary{{Qubit{3U}, Qubit{0U}}, *payload})),
			RegisterShape{5U});
	REQUIRE(frozen);
	auto recorded = circuit::record(*frozen);
	REQUIRE(recorded);

	auto lowered = lower_program(*frozen);
	REQUIRE(lowered);
	CHECK(lowered->required_qubits == circuit::required_qubits(*frozen));
	REQUIRE(lowered->instructions.size() == recorded->instructions().size());
	for (std::size_t index = 0; index < lowered->instructions.size(); ++index) {
		auto const& actual = lowered->instructions[index];
		auto const& expected = recorded->instructions()[index];
		CHECK(circuit::detail::runtime_gate_name(actual.gate_ordinal) ==
		      expected.gate);
		CHECK(actual.orientation == expected.orientation);
		CHECK(std::ranges::equal(operand_slice(lowered->targets, actual.targets),
		                         expected.targets));
		CHECK(std::ranges::equal(operand_slice(lowered->controls, actual.controls),
		                         expected.controls));
		CHECK(std::ranges::equal(operand_slice(lowered->scalars, actual.scalars),
		                         expected.scalars));
		CHECK(actual.payloads.count == expected.payload_keys.size());
	}

	auto const& dense = lowered->instructions.back();
	CHECK(std::ranges::equal(operand_slice(lowered->targets, dense.targets),
	                         std::array{Qubit{3U}, Qubit{0U}}));
	REQUIRE(dense.payloads.count == 1U);
	auto const retained =
			operand_slice(lowered->payloads, dense.payloads).front();
	REQUIRE(std::holds_alternative<circuit::UnitaryHandle>(retained));
	CHECK(std::get<circuit::UnitaryHandle>(retained) == *payload);
}

TEST_CASE("Registered gates lower consistently with recording",
          "[quest_executor][lowering][registry]") {
	STATIC_REQUIRE(lowering_covers_registry);
	STATIC_REQUIRE(std::same_as<lowering_gate_registry, gates::gate_registry>);
	STATIC_REQUIRE(std::same_as<boost::mp11::mp_unique<lowering_gate_registry>,
	                            lowering_gate_registry>);
	auto const samples = explicit_gate_samples();
	auto fingerprint = circuit::capture_numeric_environment();
	REQUIRE(fingerprint);
	REQUIRE(samples.size() == boost::mp11::mp_size<gates::gate_registry>::value);
	for (auto const& sample : samples) {
		std::visit(
				[&](auto const& gate_value) {
					auto frozen =
							circuit::freeze(circuit::gate(gate_value), RegisterShape{4U});
					REQUIRE(frozen);
					auto recorded = circuit::record(*frozen);
					auto lowered = lower_program(*frozen);
					REQUIRE(recorded);
					REQUIRE(lowered);
					auto validated = validate_lowered_program(*lowered, *fingerprint);
					REQUIRE(validated);
					REQUIRE(recorded->instructions().size() == 1U);
					REQUIRE(lowered->instructions.size() == 1U);
					auto const& actual = lowered->instructions.front();
					auto const& expected = recorded->instructions().front();
					CHECK(actual.gate_ordinal == sample.gate.index());
					CHECK(circuit::detail::runtime_gate_name(actual.gate_ordinal) ==
			          expected.gate);
					CHECK(actual.orientation == expected.orientation);
					CHECK(std::ranges::equal(
							operand_slice(lowered->targets, actual.targets),
							expected.targets));
					CHECK(std::ranges::equal(
							operand_slice(lowered->controls, actual.controls),
							expected.controls));
					CHECK(std::ranges::equal(
							operand_slice(lowered->scalars, actual.scalars),
							expected.scalars));
					CHECK(std::ranges::equal(
							operand_slice(lowered->payloads, actual.payloads),
							sample.payloads));
				},
				sample.gate);
	}
}

TEST_CASE("Projector decoding accepts locally pooled descriptors",
          "[quest_executor][lowering][projector][content_identity]") {
	auto const check_accepted = [](auto const& first, auto const& second) {
		auto first_projector = circuit::make_projector(first);
		auto second_projector = circuit::make_projector(second);
		REQUIRE(first_projector);
		REQUIRE(second_projector);
		auto frozen = circuit::freeze(
				circuit::sequence(circuit::gate(gates::ProjectorReflection{
															{Qubit{0U}}, *first_projector}),
		                      circuit::gate(gates::ProjectorReflection{
															{Qubit{0U}}, *second_projector})),
				RegisterShape{1U});
		REQUIRE(frozen);
		auto lowered = lower_program(*frozen);
		REQUIRE(lowered);
		REQUIRE(decode_projector(*lowered, 0U));
		REQUIRE(decode_projector(*lowered, 1U));
	};

	SECTION("isometry projector") {
		auto first_value = Eigen::MatrixXcd::Zero(2, 1).eval();
		first_value(0, 0) = 1.0;
		auto second_value = first_value;
		auto first = circuit::make_isometry(std::move(first_value));
		auto second = circuit::make_isometry(std::move(second_value));
		REQUIRE(first);
		REQUIRE(second);
		REQUIRE(first->get() != second->get());
		check_accepted(circuit::IsometryProjector{*first},
		               circuit::IsometryProjector{*second});
	}

	SECTION("dense projector") {
		auto first = circuit::make_dense_projector(Eigen::Matrix2cd::Identity());
		auto second = circuit::make_dense_projector(Eigen::Matrix2cd::Identity());
		REQUIRE(first);
		REQUIRE(second);
		REQUIRE(first->get() != second->get());
		check_accepted(circuit::DenseProjector{*first},
		               circuit::DenseProjector{*second});
	}
}

}  // namespace
}  // namespace qsvt_tools::backend::quest::detail

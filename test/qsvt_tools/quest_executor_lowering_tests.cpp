#include <backend/quest/detail/instruction.hpp>
#include <backend/quest/detail/lowering.hpp>
#include <backend/quest/detail/structured_scratch.hpp>
#include <backend/quest/detail/validation.hpp>
#include <circuit/stats_test_fixture.hpp>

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

auto traversal_context(circuit::detail::ExecutionFailure const& error)
		-> std::vector<std::int64_t> {
	if (error.context_size > error.context.size()) {
		return {};
	}
	return {error.context.begin(), error.context.begin() + error.context_size};
}

void check_traversal_error(LoweringError const& error,
                           circuit::detail::ExecutionFailureCode code,
                           circuit::detail::SemanticFailure semantic,
                           std::optional<std::size_t> instruction,
                           std::string_view gate,
                           std::vector<std::int64_t> context) {
	REQUIRE(std::holds_alternative<TraversalLoweringError>(error));
	auto const& actual = std::get<TraversalLoweringError>(error);
	CHECK(actual.code == code);
	CHECK(actual.semantic.code == semantic.code);
	CHECK(actual.semantic.field == semantic.field);
	CHECK(actual.semantic.value == semantic.value);
	CHECK(actual.logical_instruction == instruction);
	CHECK(actual.gate == gate);
	CHECK(actual.context_size == context.size());
	CHECK(traversal_context(actual) == context);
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

TEST_CASE(
		"Lowered programs retain strong payload handles without graph storage",
		"[quest_executor][lowering][payload][lifetime]") {
	auto lowered = std::optional<LoweredProgram>{};
	auto weak = std::weak_ptr<circuit::UnitaryPayload const>{};
	{
		auto payload = circuit::make_unitary(Eigen::Matrix2cd::Identity()).value();
		weak = payload;
		auto frozen = circuit::freeze(
				circuit::sequence(circuit::gate(DenseUnitary{{Qubit{0U}}, payload}),
		                      circuit::gate(DenseUnitary{{Qubit{1U}}, payload})),
				RegisterShape{2U});
		REQUIRE(frozen);
		payload.reset();
		REQUIRE_FALSE(weak.expired());
		auto result = lower_program(*frozen);
		REQUIRE(result);
		lowered.emplace(std::move(*result));
	}
	REQUIRE_FALSE(weak.expired());
	REQUIRE(lowered);
	REQUIRE(lowered->payloads.size() == 2U);
	CHECK(std::get<circuit::UnitaryHandle>(lowered->payloads[0]) ==
	      std::get<circuit::UnitaryHandle>(lowered->payloads[1]));
	lowered.reset();
	CHECK(weak.expired());
}

TEST_CASE("Lowering retains every traversal failure field without remapping",
          "[quest_executor][lowering][error]") {
	using circuit::detail::ExecutionFailureCode;
	using circuit::detail::SemanticFailure;
	using circuit::detail::SemanticFailureCode;
	using circuit::detail::SemanticField;
	using Malformed = circuit::detail::testing::RecordingMalformedGraph;
	struct Expectation {
		Malformed malformed;
		ExecutionFailureCode code;
		SemanticFailure semantic;
		std::optional<std::size_t> instruction;
		std::string_view gate;
		std::vector<std::int64_t> context;
	};
	auto const cases = std::vector<Expectation>{
			{Malformed::null_segment,
	     ExecutionFailureCode::semantic,
	     {.code = SemanticFailureCode::null_segment},
	     {},
	     {},
	     {}},
			{Malformed::invalid_root,
	     ExecutionFailureCode::semantic,
	     {.code = SemanticFailureCode::invalid_root, .value = 1U},
	     {},
	     {},
	     {}},
			{Malformed::invalid_node,
	     ExecutionFailureCode::semantic,
	     {.code = SemanticFailureCode::invalid_node, .value = 1U},
	     {},
	     {},
	     {}},
			{Malformed::invalid_import_slot,
	     ExecutionFailureCode::semantic,
	     {.code = SemanticFailureCode::invalid_import_slot, .value = 2U},
	     {},
	     {},
	     {}},
			{Malformed::null_import,
	     ExecutionFailureCode::semantic,
	     {.code = SemanticFailureCode::null_segment, .value = 1U},
	     {},
	     {},
	     {}},
			{Malformed::invalid_node_kind,
	     ExecutionFailureCode::semantic,
	     {.code = SemanticFailureCode::invalid_node_kind, .value = 255U},
	     {},
	     {},
	     {}},
			{Malformed::invalid_targets_slice,
	     ExecutionFailureCode::semantic,
	     {.code = SemanticFailureCode::invalid_slice,
	      .field = SemanticField::targets,
	      .value = 1U},
	     {},
	     {},
	     {}},
			{Malformed::invalid_scalars_slice,
	     ExecutionFailureCode::semantic,
	     {.code = SemanticFailureCode::invalid_slice,
	      .field = SemanticField::scalars,
	      .value = 1U},
	     {},
	     {},
	     {}},
			{Malformed::invalid_payload_indices_slice,
	     ExecutionFailureCode::semantic,
	     {.code = SemanticFailureCode::invalid_slice,
	      .field = SemanticField::payload_indices,
	      .value = 1U},
	     {},
	     {},
	     {}},
			{Malformed::invalid_edges_slice,
	     ExecutionFailureCode::semantic,
	     {.code = SemanticFailureCode::invalid_slice,
	      .field = SemanticField::edges,
	      .value = 1U},
	     {},
	     {},
	     {}},
			{Malformed::invalid_controls_slice,
	     ExecutionFailureCode::semantic,
	     {.code = SemanticFailureCode::invalid_slice,
	      .field = SemanticField::controls,
	      .value = 1U},
	     {},
	     {},
	     {}},
			{Malformed::invalid_gate_ordinal,
	     ExecutionFailureCode::semantic,
	     {.code = SemanticFailureCode::invalid_gate_ordinal, .value = 22U},
	     {},
	     {},
	     {}},
			{Malformed::invalid_payload_index,
	     ExecutionFailureCode::semantic,
	     {.code = SemanticFailureCode::invalid_payload_index,
	      .field = SemanticField::payload_indices,
	      .value = 7U},
	     {},
	     {},
	     {}},
			{Malformed::local_cycle, ExecutionFailureCode::cycle, {}, {}, {}, {}},
			{Malformed::shift_overflow,
	     ExecutionFailureCode::shift_overflow,
	     {},
	     {},
	     {},
	     {std::numeric_limits<std::int64_t>::max(), 1}},
			{Malformed::target_out_of_range,
	     ExecutionFailureCode::qubit_out_of_range,
	     {},
	     0U,
	     "pauli_x",
	     {1, 2, 3}},
			{Malformed::control_out_of_range,
	     ExecutionFailureCode::qubit_out_of_range,
	     {},
	     {},
	     {},
	     {1, 2, 3}},
			{Malformed::control_conflict,
	     ExecutionFailureCode::control_conflict,
	     {},
	     {},
	     {},
	     {3, 1, 0}},
			{Malformed::control_target_overlap,
	     ExecutionFailureCode::control_target_overlap,
	     {},
	     0U,
	     "pauli_x",
	     {2}},
	};
	for (auto const& expected : cases) {
		CAPTURE(static_cast<std::uint8_t>(expected.malformed));
		auto malformed = circuit::detail::testing::make_recording_malformed_circuit(
				expected.malformed);
		auto lowered = lower_program(malformed);
		REQUIRE_FALSE(lowered);
		check_traversal_error(lowered.error(), expected.code, expected.semantic,
		                      expected.instruction, expected.gate,
		                      expected.context);
	}

	auto invalid_child = circuit::detail::ExecutionFailure{
			.code = ExecutionFailureCode::semantic,
			.semantic = {.code = SemanticFailureCode::invalid_child_index,
	                 .value = 1U},
	};
	auto retained = testing::retain_traversal_failure(invalid_child);
	check_traversal_error(retained, invalid_child.code, invalid_child.semantic,
	                      {}, {}, {});
}

TEST_CASE("Lowering preserves walker precedence and instruction overflow",
          "[quest_executor][lowering][error][precedence]") {
	auto limits = LoweringLimits{};
	limits.instruction_limit = 0U;
	for (auto malformed :
	     {circuit::detail::testing::RecordingMalformedGraph::target_out_of_range,
	      circuit::detail::testing::RecordingMalformedGraph::
	          control_target_overlap}) {
		auto source =
				circuit::detail::testing::make_recording_malformed_circuit(malformed);
		auto result = testing::lower_program_with_limits(source, limits);
		REQUIRE_FALSE(result);
		REQUIRE(std::holds_alternative<TraversalLoweringError>(result.error()));
		CHECK(std::get<TraversalLoweringError>(result.error()).code !=
		      circuit::detail::ExecutionFailureCode::instruction_overflow);
	}

	auto source = circuit::freeze(
			circuit::sequence(circuit::gate(gates::PauliX{Qubit{0U}}),
	                      circuit::gate(gates::PauliZ{Qubit{1U}})),
			RegisterShape{2U});
	REQUIRE(source);
	limits.instruction_limit = 1U;
	auto result = testing::lower_program_with_limits(*source, limits);
	REQUIRE_FALSE(result);
	check_traversal_error(
			result.error(),
			circuit::detail::ExecutionFailureCode::instruction_overflow, {}, 1U,
			"pauli_z", {});
}

TEST_CASE("Checked operand-bank failures are exact and atomic",
          "[quest_executor][lowering][overflow]") {
	for (auto bank : {OperandBank::targets, OperandBank::controls,
	                  OperandBank::scalars, OperandBank::payloads}) {
		auto probe = testing::probe_atomic_operand_append(bank);
		REQUIRE_FALSE(probe.result);
		auto const& error = probe.result.error();
		CHECK(error.bank == bank);
		CHECK(error.current_size == 2U);
		CHECK(error.append_count == 3U);
		CHECK(error.logical_instruction == 7U);
		CHECK(error.gate == "probe_gate");
		CHECK(probe.before == std::array<std::size_t, 4>{2U, 2U, 2U, 2U});
		CHECK(probe.after == probe.before);
		CHECK(probe.instructions_before == 0U);
		CHECK(probe.instructions_after == probe.instructions_before);
	}

	auto size_overflow = testing::probe_checked_slice(
			OperandBank::targets, std::numeric_limits<std::size_t>::max() - 1U, 3U,
			std::numeric_limits<std::size_t>::max(), 9U, "size_probe");
	REQUIRE_FALSE(size_overflow);
	CHECK(size_overflow.error().current_size ==
	      std::numeric_limits<std::size_t>::max() - 1U);
	CHECK(size_overflow.error().append_count == 3U);
	CHECK(size_overflow.error().logical_instruction == 9U);
	CHECK(size_overflow.error().gate == "size_probe");

	auto slice_overflow = testing::probe_checked_slice(
			OperandBank::payloads,
			static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max()), 1U,
			std::numeric_limits<std::size_t>::max(), 10U, "slice_probe");
	REQUIRE_FALSE(slice_overflow);
	CHECK(slice_overflow.error().bank == OperandBank::payloads);
	CHECK(slice_overflow.error().current_size ==
	      std::numeric_limits<std::uint32_t>::max());
	CHECK(slice_overflow.error().append_count == 1U);
}

TEST_CASE(
		"Lowering traverses one hundred thousand imported wrappers iteratively",
		"[quest_executor][lowering][deep]") {
	constexpr std::size_t depth = 100'000U;
	auto current = circuit::freeze(
			circuit::gate(RotateX{Qubit{0U}, Radians{0.375}}), RegisterShape{1U});
	REQUIRE(current);
	for (std::size_t index = 0; index < depth; ++index) {
		auto next = circuit::freeze(circuit::adjoint(*current), RegisterShape{1U});
		if (!next) {
			FAIL("deep imported wrapper construction failed");
		}
		current = std::move(next);
	}
	auto lowered = lower_program(*current);
	REQUIRE(lowered);
	REQUIRE(lowered->instructions.size() == 1U);
	CHECK(lowered->instructions.front().orientation == Orientation::forward);
	CHECK(std::ranges::equal(
			operand_slice(lowered->targets, lowered->instructions.front().targets),
			std::array{Qubit{0U}}));
	CHECK(std::ranges::equal(
			operand_slice(lowered->scalars, lowered->instructions.front().scalars),
			std::array{0.375}));
}

}  // namespace
}  // namespace qsvt_tools::backend::quest::detail

#pragma clang diagnostic ignored "-Wc2y-extensions"

#include <backend/quest/detail/native_cache.hpp>
#include <backend/quest/detail/planning.hpp>
#include <backend/quest/detail/structured_scratch.hpp>
#include <backend/quest/detail/validation.hpp>
#include <circuit/numeric_environment.hpp>

#include <circuit/payloads.hpp>
#include <circuit/values.hpp>
#include <gates/registry.hpp>

#include <catch2/catch_test_macros.hpp>

#include <Eigen/Core>

#include <array>
#include <climits>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace qsvt_tools::backend::quest::detail {
namespace {

using circuit::Control;
using circuit::NumericEnvironmentFingerprint;
using circuit::Qubit;
using gates::Orientation;

void record_planning_stage(void* context, ProgramPlanningStage stage) noexcept {
	auto& stages = *static_cast<std::vector<ProgramPlanningStage>*>(context);
	stages.push_back(stage);
}

template <class Program>
concept RawCachePlanner =
		requires(Program const& program) { plan_native_cache(program); };

template <class Program>
concept RawScratchPlanner =
		requires(Program const& program) { plan_structured_scratch(program); };

[[nodiscard]] auto fingerprint() -> NumericEnvironmentFingerprint {
	auto result = circuit::capture_numeric_environment();
	REQUIRE(result);
	return *result;
}

[[nodiscard]] auto incompatible_fingerprint() noexcept
		-> std::expected<NumericEnvironmentFingerprint,
                     circuit::NumericEnvironmentIssue> {
	auto result = circuit::capture_numeric_environment();
	if (result) {
		++result->proof_model_version;
	}
	return result;
}

[[nodiscard]] auto identity_unitary() -> circuit::UnitaryHandle {
	auto result = circuit::make_unitary(Eigen::MatrixXcd::Identity(2, 2));
	REQUIRE(result);
	return *result;
}

[[nodiscard]] auto mismatched_unitary() -> circuit::UnitaryHandle {
	auto result = circuit::testing::make_unitary_with_capture(
			Eigen::MatrixXcd::Identity(2, 2), circuit::ValidationTolerance{},
			&incompatible_fingerprint);
	REQUIRE(result);
	return *result;
}

[[nodiscard]] auto dense_program(circuit::UnitaryHandle payload)
		-> LoweredProgram {
	auto program = LoweredProgram{};
	program.required_qubits = 1U;
	program.targets = {Qubit{0U}};
	program.payloads.emplace_back(std::move(payload));
	program.instructions.push_back(LoweredInstruction{
			.gate_ordinal = lowering_traits<gates::DenseUnitary>::gate_ordinal,
			.targets = Slice32{0U, 1U},
			.controls = Slice32{},
			.scalars = Slice32{},
			.payloads = Slice32{0U, 1U},
			.orientation = Orientation::forward,
	});
	return program;
}

[[nodiscard]] auto coordinate_projector_program() -> LoweredProgram {
	auto projector = circuit::make_projector(circuit::CoordinateProjector{
			.dimension = 2U,
			.basis_indices = {0U},
	});
	REQUIRE(projector);
	auto program = LoweredProgram{};
	program.required_qubits = 1U;
	program.targets = {Qubit{0U}};
	program.scalars = {0.25};
	program.payloads.emplace_back(*projector);
	program.instructions.push_back(LoweredInstruction{
			.gate_ordinal = lowering_traits<gates::ProjectorPhase>::gate_ordinal,
			.targets = Slice32{0U, 1U},
			.controls = Slice32{},
			.scalars = Slice32{0U, 1U},
			.payloads = Slice32{0U, 1U},
			.orientation = Orientation::forward,
	});
	return program;
}

[[nodiscard]] auto issue_context(InstructionIssue const& issue)
		-> std::span<std::uint64_t const> {
	return std::span{issue.context}.first(issue.context_size);
}

TEST_CASE("Validation capability has the exact nonforgeable ownership contract",
          "[quest_executor_validation][types]") {
	STATIC_REQUIRE_FALSE(std::default_initializable<ValidatedLoweredProgram>);
	STATIC_REQUIRE_FALSE(
			std::constructible_from<ValidatedLoweredProgram, LoweredProgram const&>);
	STATIC_REQUIRE_FALSE(std::copy_constructible<ValidatedLoweredProgram>);
	STATIC_REQUIRE_FALSE(std::is_copy_assignable_v<ValidatedLoweredProgram>);
	STATIC_REQUIRE(std::is_nothrow_move_constructible_v<ValidatedLoweredProgram>);
	STATIC_REQUIRE_FALSE(std::is_move_assignable_v<ValidatedLoweredProgram>);
	STATIC_REQUIRE_FALSE(RawCachePlanner<LoweredProgram>);
	STATIC_REQUIRE_FALSE(RawScratchPlanner<LoweredProgram>);
	STATIC_REQUIRE(RawCachePlanner<ValidatedLoweredProgram>);
	STATIC_REQUIRE(RawScratchPlanner<ValidatedLoweredProgram>);
	STATIC_REQUIRE(
			std::same_as<ProgramIssue, std::variant<InstructionIssue, PayloadIssue>>);
	STATIC_REQUIRE(std::same_as<NativeCachePlanError,
	                            std::variant<NativeCacheIssue, PayloadIssue>>);
}

TEST_CASE("Checked instruction rejects structural fields before slicing",
          "[quest_executor_validation][slices][precedence]") {
	auto program = dense_program(identity_unitary());
	program.instructions[0].gate_ordinal = static_cast<std::uint16_t>(
			boost::mp11::mp_size<gates::gate_registry>::value);
	program.instructions[0].targets =
			Slice32{1U, std::numeric_limits<std::uint32_t>::max()};

	auto invalid_ordinal = checked_instruction(program, 0U);
	REQUIRE_FALSE(invalid_ordinal);
	CHECK(invalid_ordinal.error().code == InstructionIssueCode::invalid);
	CHECK(invalid_ordinal.error().field == InstructionField::ordinal);
	CHECK(invalid_ordinal.error().instruction_index == 0U);

	program.instructions[0].gate_ordinal =
			lowering_traits<gates::DenseUnitary>::gate_ordinal;
	program.instructions[0].orientation = static_cast<Orientation>(2U);
	auto oversized_targets = checked_instruction(program, 0U);
	REQUIRE_FALSE(oversized_targets);
	CHECK(oversized_targets.error().code == InstructionIssueCode::size_overflow);
	CHECK(oversized_targets.error().field == InstructionField::targets);

	program.instructions[0].targets = Slice32{0U, 1U};
	auto invalid_orientation = checked_instruction(program, 0U);
	REQUIRE_FALSE(invalid_orientation);
	CHECK(invalid_orientation.error().field == InstructionField::ordinal);
	program.instructions[0].orientation = Orientation::forward;

	program.instructions[0].targets = Slice32{1U, 1U};
	program.instructions[0].controls =
			Slice32{1U, std::numeric_limits<std::uint32_t>::max()};
	auto invalid_targets = checked_instruction(program, 0U);
	REQUIRE_FALSE(invalid_targets);
	CHECK(invalid_targets.error().code == InstructionIssueCode::invalid);
	CHECK(invalid_targets.error().field == InstructionField::targets);
	CHECK(std::ranges::equal(issue_context(invalid_targets.error()),
	                         std::array<std::uint64_t, 3>{1U, 1U, 1U}));

	program.instructions[0].targets = Slice32{0U, 1U};
	program.instructions[0].controls = Slice32{1U, 1U};
	program.instructions[0].scalars = Slice32{1U, 1U};
	auto invalid_controls = checked_instruction(program, 0U);
	REQUIRE_FALSE(invalid_controls);
	CHECK(invalid_controls.error().field == InstructionField::controls);

	program.instructions[0].controls = Slice32{};
	program.instructions[0].payloads = Slice32{2U, 1U};
	auto invalid_scalars = checked_instruction(program, 0U);
	REQUIRE_FALSE(invalid_scalars);
	CHECK(invalid_scalars.error().field == InstructionField::scalars);

	program.instructions[0].scalars = Slice32{};
	auto invalid_payloads = checked_instruction(program, 0U);
	REQUIRE_FALSE(invalid_payloads);
	CHECK(invalid_payloads.error().field == InstructionField::payloads);
}

TEST_CASE("Referenced payload failures retain their instruction",
          "[quest_executor_validation][payloads][precedence]") {
	SECTION("null handle") {
		auto program = dense_program(circuit::UnitaryHandle{});
		program.payloads.insert(program.payloads.begin(),
		                        circuit::DiagonalHandle{});
		program.instructions[0].payloads.offset = 1U;
		auto result = validate_lowered_program(program, fingerprint());
		REQUIRE_FALSE(result);
		REQUIRE(std::holds_alternative<InstructionIssue>(result.error()));
		auto const& issue = std::get<InstructionIssue>(result.error());
		CHECK(issue.code == InstructionIssueCode::invalid);
		CHECK(issue.field == InstructionField::payloads);
		CHECK(issue.instruction_index == 0U);
	}

	SECTION("numeric environment mismatch") {
		auto program = dense_program(mismatched_unitary());
		program.payloads.insert(program.payloads.begin(), circuit::UnitaryHandle{});
		program.instructions[0].payloads.offset = 1U;
		auto result = validate_lowered_program(program, fingerprint());
		REQUIRE_FALSE(result);
		REQUIRE(std::holds_alternative<InstructionIssue>(result.error()));
		auto const& issue = std::get<InstructionIssue>(result.error());
		CHECK(issue.code == InstructionIssueCode::invalid);
		CHECK(issue.field == InstructionField::coefficient);
		CHECK(issue.instruction_index == 0U);
	}
}

TEST_CASE("Complete payload-bank validation is ascending after instructions",
          "[quest_executor_validation][payloads][bank]") {
	SECTION("unreferenced null") {
		auto program = dense_program(identity_unitary());
		program.payloads.emplace_back(circuit::PauliHandle{});
		program.payloads.emplace_back(circuit::DiagonalHandle{});
		auto result = validate_lowered_program(program, fingerprint());
		REQUIRE_FALSE(result);
		REQUIRE(std::holds_alternative<PayloadIssue>(result.error()));
		CHECK(std::get<PayloadIssue>(result.error()) ==
		      PayloadIssue{PayloadIssueCode::null_handle, 1U,
		                   PreparedPayloadHandle{circuit::PauliHandle{}}.index()});
	}

	SECTION("unreferenced fingerprint mismatch") {
		auto program = dense_program(identity_unitary());
		program.payloads.emplace_back(mismatched_unitary());
		auto result = validate_lowered_program(program, fingerprint());
		REQUIRE_FALSE(result);
		REQUIRE(std::holds_alternative<PayloadIssue>(result.error()));
		CHECK(
				std::get<PayloadIssue>(result.error()) ==
				PayloadIssue{PayloadIssueCode::numeric_environment_mismatch, 1U,
		                 PreparedPayloadHandle{circuit::UnitaryHandle{}}.index()});
	}
}

TEST_CASE("Projector decoder issues retain typed instruction evidence",
          "[quest_executor_validation][projector]") {
	auto program = coordinate_projector_program();
	auto const malformed = std::make_shared<circuit::Projector const>(
			circuit::CoordinateProjector{.dimension = 4U, .basis_indices = {0U}});
	program.payloads[0] = malformed;

	auto result = validate_lowered_program(program, fingerprint());
	REQUIRE_FALSE(result);
	REQUIRE(std::holds_alternative<InstructionIssue>(result.error()));
	auto const& issue = std::get<InstructionIssue>(result.error());
	CHECK(issue.code == InstructionIssueCode::invalid);
	CHECK(issue.field == InstructionField::matrix_dimension);
	CHECK(issue.instruction_index == 0U);
	CHECK(std::ranges::equal(issue_context(issue),
	                         std::array<std::uint64_t, 4>{1U, 4U, 0U, 2U}));
}

TEST_CASE("Validated programs gate both planners without native work",
          "[quest_executor_validation][planning][order]") {
	auto program = coordinate_projector_program();
	auto validated = validate_lowered_program(program, fingerprint());
	REQUIRE(validated);
	CHECK(std::addressof(validated->program()) == std::addressof(program));

	auto moved = std::move(*validated);
	CHECK(std::addressof(moved.program()) == std::addressof(program));
	CHECK(std::addressof(validated->program()) == std::addressof(program));
	auto cache_plan = plan_native_cache(moved);
	auto scratch_plan = plan_structured_scratch(moved);
	REQUIRE(cache_plan);
	REQUIRE(scratch_plan);
	CHECK(*cache_plan == NativeCachePlan{});
	CHECK(scratch_plan->arities.empty());
	CHECK(scratch_plan->max_coordinate_controls == 0U);
}

TEST_CASE("Program planning invokes each planner once after admission",
          "[quest_executor_validation][planning][orchestration]") {
	auto stages = std::vector<ProgramPlanningStage>{};
	stages.reserve(2U);
	auto observer = ProgramPlanningObserver{
			.context = std::addressof(stages),
			.record = &record_planning_stage,
	};

	SECTION("invalid admission prevents both planners") {
		auto program = dense_program(mismatched_unitary());
		auto plans =
				testing::plan_validated_program(program, fingerprint(), observer);
		REQUIRE_FALSE(plans);
		CHECK(stages.empty());
	}

	SECTION("valid admission invokes native then scratch exactly once") {
		auto program = coordinate_projector_program();
		auto plans =
				testing::plan_validated_program(program, fingerprint(), observer);
		REQUIRE(plans);
		CHECK(stages == std::vector{ProgramPlanningStage::native_cache,
		                            ProgramPlanningStage::structured_scratch});
		CHECK(std::addressof(plans->validated.program()) ==
		      std::addressof(program));
		CHECK(plans->native_cache == NativeCachePlan{});
		CHECK(plans->structured_scratch.arities.empty());
	}
}

}  // namespace
}  // namespace qsvt_tools::backend::quest::detail

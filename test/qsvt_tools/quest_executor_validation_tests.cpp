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
#include <ranges>
#include <span>
#include <string>
#include <string_view>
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

template <class Program>
concept RawCachePlanner =
		requires(Program const& program) { plan_native_cache(program); };

template <class Program>
concept RawScratchPlanner =
		requires(Program const& program) { plan_structured_scratch(program); };

template <class Program>
concept LoweredProgramAdmission =
		requires(Program&& program,
             NumericEnvironmentFingerprint const& environment) {
			validate_lowered_program(std::forward<Program>(program), environment);
		};

template <class Program>
concept LoweredProgramPlanning =
		requires(Program&& program,
             NumericEnvironmentFingerprint const& environment) {
			plan_validated_program(std::forward<Program>(program), environment);
		};

template <class Program>
concept TestedLoweredProgramPlanning =
		requires(Program&& program,
             NumericEnvironmentFingerprint const& environment,
             ProgramPlannerFunctions planners) {
			testing::plan_validated_program(std::forward<Program>(program),
	                                    environment, planners);
		};

enum class PlannerCall : std::uint8_t {
	native_cache,
	structured_scratch,
};

struct PlannerProbe final {
	std::vector<PlannerCall> calls;
	std::optional<NativeCachePlanError> native_failure;
	std::optional<ScratchIssue> scratch_failure;
};

[[nodiscard]] auto probe_native_cache(void* context,
                                      ValidatedLoweredProgram const&)
		-> std::expected<NativeCachePlan, NativeCachePlanError> {
	auto& probe = *static_cast<PlannerProbe*>(context);
	probe.calls.push_back(PlannerCall::native_cache);
	if (probe.native_failure) {
		return std::unexpected(*probe.native_failure);
	}
	return NativeCachePlan{.dense_entries = 2U, .diagonal_entries = 3U};
}

[[nodiscard]] auto probe_structured_scratch(void* context,
                                            ValidatedLoweredProgram const&)
		-> std::expected<ScratchPlan, ScratchIssue> {
	auto& probe = *static_cast<PlannerProbe*>(context);
	probe.calls.push_back(PlannerCall::structured_scratch);
	if (probe.scratch_failure) {
		return std::unexpected(*probe.scratch_failure);
	}
	return ScratchPlan{.arities = {4U}, .max_coordinate_controls = 7U};
}

[[nodiscard]] auto planner_functions(PlannerProbe& probe)
		-> ProgramPlannerFunctions {
	return ProgramPlannerFunctions{
			.context = std::addressof(probe),
			.native_cache = &probe_native_cache,
			.structured_scratch = &probe_structured_scratch,
	};
}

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

[[nodiscard]] auto axis_program(std::array<double, 3> axis) -> LoweredProgram {
	auto program = LoweredProgram{};
	program.required_qubits = 1U;
	program.targets = {Qubit{0U}};
	program.scalars = {0.25, axis[0], axis[1], axis[2]};
	program.instructions.push_back(LoweredInstruction{
			.gate_ordinal = lowering_traits<gates::AxisRotation>::gate_ordinal,
			.targets = Slice32{0U, 1U},
			.controls = Slice32{},
			.scalars = Slice32{0U, 4U},
			.payloads = Slice32{},
			.orientation = Orientation::forward,
	});
	return program;
}

struct PauliGateCase final {
	std::uint16_t ordinal{};
	bool has_angle{};
};

inline constexpr auto pauli_gate_cases = std::array{
		PauliGateCase{lowering_traits<gates::PauliString>::gate_ordinal, false},
		PauliGateCase{lowering_traits<gates::PauliGadget>::gate_ordinal, true},
};

[[nodiscard]] auto pauli_program(PauliGateCase gate,
                                 std::vector<Qubit> targets,
                                 std::string word) -> LoweredProgram {
	auto payload = circuit::make_pauli_word(std::move(word));
	REQUIRE(payload);
	auto program = LoweredProgram{};
	program.required_qubits = static_cast<std::uint32_t>(
			std::ranges::max(targets, {}, &Qubit::value).value + 1U);
	program.targets = std::move(targets);
	program.scalars = gate.has_angle ? std::vector{0.25} : std::vector<double>{};
	program.payloads.emplace_back(*payload);
	program.instructions.push_back(LoweredInstruction{
			.gate_ordinal = gate.ordinal,
			.targets =
					Slice32{0U, static_cast<std::uint32_t>(program.targets.size())},
			.controls = Slice32{},
			.scalars =
					Slice32{0U, static_cast<std::uint32_t>(program.scalars.size())},
			.payloads = Slice32{0U, 1U},
			.orientation = Orientation::forward,
	});
	return program;
}

[[nodiscard]] auto qubit_sequence(std::size_t count) -> std::vector<Qubit> {
	return std::views::iota(std::size_t{}, count) |
	       std::views::transform([](std::size_t value) {
					 return Qubit{static_cast<std::uint32_t>(value)};
				 }) |
	       std::ranges::to<std::vector>();
}

[[nodiscard]] auto mismatched_isometry() -> circuit::IsometryHandle {
	auto value = Eigen::MatrixXcd{Eigen::MatrixXcd::Zero(2, 1)};
	value(0, 0) = 1.0;
	auto result = circuit::testing::make_isometry_with_capture(
			std::move(value), circuit::ValidationTolerance{},
			&incompatible_fingerprint);
	REQUIRE(result);
	return *result;
}

[[nodiscard]] auto isometry_projector_program(circuit::IsometryHandle nested)
		-> LoweredProgram {
	auto outer = std::make_shared<circuit::Projector const>(
			circuit::IsometryProjector{.isometry = nested});
	auto program = LoweredProgram{};
	program.required_qubits = 1U;
	program.targets = {Qubit{0U}};
	program.scalars = {0.25};
	program.payloads = {circuit::ProjectorHandle{std::move(outer)},
	                    std::move(nested)};
	program.instructions.push_back(LoweredInstruction{
			.gate_ordinal = lowering_traits<gates::ProjectorPhase>::gate_ordinal,
			.targets = Slice32{0U, 1U},
			.controls = Slice32{},
			.scalars = Slice32{0U, 1U},
			.payloads = Slice32{0U, 2U},
			.orientation = Orientation::forward,
	});
	return program;
}

void invalid_target_shape(LoweredProgram& program) {
	program.instructions[0].targets = Slice32{};
}

void invalid_scalar_shape(LoweredProgram& program) {
	program.scalars = {0.25};
	program.instructions[0].scalars = Slice32{0U, 1U};
}

void invalid_payload_shape(LoweredProgram& program) {
	program.instructions[0].payloads = Slice32{};
}

void nonfinite_scalar(LoweredProgram& program) {
	program = axis_program({1.0, 0.0, 0.0});
	program.scalars[0] = std::numeric_limits<double>::quiet_NaN();
}

void target_count_narrowing(LoweredProgram& program) {
	program.instructions[0].targets.count =
			std::numeric_limits<std::uint32_t>::max();
}

void qubit_narrowing(LoweredProgram& program) {
	program.required_qubits = static_cast<std::uint32_t>(INT_MAX);
	program.targets[0].value = static_cast<std::uint32_t>(INT_MAX) + 1U;
}

void required_qubit_narrowing(LoweredProgram& program) {
	program.required_qubits = static_cast<std::uint32_t>(INT_MAX) + 1U;
}

void qubit_outside_register(LoweredProgram& program) {
	program.targets[0] = Qubit{1U};
}

void control_qubit_narrowing(LoweredProgram& program) {
	program.required_qubits = static_cast<std::uint32_t>(INT_MAX);
	program.controls = {{Qubit{static_cast<std::uint32_t>(INT_MAX) + 1U}, true}};
	program.instructions[0].controls = Slice32{0U, 1U};
}

void control_outside_register(LoweredProgram& program) {
	program.required_qubits = 2U;
	program.controls = {{Qubit{2U}, true}};
	program.instructions[0].controls = Slice32{0U, 1U};
}

void duplicate_targets(LoweredProgram& program) {
	program.targets = {Qubit{0U}, Qubit{0U}};
	program.instructions[0].targets = Slice32{0U, 2U};
}

void duplicate_controls(LoweredProgram& program) {
	program.required_qubits = 2U;
	program.controls = {{Qubit{1U}, true}, {Qubit{1U}, true}};
	program.instructions[0].controls = Slice32{0U, 2U};
}

void conflicting_controls(LoweredProgram& program) {
	program.required_qubits = 2U;
	program.controls = {{Qubit{1U}, true}, {Qubit{1U}, false}};
	program.instructions[0].controls = Slice32{0U, 2U};
}

void overlapping_control(LoweredProgram& program) {
	program.controls = {{Qubit{0U}, true}};
	program.instructions[0].controls = Slice32{0U, 1U};
}

void wrong_payload_alternative(LoweredProgram& program) {
	auto pauli = circuit::make_pauli_word("X");
	REQUIRE(pauli);
	program.payloads[0] = *pauli;
}

void null_payload(LoweredProgram& program) {
	program.payloads[0] = circuit::UnitaryHandle{};
}

void mismatched_dimension(LoweredProgram& program) {
	program.required_qubits = 2U;
	program.targets = {Qubit{0U}, Qubit{1U}};
	program.instructions[0].targets = Slice32{0U, 2U};
}

struct ValidationStageCase final {
	std::string_view name;
	void (*mutate)(LoweredProgram&);
	InstructionIssueCode code;
	InstructionField field;
};

inline constexpr auto validation_stage_cases = std::array{
		ValidationStageCase{"target shape", &invalid_target_shape,
                        InstructionIssueCode::invalid,
                        InstructionField::targets},
		ValidationStageCase{"scalar shape", &invalid_scalar_shape,
                        InstructionIssueCode::invalid,
                        InstructionField::scalars},
		ValidationStageCase{"payload shape", &invalid_payload_shape,
                        InstructionIssueCode::invalid,
                        InstructionField::payloads},
		ValidationStageCase{"finite scalars", &nonfinite_scalar,
                        InstructionIssueCode::invalid,
                        InstructionField::scalars},
		ValidationStageCase{"count narrowing", &target_count_narrowing,
                        InstructionIssueCode::size_overflow,
                        InstructionField::targets},
		ValidationStageCase{"qubit narrowing", &qubit_narrowing,
                        InstructionIssueCode::size_overflow,
                        InstructionField::qubit},
		ValidationStageCase{"required qubit narrowing", &required_qubit_narrowing,
                        InstructionIssueCode::size_overflow,
                        InstructionField::qubit},
		ValidationStageCase{"target register range", &qubit_outside_register,
                        InstructionIssueCode::invalid, InstructionField::qubit},
		ValidationStageCase{"control qubit narrowing", &control_qubit_narrowing,
                        InstructionIssueCode::size_overflow,
                        InstructionField::qubit},
		ValidationStageCase{"control register range", &control_outside_register,
                        InstructionIssueCode::invalid, InstructionField::qubit},
		ValidationStageCase{"duplicate targets", &duplicate_targets,
                        InstructionIssueCode::invalid,
                        InstructionField::targets},
		ValidationStageCase{"duplicate controls", &duplicate_controls,
                        InstructionIssueCode::invalid,
                        InstructionField::controls},
		ValidationStageCase{"conflicting controls", &conflicting_controls,
                        InstructionIssueCode::invalid,
                        InstructionField::control_state},
		ValidationStageCase{"target control overlap", &overlapping_control,
                        InstructionIssueCode::invalid,
                        InstructionField::overlap},
		ValidationStageCase{"wrong payload alternative", &wrong_payload_alternative,
                        InstructionIssueCode::invalid,
                        InstructionField::payloads},
		ValidationStageCase{"null payload", &null_payload,
                        InstructionIssueCode::invalid,
                        InstructionField::payloads},
		ValidationStageCase{"matrix dimension", &mismatched_dimension,
                        InstructionIssueCode::invalid,
                        InstructionField::matrix_dimension},
};

void target_shape_and_nonfinite_scalar(LoweredProgram& program) {
	program = axis_program({1.0, 0.0, 0.0});
	program.instructions[0].targets = Slice32{};
	program.scalars[0] = std::numeric_limits<double>::quiet_NaN();
}

void scalar_shape_and_out_of_range_qubit(LoweredProgram& program) {
	program.scalars = {0.25};
	program.instructions[0].scalars = Slice32{0U, 1U};
	program.targets[0] = Qubit{1U};
}

void payload_shape_and_nonfinite_scalar(LoweredProgram& program) {
	program = pauli_program(pauli_gate_cases[1], {Qubit{0U}}, "X");
	program.instructions[0].payloads = Slice32{};
	program.scalars[0] = std::numeric_limits<double>::quiet_NaN();
}

void nonfinite_scalar_and_out_of_range_qubit(LoweredProgram& program) {
	program = axis_program({1.0, 0.0, 0.0});
	program.scalars[0] = std::numeric_limits<double>::quiet_NaN();
	program.targets[0] = Qubit{1U};
}

void out_of_range_qubit_and_duplicate_targets(LoweredProgram& program) {
	program.targets = {Qubit{1U}, Qubit{1U}};
	program.instructions[0].targets = Slice32{0U, 2U};
}

void duplicate_targets_and_conflicting_controls(LoweredProgram& program) {
	program.required_qubits = 2U;
	program.targets = {Qubit{0U}, Qubit{0U}};
	program.controls = {{Qubit{1U}, true}, {Qubit{1U}, false}};
	program.instructions[0].targets = Slice32{0U, 2U};
	program.instructions[0].controls = Slice32{0U, 2U};
}

void conflicting_controls_and_overlap(LoweredProgram& program) {
	program.required_qubits = 2U;
	program.controls = {{Qubit{0U}, true}, {Qubit{0U}, false}};
	program.instructions[0].controls = Slice32{0U, 2U};
}

void overlap_and_null_payload(LoweredProgram& program) {
	program.controls = {{Qubit{0U}, true}};
	program.instructions[0].controls = Slice32{0U, 1U};
	program.payloads[0] = circuit::UnitaryHandle{};
}

void dimension_and_fingerprint_mismatch(LoweredProgram& program) {
	program = dense_program(mismatched_unitary());
	program.required_qubits = 2U;
	program.targets = {Qubit{0U}, Qubit{1U}};
	program.instructions[0].targets = Slice32{0U, 2U};
}

struct ValidationPrecedenceCase final {
	std::string_view name;
	void (*mutate)(LoweredProgram&);
	InstructionField first_field;
};

inline constexpr auto validation_precedence_cases = std::array{
		ValidationPrecedenceCase{"target shape before finite scalar",
                             &target_shape_and_nonfinite_scalar,
                             InstructionField::targets},
		ValidationPrecedenceCase{"scalar shape before qubit range",
                             &scalar_shape_and_out_of_range_qubit,
                             InstructionField::scalars},
		ValidationPrecedenceCase{"payload shape before finite scalar",
                             &payload_shape_and_nonfinite_scalar,
                             InstructionField::payloads},
		ValidationPrecedenceCase{"finite scalar before qubit range",
                             &nonfinite_scalar_and_out_of_range_qubit,
                             InstructionField::scalars},
		ValidationPrecedenceCase{"qubit range before duplicate targets",
                             &out_of_range_qubit_and_duplicate_targets,
                             InstructionField::qubit},
		ValidationPrecedenceCase{"duplicate targets before control conflict",
                             &duplicate_targets_and_conflicting_controls,
                             InstructionField::targets},
		ValidationPrecedenceCase{"control conflict before overlap",
                             &conflicting_controls_and_overlap,
                             InstructionField::control_state},
		ValidationPrecedenceCase{"overlap before payload validation",
                             &overlap_and_null_payload,
                             InstructionField::overlap},
		ValidationPrecedenceCase{"matrix dimension before fingerprint",
                             &dimension_and_fingerprint_mismatch,
                             InstructionField::matrix_dimension},
};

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
	STATIC_REQUIRE(LoweredProgramAdmission<LoweredProgram&>);
	STATIC_REQUIRE(LoweredProgramAdmission<LoweredProgram const&>);
	STATIC_REQUIRE_FALSE(LoweredProgramAdmission<LoweredProgram>);
	STATIC_REQUIRE_FALSE(LoweredProgramAdmission<LoweredProgram const>);
	STATIC_REQUIRE(LoweredProgramPlanning<LoweredProgram&>);
	STATIC_REQUIRE(LoweredProgramPlanning<LoweredProgram const&>);
	STATIC_REQUIRE_FALSE(LoweredProgramPlanning<LoweredProgram>);
	STATIC_REQUIRE_FALSE(LoweredProgramPlanning<LoweredProgram const>);
	STATIC_REQUIRE(TestedLoweredProgramPlanning<LoweredProgram&>);
	STATIC_REQUIRE(TestedLoweredProgramPlanning<LoweredProgram const&>);
	STATIC_REQUIRE_FALSE(TestedLoweredProgramPlanning<LoweredProgram>);
	STATIC_REQUIRE_FALSE(TestedLoweredProgramPlanning<LoweredProgram const>);
	STATIC_REQUIRE(std::copy_constructible<LoweredProgram>);
	STATIC_REQUIRE(std::is_nothrow_move_constructible_v<LoweredProgram>);
	STATIC_REQUIRE(std::is_nothrow_move_assignable_v<LoweredProgram>);
	STATIC_REQUIRE(
			std::same_as<ProgramIssue, std::variant<InstructionIssue, PayloadIssue>>);
	STATIC_REQUIRE(std::same_as<NativeCachePlanError,
	                            std::variant<NativeCacheIssue, PayloadIssue>>);
	STATIC_REQUIRE(
			std::same_as<instruction_validation_registry, gates::gate_registry>);
	STATIC_REQUIRE(
			std::same_as<boost::mp11::mp_unique<instruction_validation_registry>,
	                 instruction_validation_registry>);
	STATIC_REQUIRE(instruction_validation_covers_registry);
}

TEST_CASE("Validation stages retain exact typed evidence",
          "[quest_executor_validation][stages][negative]") {
	for (auto const& test : validation_stage_cases) {
		DYNAMIC_SECTION(test.name) {
			auto program = dense_program(identity_unitary());
			test.mutate(program);

			auto result = validate_lowered_program(program, fingerprint());
			REQUIRE_FALSE(result);
			REQUIRE(std::holds_alternative<InstructionIssue>(result.error()));
			auto const& issue = std::get<InstructionIssue>(result.error());
			CHECK(issue.code == test.code);
			CHECK(issue.field == test.field);
			CHECK(issue.instruction_index == 0U);
		}
	}
}

TEST_CASE("Validation reports the earliest failing stage",
          "[quest_executor_validation][stages][precedence]") {
	for (auto const& test : validation_precedence_cases) {
		DYNAMIC_SECTION(test.name) {
			auto program = dense_program(identity_unitary());
			test.mutate(program);

			auto result = validate_lowered_program(program, fingerprint());
			REQUIRE_FALSE(result);
			REQUIRE(std::holds_alternative<InstructionIssue>(result.error()));
			auto const& issue = std::get<InstructionIssue>(result.error());
			CHECK(issue.field == test.first_field);
			CHECK(issue.instruction_index == 0U);
		}
	}
}

TEST_CASE("Validation lease transfers once and releases before relocation",
          "[quest_executor_validation][capability][lifetime]") {
	auto program = dense_program(identity_unitary());
	auto const payload_storage = program.payloads.data();
	auto const payload_identity =
			std::get<circuit::UnitaryHandle>(program.payloads.front()).get();
	auto const initial = testing::ValidationLeaseProbe::snapshot(program);
	CHECK(initial.live_leases == 0U);

	{
		auto validated = validate_lowered_program(program, fingerprint());
		REQUIRE(validated);
		auto const acquired = testing::ValidationLeaseProbe::snapshot(program);
		CHECK(acquired.live_leases == 1U);
		CHECK(acquired.generation != initial.generation);
		CHECK(testing::ValidationLeaseProbe::authorizes(*validated));
		CHECK(std::addressof(validated->program()) == std::addressof(program));

		auto moved = std::move(*validated);
		auto const transferred = testing::ValidationLeaseProbe::snapshot(program);
		CHECK(transferred.live_leases == 1U);
		CHECK(transferred.generation == acquired.generation);
		CHECK_FALSE(testing::ValidationLeaseProbe::authorizes(*validated));
		CHECK(testing::ValidationLeaseProbe::authorizes(moved));
		CHECK(std::addressof(moved.program()) == std::addressof(program));
	}

	auto const released = testing::ValidationLeaseProbe::snapshot(program);
	CHECK(released.live_leases == 0U);
	CHECK(released.generation != initial.generation);
	auto relocated = std::move(program);
	CHECK(relocated.payloads.data() == payload_storage);
	CHECK(std::get<circuit::UnitaryHandle>(relocated.payloads.front()).get() ==
	      payload_identity);
	CHECK(testing::ValidationLeaseProbe::snapshot(relocated).live_leases == 0U);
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

TEST_CASE(
		"Projector generation issues do not impersonate fingerprint "
		"mismatches",
		"[quest_executor_validation][projector][generation]") {
	auto issue = testing::projector_issue_as_instruction(
			ScratchIssue{.code = ScratchIssueCode::plan_inconsistent,
	                 .field = ScratchField::generation,
	                 .arity = 4U,
	                 .current_size = 5U,
	                 .append_count = 6U,
	                 .capacity = 7U},
			17U);
	CHECK(issue.code == InstructionIssueCode::invalid);
	CHECK(issue.field == InstructionField::projector_generation);
	CHECK(issue.instruction_index == 17U);
	CHECK(std::ranges::equal(issue_context(issue),
	                         std::array<std::uint64_t, 4>{4U, 5U, 6U, 7U}));
}

TEST_CASE("Referenced nested projector payloads retain instruction evidence",
          "[quest_executor_validation][projector][nested]") {
	SECTION("null isometry") {
		auto program = isometry_projector_program({});
		auto result = validate_lowered_program(program, fingerprint());
		REQUIRE_FALSE(result);
		REQUIRE(std::holds_alternative<InstructionIssue>(result.error()));
		auto const& issue = std::get<InstructionIssue>(result.error());
		CHECK(issue.code == InstructionIssueCode::invalid);
		CHECK(issue.field == InstructionField::payloads);
		CHECK(issue.instruction_index == 0U);
	}

	SECTION("numeric environment mismatch") {
		auto program = isometry_projector_program(mismatched_isometry());
		auto result = validate_lowered_program(program, fingerprint());
		REQUIRE_FALSE(result);
		REQUIRE(std::holds_alternative<InstructionIssue>(result.error()));
		auto const& issue = std::get<InstructionIssue>(result.error());
		CHECK(issue.code == InstructionIssueCode::invalid);
		CHECK(issue.field == InstructionField::coefficient);
		CHECK(issue.instruction_index == 0U);
	}
}

TEST_CASE("Unreferenced nested projector payloads retain bank evidence",
          "[quest_executor_validation][projector][nested][bank]") {
	SECTION("null isometry") {
		auto program = dense_program(identity_unitary());
		auto projector = std::make_shared<circuit::Projector const>(
				circuit::IsometryProjector{});
		program.payloads.emplace_back(circuit::ProjectorHandle{projector});

		auto result = validate_lowered_program(program, fingerprint());
		REQUIRE_FALSE(result);
		REQUIRE(std::holds_alternative<PayloadIssue>(result.error()));
		CHECK(std::get<PayloadIssue>(result.error()) ==
		      PayloadIssue{
							PayloadIssueCode::null_handle, 1U,
							PreparedPayloadHandle{circuit::ProjectorHandle{}}.index()});
	}

	SECTION("numeric environment mismatch") {
		auto program = dense_program(identity_unitary());
		auto projector = std::make_shared<circuit::Projector const>(
				circuit::IsometryProjector{.isometry = mismatched_isometry()});
		program.payloads.emplace_back(circuit::ProjectorHandle{projector});

		auto result = validate_lowered_program(program, fingerprint());
		REQUIRE_FALSE(result);
		REQUIRE(std::holds_alternative<PayloadIssue>(result.error()));
		CHECK(std::get<PayloadIssue>(result.error()) ==
		      PayloadIssue{
							PayloadIssueCode::numeric_environment_mismatch, 1U,
							PreparedPayloadHandle{circuit::ProjectorHandle{}}.index()});
	}
}

TEST_CASE("Projector decoding preserves overflow evidence",
          "[quest_executor_validation][projector][overflow]") {
	auto program = coordinate_projector_program();
	program.required_qubits = 64U;
	program.targets = qubit_sequence(64U);
	program.instructions[0].targets = Slice32{0U, 64U};

	auto result = validate_lowered_program(program, fingerprint());
	REQUIRE_FALSE(result);
	REQUIRE(std::holds_alternative<InstructionIssue>(result.error()));
	auto const& issue = std::get<InstructionIssue>(result.error());
	CHECK(issue.code == InstructionIssueCode::size_overflow);
	CHECK(issue.field == InstructionField::matrix_dimension);
	CHECK(issue.instruction_index == 0U);
}

TEST_CASE("Pauli validation admits the complete QuEST mask domain",
          "[quest_executor_validation][pauli_mask][boundary]") {
	constexpr auto mask_width = sizeof(PAULI_MASK_TYPE) * CHAR_BIT;
	STATIC_REQUIRE(mask_width <= std::numeric_limits<std::uint32_t>::max());
	for (auto const gate : pauli_gate_cases) {
		DYNAMIC_SECTION("last target index for ordinal " << gate.ordinal) {
			auto program = pauli_program(
					gate, {Qubit{static_cast<std::uint32_t>(mask_width - 1U)}}, "X");
			CHECK(validate_lowered_program(program, fingerprint()));
		}
		DYNAMIC_SECTION("maximum target count for ordinal " << gate.ordinal) {
			auto targets = std::views::iota(std::size_t{}, mask_width) |
			               std::views::transform([](std::size_t value) {
											 return Qubit{static_cast<std::uint32_t>(value)};
										 }) |
			               std::ranges::to<std::vector>();
			auto program =
					pauli_program(gate, std::move(targets), std::string(mask_width, 'X'));
			CHECK(validate_lowered_program(program, fingerprint()));
		}
	}
}

TEST_CASE("Finite axis data reaches the later numerical proof boundary",
          "[quest_executor_validation][axis][boundary]") {
	auto program = axis_program({2.0, 0.0, 0.0});
	CHECK(validate_lowered_program(program, fingerprint()));
}

TEST_CASE("Pauli validation rejects values outside the QuEST mask domain",
          "[quest_executor_validation][pauli_mask][precedence]") {
	constexpr auto mask_width = sizeof(PAULI_MASK_TYPE) * CHAR_BIT;
	for (auto const gate : pauli_gate_cases) {
		DYNAMIC_SECTION("target index for ordinal " << gate.ordinal) {
			auto program = pauli_program(
					gate, {Qubit{static_cast<std::uint32_t>(mask_width)}}, "X");
			auto result = validate_lowered_program(program, fingerprint());
			REQUIRE_FALSE(result);
			REQUIRE(std::holds_alternative<InstructionIssue>(result.error()));
			auto const& issue = std::get<InstructionIssue>(result.error());
			CHECK(issue.field == InstructionField::pauli_mask);
			CHECK(std::ranges::equal(
					issue_context(issue),
					std::array<std::uint64_t, 3>{0U, mask_width, mask_width}));
		}
		DYNAMIC_SECTION("target count for ordinal " << gate.ordinal) {
			auto targets = std::views::iota(std::size_t{}, mask_width + 1U) |
			               std::views::transform([](std::size_t value) {
											 return Qubit{static_cast<std::uint32_t>(value)};
										 }) |
			               std::ranges::to<std::vector>();
			auto program = pauli_program(gate, std::move(targets),
			                             std::string(mask_width + 1U, 'X'));
			auto result = validate_lowered_program(program, fingerprint());
			REQUIRE_FALSE(result);
			REQUIRE(std::holds_alternative<InstructionIssue>(result.error()));
			auto const& issue = std::get<InstructionIssue>(result.error());
			CHECK(issue.field == InstructionField::pauli_mask);
			CHECK(std::ranges::equal(
					issue_context(issue),
					std::array<std::uint64_t, 2>{mask_width + 1U, mask_width}));
		}
		DYNAMIC_SECTION("payload failure precedes the mask bound for ordinal "
		                << gate.ordinal) {
			auto program = pauli_program(
					gate, {Qubit{static_cast<std::uint32_t>(mask_width)}}, "X");
			program.payloads[0] = circuit::PauliHandle{};
			auto result = validate_lowered_program(program, fingerprint());
			REQUIRE_FALSE(result);
			REQUIRE(std::holds_alternative<InstructionIssue>(result.error()));
			CHECK(std::get<InstructionIssue>(result.error()).field ==
			      InstructionField::payloads);
		}
		DYNAMIC_SECTION("payload shape precedes the mask bound for ordinal "
		                << gate.ordinal) {
			auto program = pauli_program(
					gate, {Qubit{static_cast<std::uint32_t>(mask_width)}}, "XX");
			auto result = validate_lowered_program(program, fingerprint());
			REQUIRE_FALSE(result);
			REQUIRE(std::holds_alternative<InstructionIssue>(result.error()));
			auto const& issue = std::get<InstructionIssue>(result.error());
			CHECK(issue.field == InstructionField::pauli_mask);
			CHECK(std::ranges::equal(issue_context(issue),
			                         std::array<std::uint64_t, 2>{2U, 1U}));
		}
	}
}

TEST_CASE("Validated programs gate both planners without native work",
          "[quest_executor_validation][planning][order]") {
	auto program = coordinate_projector_program();
	auto validated = validate_lowered_program(program, fingerprint());
	REQUIRE(validated);
	CHECK(std::addressof(validated->program()) == std::addressof(program));

	auto moved = std::move(*validated);
	CHECK(std::addressof(moved.program()) == std::addressof(program));
	CHECK_FALSE(testing::ValidationLeaseProbe::authorizes(*validated));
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
	SECTION("invalid admission prevents both planners") {
		auto probe = PlannerProbe{};
		auto program = dense_program(mismatched_unitary());
		auto plans = testing::plan_validated_program(program, fingerprint(),
		                                             planner_functions(probe));
		REQUIRE_FALSE(plans);
		CHECK(probe.calls.empty());
	}

	SECTION("valid admission invokes native then scratch exactly once") {
		auto probe = PlannerProbe{};
		auto program = coordinate_projector_program();
		auto plans = testing::plan_validated_program(program, fingerprint(),
		                                             planner_functions(probe));
		REQUIRE(plans);
		CHECK(probe.calls == std::vector{PlannerCall::native_cache,
		                                 PlannerCall::structured_scratch});
		CHECK(std::addressof(plans->validated.program()) ==
		      std::addressof(program));
		CHECK(plans->native_cache ==
		      NativeCachePlan{.dense_entries = 2U, .diagonal_entries = 3U});
		CHECK(plans->structured_scratch ==
		      ScratchPlan{.arities = {4U}, .max_coordinate_controls = 7U});
	}

	SECTION("native planner failure prevents scratch planning") {
		auto const failure = NativeCacheIssue{
				.code = NativeCacheIssueCode::plan_exhausted,
				.bank = NativeCacheBank::dense,
				.current_size = 2U,
				.append_count = 1U,
				.capacity = 2U,
		};
		auto probe = PlannerProbe{
				.calls = {},
				.native_failure = NativeCachePlanError{failure},
				.scratch_failure = std::nullopt,
		};
		auto program = coordinate_projector_program();
		auto plans = testing::plan_validated_program(program, fingerprint(),
		                                             planner_functions(probe));
		REQUIRE_FALSE(plans);
		CHECK(probe.calls == std::vector{PlannerCall::native_cache});
		REQUIRE(std::holds_alternative<NativeCacheIssue>(plans.error()));
		CHECK(std::get<NativeCacheIssue>(plans.error()) == failure);
	}

	SECTION("scratch planner failure follows native planning") {
		auto const failure = ScratchIssue{
				.code = ScratchIssueCode::plan_inconsistent,
				.field = ScratchField::arity,
				.arity = 4U,
		};
		auto probe = PlannerProbe{
				.calls = {},
				.native_failure = std::nullopt,
				.scratch_failure = failure,
		};
		auto program = coordinate_projector_program();
		auto plans = testing::plan_validated_program(program, fingerprint(),
		                                             planner_functions(probe));
		REQUIRE_FALSE(plans);
		CHECK(probe.calls == std::vector{PlannerCall::native_cache,
		                                 PlannerCall::structured_scratch});
		REQUIRE(std::holds_alternative<ScratchIssue>(plans.error()));
		CHECK(std::get<ScratchIssue>(plans.error()) == failure);
	}
}

}  // namespace
}  // namespace qsvt_tools::backend::quest::detail

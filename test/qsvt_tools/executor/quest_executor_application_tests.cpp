#pragma clang diagnostic ignored "-Wc2y-extensions"

#include <backend/quest/detail/apply_instruction.hpp>
#include <backend/quest/detail/execution_context.hpp>
#include <backend/quest/detail/lowering.hpp>

#include <circuit/payloads.hpp>
#include <circuit/values.hpp>
#include <gates/gates.hpp>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <concepts>
#include <cstddef>
#include <expected>
#include <functional>
#include <optional>
#include <ranges>
#include <span>
#include <utility>
#include <variant>
#include <vector>

namespace qsvt_tools::backend::quest::detail {
namespace {

using ClosedNativeCall = std::variant<NativePrimitiveCall,
                                      NativeCompMatr1Call,
                                      NativeCompMatr2Call,
                                      NativeDiagMatr1Call,
                                      NativeDiagMatrCall>;

static_assert(std::same_as<NativeCall, ClosedNativeCall>);

struct RecordingExecutionApi final {
	std::array<NativePrimitive, 8U> calls{};
	std::size_t call_count{};
	std::size_t primitive_call_count{};
	std::size_t diagonal_call_count{};
	std::size_t dense_call_count{};
	std::size_t fail_on{calls.size()};

	[[nodiscard]] auto apply(Qureg, NativeCall const& call)
			-> std::expected<void, NativeError> {
		auto const* primitive = std::get_if<NativePrimitiveCall>(&call);
		auto const* diagonal = std::get_if<NativeDiagMatr1Call>(&call);
		REQUIRE((primitive != nullptr || diagonal != nullptr));
		if (primitive != nullptr) {
			REQUIRE(primitive_call_count < calls.size());
			calls[primitive_call_count++] = primitive->primitive;
		} else {
			++diagonal_call_count;
		}
		auto const ordinal = call_count++;
		if (ordinal == fail_on) {
			return std::unexpected(NativeError{
					.code = NativeErrorCode::operation_failed,
					.operation = NativeOperation::apply,
					.resource = diagonal != nullptr ? NativeResourceKind::diagonal
			                                    : NativeResourceKind::none,
					.attempt_ordinal = ordinal});
		}
		return {};
	}

	[[nodiscard]] auto apply_dense(Qureg,
	                               std::span<int>,
	                               std::span<int>,
	                               std::span<int>,
	                               CompMatr const&)
			-> std::expected<void, NativeError> {
		++dense_call_count;
		return {};
	}
};

static_assert(NativeExecutionApi<RecordingExecutionApi>);

template <class Gate>
[[nodiscard]] auto named_instruction(std::size_t instruction,
                                     gates::Orientation orientation,
                                     NamedOperation operation)
		-> PreparedInstruction {
	return {
			.gate_ordinal = lowering_traits<Gate>::gate_ordinal,
			.instruction_index = instruction,
			.targets = {.offset = 0U, .count = 1U},
			.controls = {},
			.orientation = orientation,
			.dense_mix = DenseMixProfile::none,
			.operation = PreparedNamed{operation},
	};
}

struct EmptyApplicationResources final {
	QuestNativeApi native;
	std::optional<NativeMatrixCache<QuestNativeApi>> cache;
	std::optional<CoordinateCoverCache> coordinate_covers;
	std::optional<CoordinateWorkspace> coordinate;
	std::optional<StructuredScratchPool<QuestNativeApi>> scratch;

	explicit EmptyApplicationResources(
			ScratchPlan const& plan = {},
			circuit::ProjectorHandle const* coordinate_handle = nullptr) {
		auto selected_cache = NativeMatrixCache<QuestNativeApi>::create(native, {});
		REQUIRE(selected_cache);
		cache.emplace(std::move(*selected_cache));
		auto program = LoweredProgram{};
		if (coordinate_handle != nullptr) {
			program.payloads.push_back(*coordinate_handle);
		}
		auto cover_plan = CoordinateCoverCache::plan(program);
		REQUIRE(cover_plan);
		auto selected_covers = CoordinateCoverCache::prepare(*cover_plan);
		REQUIRE(selected_covers);
		coordinate_covers.emplace(std::move(*selected_covers));
		auto selected_coordinate = CoordinateWorkspace::prepare(plan);
		REQUIRE(selected_coordinate);
		coordinate.emplace(std::move(*selected_coordinate));
		auto selected_scratch =
				StructuredScratchPool<QuestNativeApi>::prepare(native, plan);
		REQUIRE(selected_scratch);
		scratch.emplace(std::move(*selected_scratch));
	}
	EmptyApplicationResources(EmptyApplicationResources const&) = delete;
	auto operator=(EmptyApplicationResources const&)
			-> EmptyApplicationResources& = delete;
	EmptyApplicationResources(EmptyApplicationResources&&) = delete;
	auto operator=(EmptyApplicationResources&&)
			-> EmptyApplicationResources& = delete;
};

TEST_CASE(
		"Injected native failure stops a multi-step gate and instruction stream",
		"[quest_executor_execution][native_execution]") {
	auto resources = EmptyApplicationResources{};
	auto api = RecordingExecutionApi{.fail_on = 2U};
	auto buffers = ExecutionBuffers{.targets = {0},
	                                .controls = {},
	                                .states = {},
	                                .structural_controls = {},
	                                .structural_states = {}};
	auto bindings = std::vector<NativeResourceRef>{};
	auto stats = ExecutionStats{};
	auto context = ApplicationContext{
			.qureg = {},
			.execution = NativeExecutionRef{api},
			.bindings = bindings,
			.cache = *resources.cache,
			.coordinate_covers = *resources.coordinate_covers,
			.scratch = *resources.scratch,
			.coordinate = *resources.coordinate,
			.buffers = buffers,
			.fingerprint = {},
			.epsilon = 0.0,
			.stats = stats,
	};
	auto const instructions = std::array{
			named_instruction<gates::PauliX>(0U, gates::Orientation::forward,
	                                     NamedOperation::pauli_x),
			named_instruction<gates::Phase>(1U, gates::Orientation::adjoint,
	                                    NamedOperation::phase_s),
			named_instruction<gates::PauliZ>(2U, gates::Orientation::forward,
	                                     NamedOperation::pauli_z),
	};

	auto applied = apply_prepared_program(instructions, context);
	REQUIRE_FALSE(applied);
	CHECK(applied.error().code == ApplicationFailureCode::native);
	CHECK(applied.error().instruction_index == 1U);
	REQUIRE(std::holds_alternative<NativeError>(applied.error().cause));
	CHECK(std::get<NativeError>(applied.error().cause).code ==
	      NativeErrorCode::operation_failed);
	CHECK(api.call_count == 3U);
	auto const expected =
			std::array{NativePrimitive::pauli_x, NativePrimitive::phase_s,
	               NativePrimitive::phase_s};
	CHECK(std::ranges::equal(std::span{api.calls}.first(api.primitive_call_count),
	                         expected));
}

TEST_CASE("Phase adjoint is exactly three S primitive applications",
          "[quest_executor_execution][native_execution]") {
	auto resources = EmptyApplicationResources{};
	auto api = RecordingExecutionApi{};
	auto buffers = ExecutionBuffers{.targets = {0},
	                                .controls = {},
	                                .states = {},
	                                .structural_controls = {},
	                                .structural_states = {}};
	auto bindings = std::vector<NativeResourceRef>{};
	auto stats = ExecutionStats{};
	auto context = ApplicationContext{
			.qureg = {},
			.execution = NativeExecutionRef{api},
			.bindings = bindings,
			.cache = *resources.cache,
			.coordinate_covers = *resources.coordinate_covers,
			.scratch = *resources.scratch,
			.coordinate = *resources.coordinate,
			.buffers = buffers,
			.fingerprint = {},
			.epsilon = 0.0,
			.stats = stats,
	};
	auto const instruction = named_instruction<gates::Phase>(
			0U, gates::Orientation::adjoint, NamedOperation::phase_s);

	auto applied = apply_prepared_program(std::span{&instruction, 1U}, context);
	REQUIRE(applied);
	CHECK(*applied == 1U);
	CHECK(api.call_count == 3U);
	CHECK(std::ranges::all_of(
			std::span{api.calls}.first(api.primitive_call_count),
			[](auto primitive) { return primitive == NativePrimitive::phase_s; }));
}

TEST_CASE("Coordinate projector failures stop their logical instruction stream",
          "[quest_executor_execution][native_execution][coordinate]") {
	auto projector_handle = circuit::make_projector(circuit::CoordinateProjector{
			.dimension = 4U,
			.basis_indices = {0U, 1U, 2U},
	});
	REQUIRE(projector_handle);
	auto const& projector =
			std::get<circuit::CoordinateProjector>(**projector_handle);
	auto const targets = std::array{circuit::Qubit{1U}, circuit::Qubit{0U}};
	auto const controls = std::array{circuit::Control{circuit::Qubit{2U}, false}};
	auto const projector_instruction = PreparedInstruction{
			.gate_ordinal = lowering_traits<gates::ProjectorPhase>::gate_ordinal,
			.instruction_index = 17U,
			.targets = {.offset = 0U, .count = 2U},
			.controls = {.offset = 0U, .count = 1U},
			.orientation = gates::Orientation::forward,
			.dense_mix = DenseMixProfile::none,
			.operation =
					PreparedCoordinateProjector{
							.decoded =
									DecodedCoordinateProjector{
											.arity = 2U,
											.dimension = 4U,
											.projector_identity = projector_handle->get(),
											.projector = std::cref(projector),
											.targets = targets,
											.controls = controls,
											.transform = ProjectorTransform::phase,
											.values = coordinate_projector_values(
													ProjectorTransform::phase, 0.37,
													gates::Orientation::forward),
									},
							.cover_index = 0U,
							.predicted_native_calls = 3U},
	};
	auto const sentinel = named_instruction<gates::PauliX>(
			18U, gates::Orientation::forward, NamedOperation::pauli_x);
	auto const instructions = std::array{projector_instruction, sentinel};

	for (auto const failure : std::views::iota(std::size_t{}, std::size_t{3U})) {
		CAPTURE(failure);
		auto resources =
				EmptyApplicationResources{ScratchPlan{{}, 2U}, &*projector_handle};
		auto api = RecordingExecutionApi{.fail_on = failure};
		auto buffers = ExecutionBuffers{
				.targets = {1, 0},
				.controls = {2},
				.states = {0},
				.structural_controls = {},
				.structural_states = {},
		};
		auto bindings = std::vector<NativeResourceRef>{};
		auto stats = ExecutionStats{};
		auto context = ApplicationContext{
				.qureg = {},
				.execution = NativeExecutionRef{api},
				.bindings = bindings,
				.cache = *resources.cache,
				.coordinate_covers = *resources.coordinate_covers,
				.scratch = *resources.scratch,
				.coordinate = *resources.coordinate,
				.buffers = buffers,
				.fingerprint = {},
				.epsilon = 0.0,
				.stats = stats,
		};

		auto applied = apply_prepared_program(instructions, context);

		REQUIRE_FALSE(applied);
		CHECK(applied.error().code == ApplicationFailureCode::native);
		CHECK(applied.error().instruction_index == 17U);
		REQUIRE(std::holds_alternative<NativeError>(applied.error().cause));
		CHECK(std::get<NativeError>(applied.error().cause) ==
		      NativeError{NativeErrorCode::operation_failed, NativeOperation::apply,
		                  NativeResourceKind::diagonal, failure});
		CHECK(api.call_count == failure + 1U);
		CHECK(api.diagonal_call_count == failure + 1U);
		CHECK(api.primitive_call_count == 0U);
		CHECK(api.dense_call_count == 0U);
		CHECK(stats.scratch_refills == 0U);
		CHECK(stats.scratch_syncs == 0U);
	}
}

}  // namespace
}  // namespace qsvt_tools::backend::quest::detail

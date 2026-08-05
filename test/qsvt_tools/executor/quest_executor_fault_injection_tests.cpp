#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc2y-extensions"
#endif

#include <backend/quest/detail/execution_context.hpp>
#include <backend/quest/detail/preparation_transaction.hpp>

#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <circuit/payloads.hpp>
#include <circuit/values.hpp>
#include <gates/gates.hpp>

#include <catch2/catch_test_macros.hpp>

#include <Eigen/Core>

#include <array>
#include <climits>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace qsvt_tools::backend::quest {
namespace {

using circuit::Control;
using circuit::Controls;
using circuit::Qubit;
using circuit::RegisterShape;
class ScopedQureg final {
 public:
	explicit ScopedQureg(int qubits) : value_{createQureg(qubits)} {}
	~ScopedQureg() { destroyQureg(value_); }
	ScopedQureg(ScopedQureg const&) = delete;
	auto operator=(ScopedQureg const&) -> ScopedQureg& = delete;
	[[nodiscard]] auto get() noexcept -> Qureg& { return value_; }

 private:
	Qureg value_;
};

template <class Expression>
auto frozen(Expression&& expression, std::uint32_t qubits)
		-> circuit::UnitaryCircuit {
	auto result = circuit::freeze(std::forward<Expression>(expression),
	                              RegisterShape{qubits});
	REQUIRE(result);
	return *result;
}

auto transaction_circuit() -> circuit::UnitaryCircuit {
	auto payload = circuit::make_unitary(Eigen::Matrix2cd::Identity());
	REQUIRE(payload);
	auto diagonal_value = Eigen::Vector2cd{};
	diagonal_value << std::complex<double>{1.0, 0.0},
			std::complex<double>{-1.0, 0.0};
	auto diagonal = circuit::make_diagonal(std::move(diagonal_value));
	REQUIRE(diagonal);
	auto coordinate = circuit::make_projector(circuit::CoordinateProjector{
			.dimension = 4U,
			.basis_indices = {0U, 3U},
	});
	REQUIRE(coordinate);
	auto projector_value = Eigen::Matrix4cd{Eigen::Matrix4cd::Zero()};
	projector_value(0, 0) = 1.0;
	auto dense_payload =
			circuit::make_dense_projector(std::move(projector_value));
	REQUIRE(dense_payload);
	auto dense_projector = circuit::make_projector(
			circuit::DenseProjector{.projector = *dense_payload});
	REQUIRE(dense_projector);
	auto selected = Controls::make(std::array{Control{Qubit{1U}, true}});
	REQUIRE(selected);
	return frozen(
			circuit::sequence(
					circuit::gate(gates::DenseUnitary{{Qubit{0U}}, *payload}),
					circuit::gate(gates::DiagonalUnitary{{Qubit{1U}}, *diagonal}),
					circuit::control(circuit::gate(gates::PauliX{Qubit{0U}}), *selected),
					circuit::gate(
							gates::MultiQubitPhaseFlip{std::vector{Qubit{0U}, Qubit{1U}}}),
					circuit::gate(gates::ProjectorPhase{
							{Qubit{0U}, Qubit{1U}}, *coordinate, circuit::Radians{0.37}}),
					circuit::gate(gates::ProjectorReflection{{Qubit{0U}, Qubit{1U}},
	                                                 *dense_projector})),
			2U);
}

[[nodiscard]] auto incompatible_fingerprint() noexcept
		-> std::expected<circuit::NumericEnvironmentFingerprint,
                     circuit::NumericEnvironmentIssue> {
	auto fingerprint = circuit::capture_numeric_environment();
	if (fingerprint) {
		++fingerprint->proof_model_version;
	}
	return fingerprint;
}

struct PreparationRecord final {
	std::size_t validated_instructions{};
	std::size_t native_plans{};
	std::size_t scratch_plans{};
	std::size_t finalized_storage{};
	std::size_t validation_releases{};
	std::size_t native_publications{};
	bool lease_active_at_release{true};
	std::array<std::size_t, 3U> native_created{};
	std::array<std::size_t, 3U> native_destroyed{};
	bool first_native_create_saw_final_storage{};
	bool scratch_finalized_after_publication{};
	std::size_t native_creates_at_scratch_finalization{};
	std::optional<detail::PreparedStorageIssue> storage_issue;
	std::optional<detail::PreparedStorageSnapshot> finalized_snapshot;
	std::optional<detail::ScratchEntryStorageSnapshot> scratch_snapshot;

	[[nodiscard]] auto total_native_created() const noexcept -> std::size_t {
		return std::ranges::fold_left(native_created, std::size_t{}, std::plus{});
	}

	[[nodiscard]] auto total_native_destroyed() const noexcept -> std::size_t {
		return std::ranges::fold_left(native_destroyed, std::size_t{}, std::plus{});
	}

	[[nodiscard]] auto lifetime_observer() noexcept
			-> detail::NativeLifetimeObserverRef {
		return {
				.context = this,
				.created =
						[](void* context, detail::NativeResourceKind resource) noexcept {
							auto& record = *static_cast<PreparationRecord*>(context);
							if (record.total_native_created() == 0U) {
								auto const snapshot_ready =
										record.finalized_snapshot.has_value();
								record.first_native_create_saw_final_storage =
										record.finalized_storage == 1U && snapshot_ready &&
										record.native_publications == 1U &&
										record.finalized_snapshot->metadata.size > 0U &&
										record.finalized_snapshot->cache.dense.capacity > 0U &&
										record.finalized_snapshot->cache.diagonal.capacity > 0U &&
										record.finalized_snapshot->cache.lookup.capacity > 0U &&
										record.finalized_snapshot->coordinate.controls.capacity >
												0U &&
										record.finalized_snapshot->coordinate.states.capacity > 0U;
							}
							++record.native_created[static_cast<std::size_t>(resource)];
						},
				.destroyed =
						[](void* context, detail::NativeResourceKind resource) noexcept {
							++static_cast<PreparationRecord*>(context)
										->native_destroyed[static_cast<std::size_t>(resource)];
						},
		};
	}

	[[nodiscard]] auto scratch_observer() noexcept
			-> detail::ScratchFactoryObserverRef {
		return {
				.context = this,
				.entries_finalized =
						[](void* context,
		           detail::ScratchEntryStorageSnapshot const& snapshot) noexcept {
							auto& record = *static_cast<PreparationRecord*>(context);
							record.scratch_snapshot = snapshot;
							record.native_creates_at_scratch_finalization =
									record.total_native_created();
							record.scratch_finalized_after_publication =
									record.native_publications == 1U;
						},
		};
	}

	[[nodiscard]] auto observer() noexcept -> detail::PreparationObserverRef {
		return {
				.context = this,
				.validated_instruction =
						[](void* context, std::size_t) noexcept {
							++static_cast<PreparationRecord*>(context)
										->validated_instructions;
						},
				.storage_rejected =
						[](void* context,
		           detail::PreparedStorageIssue const& issue) noexcept {
							auto* record = static_cast<PreparationRecord*>(context);
							record->storage_issue = issue;
						},
				.storage_finalized =
						[](void* context,
		           detail::PreparedStorageSnapshot const& snapshot) noexcept {
							auto& record = *static_cast<PreparationRecord*>(context);
							++record.finalized_storage;
							record.finalized_snapshot = snapshot;
						},
				.validation_released =
						[](void* context, bool active) noexcept {
							auto& record = *static_cast<PreparationRecord*>(context);
							++record.validation_releases;
							record.lease_active_at_release = active;
						},
				.native_publication_started =
						[](void* context) noexcept {
							auto& record = *static_cast<PreparationRecord*>(context);
							++record.native_publications;
						},
		};
	}

	[[nodiscard]] auto planners() noexcept -> detail::ProgramPlannerFunctions {
		return {
				.context = this,
				.native_cache = [](void* context,
		                       detail::ValidatedLoweredProgram const& program)
						-> std::expected<detail::NativeCachePlan,
		                         detail::NativeCachePlanError> {
					++static_cast<PreparationRecord*>(context)->native_plans;
					return detail::plan_native_cache(program);
				},
				.structured_scratch = [](void* context,
		                             detail::ValidatedLoweredProgram const& program)
						-> std::expected<detail::ScratchPlan, detail::ScratchIssue> {
					++static_cast<PreparationRecord*>(context)->scratch_plans;
					return detail::plan_structured_scratch(program);
				},
		};
	}
};

struct FailingColdExecutionApi final {
	PreparationRecord& lifetime;
	std::size_t fail_on_call{};
	std::size_t attempted_calls{};
	std::size_t completed_calls{};
	std::array<detail::NativeResourceKind, 3U> resources{};
	bool failure_saw_live_real_owners{};

	[[nodiscard]] auto apply(Qureg, detail::NativeCall const& call)
			-> std::expected<void, detail::NativeError> {
		auto const resource =
				std::holds_alternative<detail::NativeDiagMatrCall>(call)
						? detail::NativeResourceKind::diagonal
						: detail::NativeResourceKind::none;
		return observe(resource);
	}

	[[nodiscard]] auto apply_dense(Qureg,
	                               std::span<int>,
	                               std::span<int>,
	                               std::span<int>,
	                               CompMatr const&)
			-> std::expected<void, detail::NativeError> {
		return observe(detail::NativeResourceKind::dense);
	}

 private:
	[[nodiscard]] auto observe(detail::NativeResourceKind resource)
			-> std::expected<void, detail::NativeError> {
		REQUIRE(attempted_calls < resources.size());
		resources[attempted_calls] = resource;
		auto const ordinal = attempted_calls++;
		if (ordinal == fail_on_call) {
			auto const dense =
					static_cast<std::size_t>(detail::NativeResourceKind::dense);
			auto const diagonal =
					static_cast<std::size_t>(detail::NativeResourceKind::diagonal);
			failure_saw_live_real_owners = lifetime.scratch_snapshot.has_value() &&
			                               lifetime.scratch_snapshot->size == 1U &&
			                               lifetime.native_created[dense] >= 2U &&
			                               lifetime.native_created[diagonal] >= 1U &&
			                               lifetime.total_native_destroyed() == 0U;
			return std::unexpected(detail::NativeError{
					.code = detail::NativeErrorCode::operation_failed,
					.operation = detail::NativeOperation::apply,
					.resource = resource,
					.attempt_ordinal = ordinal,
			});
		}
		++completed_calls;
		return {};
	}
};

struct ApplyOnlyColdExecutionApi final {
	[[nodiscard]] auto apply(Qureg, detail::NativeCall const&)
			-> std::expected<void, detail::NativeError> {
		return {};
	}
};

template <class Api>
concept ColdInjectableExecutionApi =
		requires(circuit::UnitaryCircuit const& source,
             Qureg& target,
             detail::PreparationControls preparation,
             Api& api) {
			{
				detail::testing::execute_cold(source, target, preparation, api)
			} -> std::same_as<std::expected<ExecutionStats, ExecutionError>>;
		};

static_assert(detail::NativeExecutionApi<ApplyOnlyColdExecutionApi>);
static_assert(!std::constructible_from<detail::NativeExecutionRef,
                                       ApplyOnlyColdExecutionApi&>);
static_assert(!ColdInjectableExecutionApi<ApplyOnlyColdExecutionApi>);
static_assert(detail::NativeExecutionApi<FailingColdExecutionApi>);
static_assert(std::constructible_from<detail::NativeExecutionRef,
                                      FailingColdExecutionApi&>);
static_assert(ColdInjectableExecutionApi<FailingColdExecutionApi>);
static_assert(std::constructible_from<detail::NativeExecutionRef,
                                      detail::QuestExecutionApi&>);

auto controls(PreparationRecord& record,
              detail::PreparedStorageLimits limits = {})
		-> detail::PreparationControls {
	return {
			.storage_limits = limits,
			.planners = record.planners(),
			.observer = record.observer(),
			.native_lifetime = record.lifetime_observer(),
			.scratch_factory = record.scratch_observer(),
	};
}

TEST_CASE("Preparation finalizes storage before native allocation",
          "[quest_executor][fault_injection][transaction]") {
	auto record = PreparationRecord{};
	auto source = transaction_circuit();
	auto prepared = detail::testing::prepare(source, controls(record));
	REQUIRE(prepared);
	CHECK(record.validated_instructions > 0U);
	CHECK(record.native_plans == 1U);
	CHECK(record.scratch_plans == 1U);
	CHECK(record.finalized_storage == 1U);
	CHECK(record.validation_releases == 1U);
	CHECK_FALSE(record.lease_active_at_release);
	CHECK(record.native_publications == 1U);
	CHECK_FALSE(record.storage_issue.has_value());
	CHECK(record.first_native_create_saw_final_storage);
	REQUIRE(record.scratch_snapshot);
	CHECK(record.scratch_snapshot->capacity >= record.scratch_snapshot->size);
	CHECK(record.scratch_finalized_after_publication);
	CHECK(record.total_native_created() >
	      record.native_creates_at_scratch_finalization);
}

TEST_CASE("Published preparation retains no content-catalog backing",
          "[quest_executor][fault_injection][transaction][content]") {
	auto source = transaction_circuit();
	auto prepared = QuESTExecutor{}.prepare(source);
	REQUIRE(prepared);
	CHECK_FALSE(detail::testing::content_catalog_active(*prepared));
	CHECK(detail::testing::content_catalog_backing_blocks(*prepared) == 0U);
}

TEST_CASE("Content-ID exhaustion rejects preparation before publication",
          "[quest_executor][fault_injection][transaction][content]") {
	auto record = PreparationRecord{};
	auto source = transaction_circuit();
	auto constrained = controls(record);
	constrained.content_catalog_limits.max_content_ids = 1U;
	auto prepared = detail::testing::prepare(source, constrained);
	REQUIRE_FALSE(prepared);
	CHECK(prepared.error().code == PrepareErrorCode::size_overflow);
	CHECK(prepared.error().detail.find("content catalog") != std::string::npos);
	CHECK(record.native_publications == 0U);
}

TEST_CASE("Oversized register admission stops before both planners",
          "[quest_executor][fault_injection][validation]") {
	auto source =
			circuit::freeze(circuit::sequence(),
	                    RegisterShape{static_cast<std::uint32_t>(INT_MAX) + 1U});
	REQUIRE(source);
	auto record = PreparationRecord{};
	auto prepared = detail::testing::prepare(*source, controls(record));
	REQUIRE_FALSE(prepared);
	CHECK(prepared.error().code == PrepareErrorCode::size_overflow);
	CHECK(record.validated_instructions == 0U);
	CHECK(record.native_plans == 0U);
	CHECK(record.scratch_plans == 0U);
	CHECK(record.finalized_storage == 0U);
}

TEST_CASE("Preparation applies each prepared-storage limit before allocation",
          "[quest_executor][fault_injection][storage]") {
	constexpr auto banks = std::array{
			detail::PreparedStorageBank::bindings,
			detail::PreparedStorageBank::metadata,
			detail::PreparedStorageBank::targets,
			detail::PreparedStorageBank::controls,
			detail::PreparedStorageBank::states,
			detail::PreparedStorageBank::structural_controls,
			detail::PreparedStorageBank::structural_states,
			detail::PreparedStorageBank::coordinate_cover_entries,
			detail::PreparedStorageBank::coordinate_cover_cubes,
	};
	for (auto const bank : banks) {
		for (auto const limit : {detail::PreparedStorageLimit::elements,
		                         detail::PreparedStorageLimit::bytes}) {
			DYNAMIC_SECTION(static_cast<unsigned>(bank)
			                << "/" << static_cast<unsigned>(limit)) {
				auto limits = detail::PreparedStorageLimits{};
				if (limit == detail::PreparedStorageLimit::elements) {
					limits[bank].elements = 0U;
				} else {
					limits[bank].bytes = 0U;
				}
				auto record = PreparationRecord{};
				auto source = transaction_circuit();
				auto prepared =
						detail::testing::prepare(source, controls(record, limits));
				REQUIRE_FALSE(prepared);
				CHECK(prepared.error().code == PrepareErrorCode::size_overflow);
				REQUIRE(record.storage_issue);
				CHECK(record.storage_issue->bank == bank);
				CHECK(record.storage_issue->limit == limit);
				CHECK(record.storage_issue->requested > 0U);
				CHECK(record.storage_issue->element_size > 0U);
				CHECK(record.storage_issue->capacity == 0U);
				CHECK(record.finalized_storage == 0U);
				CHECK(record.native_plans == 1U);
				CHECK(record.scratch_plans == 1U);
			}
		}
	}
}

TEST_CASE("Nonstructural dynamic gates reserve no structural workspace",
          "[quest_executor][fault_injection][storage][structural]") {
	auto targets = std::vector<Qubit>(64U);
	std::ranges::transform(
			std::views::iota(std::uint32_t{0U}, std::uint32_t{64U}), targets.begin(),
			[](std::uint32_t value) { return Qubit{value}; });
	auto pauli = circuit::make_pauli_word(std::string(64U, 'I'));
	REQUIRE(pauli);
	auto source = frozen(
			circuit::gate(gates::PauliString{std::move(targets), *pauli}), 64U);
	auto record = PreparationRecord{};
	auto prepared = detail::testing::prepare(source, controls(record));
	REQUIRE(prepared);
	auto const snapshot = detail::testing::storage_snapshot(*prepared);
	CHECK(snapshot.structural_controls.size == 0U);
	CHECK(snapshot.structural_controls.capacity == 0U);
	CHECK(snapshot.structural_states.size == 0U);
	CHECK(snapshot.structural_states.capacity == 0U);
}

TEST_CASE("Prepared operand slices are checked before span construction",
          "[quest_executor][fault_injection][preflight][slice]") {
	auto const values = std::array{3, 5, 8};
	auto valid = detail::checked_prepared_slice(std::span<int const>{values},
	                                            detail::Slice32{1U, 2U});
	REQUIRE(valid);
	CHECK(std::ranges::equal(*valid, std::array{5, 8}));

	auto past_end = detail::checked_prepared_slice(std::span<int const>{values},
	                                               detail::Slice32{4U, 0U});
	REQUIRE_FALSE(past_end);
	CHECK(past_end.error() == detail::PreparedSliceIssue{4U, 0U, 3U});

	auto oversized = detail::checked_prepared_slice(std::span<int const>{values},
	                                                detail::Slice32{2U, 2U});
	REQUIRE_FALSE(oversized);
	CHECK(oversized.error() == detail::PreparedSliceIssue{2U, 2U, 3U});
}

TEST_CASE("Scratch use evidence transfers exactly into execution counters",
          "[quest_executor][fault_injection][scratch][counters]") {
	auto const baseline = ExecutionStats{
			.instructions_applied = 7U,
			.preparation_storage_blocks = 8U,
			.application_storage_blocks = 9U,
			.native_matrix_compilations = 10U,
			.scratch_refills = 11U,
			.scratch_syncs = 12U,
	};
	for (auto const use :
	     {detail::ScratchUseStats{0U, 0U}, detail::ScratchUseStats{1U, 0U},
	      detail::ScratchUseStats{1U, 1U}}) {
		auto const result = detail::with_scratch_use(baseline, use);
		CHECK(result.instructions_applied == baseline.instructions_applied);
		CHECK(result.preparation_storage_blocks ==
		      baseline.preparation_storage_blocks);
		CHECK(result.application_storage_blocks ==
		      baseline.application_storage_blocks);
		CHECK(result.native_matrix_compilations ==
		      baseline.native_matrix_compilations);
		CHECK(result.scratch_refills == baseline.scratch_refills + use.refills);
		CHECK(result.scratch_syncs == baseline.scratch_syncs + use.syncs);
	}
}

TEST_CASE("Prepared preflight rejects corrupted operands without mutation",
          "[quest_executor][fault_injection][preflight][corruption]") {
	auto selected = Controls::make(std::array{Control{Qubit{1U}, true}});
	REQUIRE(selected);
	auto source = frozen(
			circuit::control(circuit::gate(gates::PauliX{Qubit{0U}}), *selected), 2U);
	constexpr auto faults = std::array{
			detail::testing::PreparedPreflightFault::malformed_target_slice,
			detail::testing::PreparedPreflightFault::target_out_of_range,
			detail::testing::PreparedPreflightFault::control_out_of_range,
			detail::testing::PreparedPreflightFault::target_control_overlap,
	};
	for (auto const fault : faults) {
		DYNAMIC_SECTION(static_cast<unsigned>(fault)) {
			auto prepared = QuESTExecutor{}.prepare(source);
			REQUIRE(prepared);
			REQUIRE(detail::testing::inject_preflight_fault(*prepared, fault));
			ScopedQureg target{2};
			initPlusState(target.get());
			auto const before = getQuregAmps(target.get(), 0, 4);
			auto executed = prepared->execute(target.get());
			REQUIRE_FALSE(executed);
			CHECK(executed.error().code ==
			      ExecutionErrorCode::invalid_prepared_circuit);
			CHECK(executed.error().instruction_index == 0U);
			CHECK(getQuregAmps(target.get(), 0, 4) == before);
		}
	}
}

TEST_CASE("Numeric fingerprint mismatches retain their instruction",
          "[quest_executor][fault_injection][mapping][fingerprint]") {
	auto payload = circuit::testing::make_unitary_with_capture(
			Eigen::Matrix2cd::Identity(), circuit::ValidationTolerance{},
			&incompatible_fingerprint);
	REQUIRE(payload);
	auto source =
			frozen(circuit::gate(gates::DenseUnitary{{Qubit{0U}}, *payload}), 1U);

	auto prepared = QuESTExecutor{}.prepare(source);
	REQUIRE_FALSE(prepared);
	CHECK(prepared.error().code ==
	      PrepareErrorCode::quest_validation_incompatible);
	CHECK(prepared.error().instruction_index == 0U);
	CHECK(prepared.error().detail.find("field=coefficient") != std::string::npos);
	CHECK(prepared.error().detail.find("context=[0, 0]") != std::string::npos);
}

TEST_CASE("Prepared storage remains immutable across warm execution",
          "[quest_executor][fault_injection][storage][warm]") {
	auto record = PreparationRecord{};
	auto source = transaction_circuit();
	auto prepared = detail::testing::prepare(source, controls(record));
	REQUIRE(prepared);
	auto const native_created_after_preparation = record.native_created;
	auto const native_destroyed_after_preparation = record.native_destroyed;
	auto const before = detail::testing::storage_snapshot(*prepared);
	CHECK(prepared->stats().live_native_handles > 0U);
	CHECK(detail::testing::scratch_pristine(*prepared));
	REQUIRE(record.finalized_snapshot);
	CHECK(record.finalized_snapshot->bindings == before.bindings);
	CHECK(record.finalized_snapshot->metadata == before.metadata);
	CHECK(record.finalized_snapshot->targets == before.targets);
	CHECK(record.finalized_snapshot->controls == before.controls);
	CHECK(record.finalized_snapshot->states == before.states);
	CHECK(record.finalized_snapshot->structural_controls ==
	      before.structural_controls);
	CHECK(record.finalized_snapshot->structural_states ==
	      before.structural_states);
	CHECK(record.finalized_snapshot->coordinate == before.coordinate);
	CHECK(record.finalized_snapshot->cache.dense.data_identity ==
	      before.cache.dense.data_identity);
	CHECK(record.finalized_snapshot->cache.dense.capacity ==
	      before.cache.dense.capacity);
	CHECK(record.finalized_snapshot->cache.lookup.data_identity ==
	      before.cache.lookup.data_identity);
	CHECK(record.finalized_snapshot->cache.lookup.capacity ==
	      before.cache.lookup.capacity);
	CHECK(before.scratch.entries.size > 0U);

	ScopedQureg target{2};
	initZeroState(target.get());
	REQUIRE(prepared->execute(target.get()));
	CHECK(record.native_created == native_created_after_preparation);
	CHECK(record.native_destroyed == native_destroyed_after_preparation);
	CHECK(detail::testing::storage_snapshot(*prepared) == before);
	initZeroState(target.get());
	REQUIRE(prepared->execute(target.get()));
	CHECK(record.native_created == native_created_after_preparation);
	CHECK(record.native_destroyed == native_destroyed_after_preparation);
	CHECK(detail::testing::storage_snapshot(*prepared) == before);
	CHECK_FALSE(detail::testing::scratch_pristine(*prepared));
}

TEST_CASE("Cold execution releases native owners before returning",
          "[quest_executor][fault_injection][lifetime][cold]") {
	SECTION("success") {
		auto record = PreparationRecord{};
		auto source = transaction_circuit();
		ScopedQureg target{2};
		initZeroState(target.get());
		auto executed =
				detail::testing::execute_cold(source, target.get(), controls(record));
		REQUIRE(executed);
		CHECK(record.first_native_create_saw_final_storage);
		REQUIRE(record.scratch_snapshot);
		CHECK(record.scratch_snapshot->size == 1U);
		CHECK(record.native_created[static_cast<std::size_t>(
							detail::NativeResourceKind::dense)] > 0U);
		CHECK(record.native_created[static_cast<std::size_t>(
							detail::NativeResourceKind::diagonal)] > 0U);
		CHECK(record.native_created == record.native_destroyed);
		CHECK(record.total_native_created() == record.total_native_destroyed());
	}

	SECTION("preflight failure") {
		auto record = PreparationRecord{};
		auto source = transaction_circuit();
		ScopedQureg target{1};
		initPlusState(target.get());
		auto const before = getQuregAmps(target.get(), 0, 2);
		auto executed =
				detail::testing::execute_cold(source, target.get(), controls(record));
		REQUIRE_FALSE(executed);
		CHECK(executed.error().code == ExecutionErrorCode::insufficient_qubits);
		CHECK(getQuregAmps(target.get(), 0, 2) == before);
		CHECK(record.first_native_create_saw_final_storage);
		CHECK(record.native_created == record.native_destroyed);
		CHECK(record.total_native_created() == record.total_native_destroyed());
	}

	SECTION("injected application failure") {
		auto record = PreparationRecord{};
		auto source = transaction_circuit();
		ScopedQureg target{2};
		initPlusState(target.get());
		auto application = FailingColdExecutionApi{
				.lifetime = record,
				.fail_on_call = 2U,
		};

		auto executed = detail::testing::execute_cold(
				source, target.get(), controls(record), application);

		REQUIRE_FALSE(executed);
		CHECK(executed.error().code ==
		      ExecutionErrorCode::invalid_prepared_circuit);
		CHECK(executed.error().instruction_index == 2U);
		CHECK(application.attempted_calls == 3U);
		CHECK(application.completed_calls == 2U);
		CHECK(application.resources ==
		      std::array{detail::NativeResourceKind::dense,
		                 detail::NativeResourceKind::diagonal,
		                 detail::NativeResourceKind::none});
		CHECK(application.failure_saw_live_real_owners);
		REQUIRE(record.scratch_snapshot);
		CHECK(record.scratch_snapshot->size == 1U);
		CHECK(record.native_created[static_cast<std::size_t>(
							detail::NativeResourceKind::dense)] > 0U);
		CHECK(record.native_created[static_cast<std::size_t>(
							detail::NativeResourceKind::diagonal)] > 0U);
		CHECK(record.native_created == record.native_destroyed);
		CHECK(record.total_native_created() == record.total_native_destroyed());
	}
}

}  // namespace
}  // namespace qsvt_tools::backend::quest

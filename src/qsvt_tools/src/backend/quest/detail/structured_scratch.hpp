#pragma once

#include "application_key.hpp"
#include "native_api.hpp"
#include "native_resource.hpp"
#include "projector_values.hpp"
#include "validation.hpp"

#include <circuit/payloads.hpp>
#include <circuit/values.hpp>
#include <gates/traits.hpp>

#include <quest.h>

#include <algorithm>
#include <bit>
#include <cassert>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <ranges>
#include <span>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace qsvt_tools::backend::quest::detail {

class CertifiedCompMatrRef;
struct ProofContext;

enum class ScratchIssueCode : std::uint8_t {
	size_overflow,
	plan_inconsistent,
};

enum class ScratchField : std::uint8_t {
	instruction,
	arity,
	projector_payload,
	matrix_dimension,
	matrix_elements,
	element_bytes,
	resident_bytes,
	entries,
	generation,
	qubit_value,
	coordinate_basis,
	coordinate_controls,
	coordinate_states,
	coordinate_workspace,
	coordinate_cover_entries,
	coordinate_cover_cubes,
};

struct ScratchIssue final {
	ScratchIssueCode code{};
	ScratchField field{};
	std::uint32_t arity{};
	std::size_t current_size{};
	std::size_t append_count{};
	std::size_t capacity{};
	auto operator==(ScratchIssue const&) const -> bool = default;
};

using ScratchError = std::variant<NativeError, ScratchIssue>;

struct ScratchPlan final {
	std::vector<std::uint32_t> arities;
	std::size_t max_coordinate_controls{};
	auto operator==(ScratchPlan const&) const -> bool = default;
};

[[nodiscard]] auto plan_structured_scratch(ValidatedLoweredProgram const&)
		-> std::expected<ScratchPlan, ScratchIssue>;
[[nodiscard]] auto validate_scratch_plan(ScratchPlan const&)
		-> std::expected<void, ScratchIssue>;

namespace testing {

struct ScratchLimits final {
	std::size_t max_native_arity{};
	std::size_t max_dimension_exponent{};
	std::size_t max_element_exponent{};
	std::size_t max_element_bytes{};
	std::size_t max_resident_bytes{};
	std::size_t max_entries{};
	std::size_t max_coordinate_controls{};
	std::size_t max_control_buffer{};
	std::size_t max_state_buffer{};
	std::size_t max_requested_control_bytes{};
	std::size_t max_requested_state_bytes{};
	std::size_t max_requested_workspace_bytes{};
	std::size_t max_entry_capacity_bytes{};
	std::size_t max_actual_control_bytes{};
	std::size_t max_actual_state_bytes{};
	std::size_t max_actual_workspace_bytes{};
};

[[nodiscard]] auto plan_structured_scratch(ValidatedLoweredProgram const&,
                                           ScratchLimits const&)
		-> std::expected<ScratchPlan, ScratchIssue>;
[[nodiscard]] auto validate_scratch_plan(ScratchPlan const&,
                                         ScratchLimits const&)
		-> std::expected<void, ScratchIssue>;
[[nodiscard]] auto production_scratch_limits() noexcept -> ScratchLimits;

struct ScratchPoolProbe;
struct StructuredStorageProbe;

}  // namespace testing

using ProjectorMatrixView =
		std::variant<std::reference_wrapper<circuit::IsometryPayload const>,
                 std::reference_wrapper<circuit::DenseProjectorPayload const>>;

struct DecodedStructuredProjector final {
	std::uint32_t arity{};
	std::size_t dimension{};
	std::size_t matrix_bytes{};
	ProjectorMatrixView matrix;
	ProjectorTransform transform{};
	ProjectorView projector_view{};
	ProjectorCoefficients coefficients{};
};

struct DecodedCoordinateProjector final {
	std::uint32_t arity{};
	std::size_t dimension{};
	std::reference_wrapper<circuit::CoordinateProjector const> projector;
	std::span<circuit::Qubit const> targets;
	std::span<circuit::Control const> controls;
	ProjectorTransform transform{};
	CoordinateProjectorValues values{};
};

using DecodedProjector =
		std::variant<DecodedStructuredProjector, DecodedCoordinateProjector>;

[[nodiscard]] auto decode_projector(LoweredProgram const&,
                                    std::size_t instruction) noexcept
		-> std::expected<DecodedProjector, ScratchIssue>;

namespace testing {

[[nodiscard]] auto decode_projector(LoweredProgram const&,
                                    std::size_t instruction,
                                    ScratchLimits const&) noexcept
		-> std::expected<DecodedProjector, ScratchIssue>;

}  // namespace testing

[[nodiscard]] auto structured_element(DecodedStructuredProjector const&,
                                      std::size_t row,
                                      std::size_t column) noexcept -> qcomp;

struct StructuredScratchStats final {
	std::size_t allocations{};
	std::size_t resident_qcomp_bytes{};
	std::size_t largest_qcomp_bytes{};
	std::size_t entry_capacity_bytes{};
	auto operator==(StructuredScratchStats const&) const -> bool = default;
};

struct ScratchUseStats final {
	std::size_t refills{};
	std::size_t syncs{};
	auto operator==(ScratchUseStats const&) const -> bool = default;
};

struct ScratchEntryStorageSnapshot final {
	void const* data_identity{};
	std::size_t size{};
	std::size_t capacity{};
	std::size_t element_bytes{};
	auto operator==(ScratchEntryStorageSnapshot const&) const -> bool = default;
};

struct ScratchFactoryObserverRef final {
	void* context{};
	void (*entries_finalized)(void*,
	                          ScratchEntryStorageSnapshot const&) noexcept {};

	void finalize_entries(
			ScratchEntryStorageSnapshot const& snapshot) const noexcept {
		if (entries_finalized != nullptr) {
			entries_finalized(context, snapshot);
		}
	}
};

template <class Matrix>
class SynchronizedScratchRef final {
 public:
	std::uint64_t const* content_generation_identity{};
	std::uint64_t const* ready_generation_identity{};
	bool const* ready_identity{};
	std::uint64_t generation{};
	ApplicationKey application{};

 private:
	SynchronizedScratchRef(Matrix const& matrix,
	                       UnitaryFlagIdentity flag_identity,
	                       std::uint64_t const* content_identity,
	                       std::uint64_t const* ready_generation,
	                       bool const* readiness,
	                       std::uint64_t selected_generation,
	                       ApplicationKey selected_application) noexcept
			: content_generation_identity{content_identity},
				ready_generation_identity{ready_generation},
				ready_identity{readiness},
				generation{selected_generation},
				application{selected_application},
				matrix_{std::addressof(matrix)},
				flag_identity_{flag_identity} {}
	Matrix const* matrix_{};
	UnitaryFlagIdentity flag_identity_;

	template <NativeCompMatrApi Api>
	friend class StructuredScratchPool;
	friend struct testing::ScratchPoolProbe;
	friend struct testing::StructuredStorageProbe;
	friend auto bind_scratch_certificate(SynchronizedScratchRef<CompMatr> const&,
	                                     ProofContext) noexcept
			-> CertifiedCompMatrRef;
};

template <NativeCompMatrApi Api>
class StructuredScratchPool;

namespace testing {

template <NativeCompMatrApi Api>
[[nodiscard]] auto prepare_scratch_pool(Api&,
                                        ScratchPlan const&,
                                        ScratchLimits const&)
		-> std::expected<StructuredScratchPool<Api>, ScratchError>;

}  // namespace testing

template <NativeCompMatrApi Api>
class StructuredScratchPool final {
 public:
	[[nodiscard]] static auto prepare(Api& api,
	                                  ScratchPlan const& plan,
	                                  ScratchFactoryObserverRef observer = {})
			-> std::expected<StructuredScratchPool, ScratchError>;
	[[nodiscard]] auto refill_and_sync(LoweredProgram const& program,
	                                   std::size_t instruction,
	                                   ScratchUseStats& stats)
			-> std::expected<SynchronizedScratchRef<typename Api::CompMatrix>,
	                     ScratchError>;
	[[nodiscard]] auto refill_and_sync(DecodedStructuredProjector const&,
	                                   ApplicationKey const&,
	                                   ScratchUseStats&)
			-> std::expected<SynchronizedScratchRef<typename Api::CompMatrix>,
	                     ScratchError>;
	[[nodiscard]] auto stats() const noexcept -> StructuredScratchStats {
		return stats_;
	}

	~StructuredScratchPool() noexcept { clear(); }
	StructuredScratchPool(StructuredScratchPool&& other) noexcept
			: api_{std::exchange(other.api_, nullptr)},
				entries_{std::move(other.entries_)},
				stats_{std::exchange(other.stats_, {})},
				direct_catalog_{std::move(other.direct_catalog_)} {
		assert(other.entries_.empty());
	}
	StructuredScratchPool(StructuredScratchPool const&) = delete;
	auto operator=(StructuredScratchPool&&) -> StructuredScratchPool& = delete;
	auto operator=(StructuredScratchPool const&)
			-> StructuredScratchPool& = delete;

 private:
	struct ScratchEntry final {
		std::uint32_t arity{};
		std::optional<UniqueNativeCompMatr<Api>> matrix;
		std::uint64_t content_generation{};
		std::uint64_t ready_generation{};
		bool ready{};
	};

	explicit StructuredScratchPool(Api& api,
	                               std::vector<ScratchEntry>&& entries,
	                               StructuredScratchStats stats) noexcept
			: api_{std::addressof(api)},
				entries_{std::move(entries)},
				stats_{stats} {}

	[[nodiscard]] static auto prepare_with_limits(Api&,
	                                              ScratchPlan const&,
	                                              testing::ScratchLimits const&,
	                                              ScratchFactoryObserverRef = {})
			-> std::expected<StructuredScratchPool, ScratchError>;

	void clear() noexcept {
		while (!entries_.empty()) {
			entries_.pop_back();
		}
		api_ = nullptr;
	}

	Api* api_{};
	std::vector<ScratchEntry> entries_;
	StructuredScratchStats stats_{};
	std::unique_ptr<PreparationContentCatalog> direct_catalog_;

	template <NativeCompMatrApi OtherApi>
	friend auto testing::prepare_scratch_pool(OtherApi&,
	                                          ScratchPlan const&,
	                                          testing::ScratchLimits const&)
			-> std::expected<StructuredScratchPool<OtherApi>, ScratchError>;
	friend struct testing::ScratchPoolProbe;
	friend struct testing::StructuredStorageProbe;
};

struct CoordinateWorkspaceStats final {
	std::size_t control_capacity{};
	std::size_t state_capacity{};
	std::size_t capacity_bytes{};
	auto operator==(CoordinateWorkspaceStats const&) const -> bool = default;
};

/** One disjoint Boolean cube over logical target-bit positions. */
struct CoordinateCube final {
	std::size_t fixed_mask{};
	std::size_t fixed_bits{};
	auto operator==(CoordinateCube const&) const -> bool = default;
};

struct CoordinateCoverEntry final {
	ContentId content{};
	circuit::ProjectorHandle projector;
	Slice32 cubes{};
	std::size_t dimension{};
	std::size_t selected_count{};
	auto operator==(CoordinateCoverEntry const&) const -> bool = default;
};

struct CoordinateCoverPlanEntry final {
	ContentId content{};
	circuit::ProjectorHandle projector;
	auto operator==(CoordinateCoverPlanEntry const&) const -> bool = default;
};

/**
 * Preparation-only sorted identity plan retaining one owning handle per unique
 * coordinate projector. Its vector capacity is transient and is not part of
 * resident prepared-host storage telemetry.
 */
struct CoordinateCoverPlan final {
	std::vector<CoordinateCoverPlanEntry> entries;
	std::size_t unique_entries{};
	std::size_t cube_capacity{};
	std::size_t coordinate_instructions{};
	std::size_t cache_hits{};
	std::size_t uncompressed_selected_count{};
	auto operator==(CoordinateCoverPlan const&) const -> bool = default;
};

struct CoordinateCoverCacheStats final {
	std::size_t unique_entries{};
	std::size_t cubes{};
	std::size_t cube_capacity{};
	std::size_t cache_hits{};
	std::size_t uncompressed_selected_count{};
	auto operator==(CoordinateCoverCacheStats const&) const -> bool = default;
};

class CoordinateCoverCache final {
 public:
	[[nodiscard]] static auto plan(LoweredProgram const&)
			-> std::expected<CoordinateCoverPlan, ScratchIssue>;
	[[nodiscard]] static auto plan(LoweredProgram const&,
	                               PreparationContentCatalog&)
			-> std::expected<CoordinateCoverPlan, ScratchIssue>;
	[[nodiscard]] static auto prepare(CoordinateCoverPlan const&)
			-> std::expected<CoordinateCoverCache, ScratchIssue>;
	[[nodiscard]] auto find(ContentId content) const noexcept
			-> std::optional<std::size_t>;
	[[nodiscard]] auto entry(std::size_t index) const noexcept
			-> CoordinateCoverEntry const&;
	[[nodiscard]] auto cubes(std::size_t index) const noexcept
			-> std::span<CoordinateCube const>;
	[[nodiscard]] auto stats() const noexcept -> CoordinateCoverCacheStats;

	CoordinateCoverCache(CoordinateCoverCache&&) noexcept = default;
	CoordinateCoverCache(CoordinateCoverCache const&) = delete;
	auto operator=(CoordinateCoverCache&&) -> CoordinateCoverCache& = delete;
	auto operator=(CoordinateCoverCache const&) -> CoordinateCoverCache& = delete;

 private:
	CoordinateCoverCache(std::vector<CoordinateCoverEntry>&& entries,
	                     std::vector<CoordinateCube>&& cubes,
	                     std::size_t cache_hits,
	                     std::size_t uncompressed_selected_count) noexcept
			: entries_{std::move(entries)},
				cubes_{std::move(cubes)},
				cache_hits_{cache_hits},
				uncompressed_selected_count_{uncompressed_selected_count} {}

	std::vector<CoordinateCoverEntry> entries_;
	std::vector<CoordinateCube> cubes_;
	std::size_t cache_hits_{};
	std::size_t uncompressed_selected_count_{};

	friend struct testing::StructuredStorageProbe;
};

class CoordinateWorkspace;

[[nodiscard]] auto make_diag1(qcomp zero, qcomp one) noexcept -> DiagMatr1;
[[nodiscard]] auto predicted_coordinate_native_calls(
		DecodedCoordinateProjector const&,
		std::span<CoordinateCube const>) noexcept -> std::size_t;

struct CoordinateStep final {
	DiagMatr1 matrix{};
	int pivot{};
	std::span<int> controls;
	std::span<int> states;
};

template <class Sink>
concept CoordinateSink = requires(Sink& sink, CoordinateStep const& step) {
	{ sink(step) } -> std::same_as<std::expected<void, NativeError>>;
};

template <CoordinateSink Sink>
[[nodiscard]] auto emit_coordinate(DecodedCoordinateProjector const&,
                                   std::span<CoordinateCube const>,
                                   CoordinateWorkspace&,
                                   Sink&&) -> std::expected<void, ScratchError>;

namespace testing {

struct CoordinateCoverPlanWork final {
	std::size_t payloads_scanned{};
	std::size_t content_id_lookups{};
};

[[nodiscard]] auto plan_coordinate_cover(LoweredProgram const&,
                                         PreparationContentCatalog&,
                                         CoordinateCoverPlanWork&)
		-> std::expected<CoordinateCoverPlan, ScratchIssue>;

[[nodiscard]] auto prepare_coordinate_workspace(ScratchPlan const&,
                                                ScratchLimits const&)
		-> std::expected<CoordinateWorkspace, ScratchIssue>;
[[nodiscard]] auto compile_coordinate_cover(circuit::CoordinateProjector const&)
		-> std::vector<CoordinateCube>;

}  // namespace testing

class CoordinateWorkspace final {
 public:
	[[nodiscard]] static auto prepare(ScratchPlan const&)
			-> std::expected<CoordinateWorkspace, ScratchIssue>;
	[[nodiscard]] auto stats() const noexcept -> CoordinateWorkspaceStats {
		return stats_;
	}

	CoordinateWorkspace(CoordinateWorkspace&& other) noexcept
			: controls_{std::move(other.controls_)},
				states_{std::move(other.states_)},
				stats_{std::exchange(other.stats_, {})} {
		assert(other.controls_.empty());
		assert(other.states_.empty());
	}
	CoordinateWorkspace(CoordinateWorkspace const&) = delete;
	auto operator=(CoordinateWorkspace&&) -> CoordinateWorkspace& = delete;
	auto operator=(CoordinateWorkspace const&) -> CoordinateWorkspace& = delete;

 private:
	explicit CoordinateWorkspace(std::vector<int>&& controls,
	                             std::vector<int>&& states,
	                             CoordinateWorkspaceStats stats) noexcept
			: controls_{std::move(controls)},
				states_{std::move(states)},
				stats_{stats} {}

	[[nodiscard]] static auto prepare_with_limits(ScratchPlan const&,
	                                              testing::ScratchLimits const&)
			-> std::expected<CoordinateWorkspace, ScratchIssue>;

	std::vector<int> controls_;
	std::vector<int> states_;
	CoordinateWorkspaceStats stats_{};

	friend auto testing::prepare_coordinate_workspace(
			ScratchPlan const&,
			testing::ScratchLimits const&)
			-> std::expected<CoordinateWorkspace, ScratchIssue>;
	friend struct testing::StructuredStorageProbe;
	template <CoordinateSink Sink>
	friend auto emit_coordinate(DecodedCoordinateProjector const&,
	                            std::span<CoordinateCube const>,
	                            CoordinateWorkspace&,
	                            Sink&&) -> std::expected<void, ScratchError>;
};

namespace testing {

struct StructuredVectorStorageSnapshot final {
	void const* data_identity{};
	std::size_t size{};
	std::size_t capacity{};
	std::size_t element_bytes{};
	auto operator==(StructuredVectorStorageSnapshot const&) const
			-> bool = default;
};

struct CoordinateStorageSnapshot final {
	StructuredVectorStorageSnapshot controls{};
	StructuredVectorStorageSnapshot states{};
	auto operator==(CoordinateStorageSnapshot const&) const -> bool = default;
};

struct CoordinateCoverStorageSnapshot final {
	StructuredVectorStorageSnapshot entries{};
	StructuredVectorStorageSnapshot cubes{};
	auto operator==(CoordinateCoverStorageSnapshot const&) const
			-> bool = default;
};

struct ScratchStorageSnapshot final {
	StructuredVectorStorageSnapshot entries{};
	auto operator==(ScratchStorageSnapshot const&) const -> bool = default;
};

struct StructuredStorageProbe final {
	[[nodiscard]] static auto snapshot(CoordinateCoverCache const& cache) noexcept
			-> CoordinateCoverStorageSnapshot {
		return {
				.entries = {cache.entries_.data(), cache.entries_.size(),
		                cache.entries_.capacity(), sizeof(CoordinateCoverEntry)},
				.cubes = {cache.cubes_.data(), cache.cubes_.size(),
		              cache.cubes_.capacity(), sizeof(CoordinateCube)},
		};
	}
	[[nodiscard]] static auto snapshot(
			CoordinateWorkspace const& workspace) noexcept
			-> CoordinateStorageSnapshot {
		return {
				.controls = {workspace.controls_.data(), workspace.controls_.size(),
		                 workspace.controls_.capacity(), sizeof(int)},
				.states = {workspace.states_.data(), workspace.states_.size(),
		               workspace.states_.capacity(), sizeof(int)},
		};
	}

	template <NativeCompMatrApi Api>
	[[nodiscard]] static auto snapshot(
			StructuredScratchPool<Api> const& pool) noexcept
			-> ScratchStorageSnapshot {
		using Entry = typename StructuredScratchPool<Api>::ScratchEntry;
		return {.entries = {pool.entries_.data(), pool.entries_.size(),
		                    pool.entries_.capacity(), sizeof(Entry)}};
	}

	template <NativeCompMatrApi Api>
	[[nodiscard]] static auto pristine(
			StructuredScratchPool<Api> const& pool) noexcept -> bool {
		return std::ranges::all_of(pool.entries_, [](auto const& entry) {
			return entry.content_generation == 0U && entry.ready_generation == 0U &&
			       !entry.ready;
		});
	}

	template <NativeCompMatrApi Api>
	[[nodiscard]] static auto content_catalog_active(
			StructuredScratchPool<Api> const& pool) noexcept -> bool {
		return pool.direct_catalog_ != nullptr;
	}

	template <NativeCompMatrApi Api>
	[[nodiscard]] static auto content_catalog_backing_blocks(
			StructuredScratchPool<Api> const& pool) noexcept -> std::size_t {
		return pool.direct_catalog_ != nullptr
		           ? ContentCatalogProbe::backing_blocks(*pool.direct_catalog_)
		           : 0U;
	}
};

}  // namespace testing

namespace scratch_detail {

[[nodiscard]] constexpr auto scratch_error(ScratchIssue issue) noexcept
		-> ScratchError {
	return ScratchError{std::in_place_type<ScratchIssue>, issue};
}

[[nodiscard]] constexpr auto checked_bytes(std::size_t count,
                                           std::size_t element_size,
                                           std::size_t limit,
                                           ScratchField field,
                                           std::uint32_t arity = 0U) noexcept
		-> std::expected<std::size_t, ScratchIssue> {
	if (element_size != 0U && count > limit / element_size) {
		return std::unexpected(ScratchIssue{ScratchIssueCode::size_overflow, field,
		                                    arity, count, element_size, limit});
	}
	return count * element_size;
}

[[nodiscard]] constexpr auto checked_sum(std::size_t left,
                                         std::size_t right,
                                         std::size_t limit,
                                         ScratchField field,
                                         std::uint32_t arity = 0U) noexcept
		-> std::expected<std::size_t, ScratchIssue> {
	if (left > limit || right > limit - left) {
		return std::unexpected(ScratchIssue{ScratchIssueCode::size_overflow, field,
		                                    arity, left, right, limit});
	}
	return left + right;
}

}  // namespace scratch_detail

template <NativeCompMatrApi Api>
auto StructuredScratchPool<Api>::prepare(Api& api,
                                         ScratchPlan const& plan,
                                         ScratchFactoryObserverRef observer)
		-> std::expected<StructuredScratchPool, ScratchError> {
	return prepare_with_limits(api, plan, testing::production_scratch_limits(),
	                           observer);
}

template <NativeCompMatrApi Api>
auto StructuredScratchPool<Api>::prepare_with_limits(
		Api& api,
		ScratchPlan const& plan,
		testing::ScratchLimits const& limits,
		ScratchFactoryObserverRef observer)
		-> std::expected<StructuredScratchPool, ScratchError> {
	auto entries = std::vector<ScratchEntry>{};
	auto active_limits = limits;
	active_limits.max_entries =
			std::min(active_limits.max_entries, entries.max_size());
	if (auto valid = testing::validate_scratch_plan(plan, active_limits);
	    !valid) {
		return std::unexpected(scratch_detail::scratch_error(valid.error()));
	}

	entries.reserve(plan.arities.size());
	auto const capacity = entries.capacity();
	auto const entry_capacity_bytes = scratch_detail::checked_bytes(
			capacity, sizeof(ScratchEntry), active_limits.max_entry_capacity_bytes,
			ScratchField::entries);
	if (!entry_capacity_bytes) {
		return std::unexpected(
				scratch_detail::scratch_error(entry_capacity_bytes.error()));
	}

	auto result_stats = StructuredScratchStats{
			.allocations = plan.arities.size(),
			.entry_capacity_bytes = *entry_capacity_bytes,
	};
	std::ranges::transform(plan.arities, std::back_inserter(entries),
	                       [](std::uint32_t arity) {
													 return ScratchEntry{
															 .arity = arity,
															 .matrix = std::nullopt,
															 .content_generation = 0U,
															 .ready_generation = 0U,
															 .ready = false,
													 };
												 });
	observer.finalize_entries(ScratchEntryStorageSnapshot{
			.data_identity = entries.data(),
			.size = entries.size(),
			.capacity = entries.capacity(),
			.element_bytes = sizeof(ScratchEntry),
	});
	for (auto& entry : entries) {
		auto const arity = entry.arity;
		auto const exponent = static_cast<std::size_t>(arity) * 2U;
		auto const matrix_bytes = scratch_detail::checked_bytes(
				std::size_t{1} << exponent, sizeof(qcomp),
				active_limits.max_element_bytes, ScratchField::element_bytes, arity);
		assert(matrix_bytes);
		auto const resident = scratch_detail::checked_sum(
				result_stats.resident_qcomp_bytes, *matrix_bytes,
				active_limits.max_resident_bytes, ScratchField::resident_bytes, arity);
		assert(resident);
		result_stats.resident_qcomp_bytes = *resident;
		result_stats.largest_qcomp_bytes =
				std::max(result_stats.largest_qcomp_bytes, *matrix_bytes);

		auto matrix = UniqueNativeCompMatr<Api>::create(api, arity);
		if (!matrix) {
			while (!entries.empty()) {
				entries.pop_back();
			}
			return std::unexpected(
					ScratchError{std::in_place_type<NativeError>, matrix.error()});
		}
		entry.matrix.emplace(std::move(*matrix));
	}
	return StructuredScratchPool{api, std::move(entries), result_stats};
}

template <NativeCompMatrApi Api>
auto StructuredScratchPool<Api>::refill_and_sync(LoweredProgram const& program,
                                                 std::size_t instruction,
                                                 ScratchUseStats& use_stats)
		-> std::expected<SynchronizedScratchRef<typename Api::CompMatrix>,
                     ScratchError> {
	auto decoded = decode_projector(program, instruction);
	if (!decoded) {
		return std::unexpected(scratch_detail::scratch_error(decoded.error()));
	}
	if (!std::holds_alternative<DecodedStructuredProjector>(*decoded)) {
		auto const& coordinate = std::get<DecodedCoordinateProjector>(*decoded);
		return std::unexpected(scratch_detail::scratch_error(ScratchIssue{
				ScratchIssueCode::plan_inconsistent, ScratchField::projector_payload,
				coordinate.arity, 0U, 1U, 0U}));
	}
	auto const& request = std::get<DecodedStructuredProjector>(*decoded);
	auto const& lowered = program.instructions[instruction];
	assert(lowered.payloads.count == 2U);
	auto const phase = request.transform == ProjectorTransform::phase
	                       ? program.scalars[lowered.scalars.offset]
	                       : 0.0;
	if (direct_catalog_ == nullptr) {
		direct_catalog_ = std::make_unique<PreparationContentCatalog>();
	}
	auto const content = std::visit(
			[&](auto const& matrix) {
				using Payload = std::remove_cvref_t<decltype(matrix.get())>;
				if constexpr (std::same_as<Payload, circuit::IsometryPayload>) {
					return direct_catalog_->intern(std::get<circuit::IsometryHandle>(
							program.payloads[lowered.payloads.offset + 1U]));
				} else {
					return direct_catalog_->intern(
							std::get<circuit::DenseProjectorHandle>(
									program.payloads[lowered.payloads.offset + 1U]));
				}
			},
			request.matrix);
	if (!content) {
		return std::unexpected(scratch_detail::scratch_error(ScratchIssue{
				ScratchIssueCode::size_overflow, ScratchField::projector_payload,
				request.arity, content.error().current_size, 1U,
				content.error().capacity}));
	}
	auto const key = structured_projector_application_key(
			*content, phase, lowered.orientation, request.projector_view,
			request.transform);
	return refill_and_sync(request, key, use_stats);
}

template <NativeCompMatrApi Api>
auto StructuredScratchPool<Api>::refill_and_sync(
		DecodedStructuredProjector const& request,
		ApplicationKey const& application,
		ScratchUseStats& use_stats)
		-> std::expected<SynchronizedScratchRef<typename Api::CompMatrix>,
                     ScratchError> {
	auto entry = std::ranges::lower_bound(entries_, request.arity, {},
	                                      &ScratchEntry::arity);
	if (entry == entries_.end() || entry->arity != request.arity) {
		return std::unexpected(scratch_detail::scratch_error(
				ScratchIssue{ScratchIssueCode::plan_inconsistent, ScratchField::entries,
		                 request.arity, 0U, 1U, entries_.size()}));
	}
	if (entry->content_generation == std::numeric_limits<std::uint64_t>::max()) {
		return std::unexpected(scratch_detail::scratch_error(
				ScratchIssue{ScratchIssueCode::size_overflow, ScratchField::generation,
		                 request.arity, std::numeric_limits<std::uint64_t>::max(),
		                 1U, std::numeric_limits<std::uint64_t>::max()}));
	}

	entry->ready = false;
	assert(api_ != nullptr);
	assert(entry->matrix.has_value());
	api_->invalidate_comp_unitary(entry->matrix->get());
	++entry->content_generation;
	for (std::size_t row = 0U; row < request.dimension; ++row) {
		for (std::size_t column = 0U; column < request.dimension; ++column) {
			if (auto written =
			        api_->write_comp(entry->matrix->get(), row, column,
			                         structured_element(request, row, column));
			    !written) {
				return std::unexpected(
						ScratchError{std::in_place_type<NativeError>, written.error()});
			}
		}
	}
	++use_stats.refills;
	if (auto synchronized = api_->sync_comp(entry->matrix->get());
	    !synchronized) {
		return std::unexpected(
				ScratchError{std::in_place_type<NativeError>, synchronized.error()});
	}
	++use_stats.syncs;
	entry->ready_generation = entry->content_generation;
	entry->ready = true;
	return SynchronizedScratchRef<typename Api::CompMatrix>{
			entry->matrix->get(),
			entry->matrix->unitary_flag_identity(),
			std::addressof(entry->content_generation),
			std::addressof(entry->ready_generation),
			std::addressof(entry->ready),
			entry->ready_generation,
			application,
	};
}

namespace testing {

template <NativeCompMatrApi Api>
auto prepare_scratch_pool(Api& api,
                          ScratchPlan const& plan,
                          ScratchLimits const& limits)
		-> std::expected<StructuredScratchPool<Api>, ScratchError> {
	return StructuredScratchPool<Api>::prepare_with_limits(api, plan, limits);
}

}  // namespace testing

template <CoordinateSink Sink>
auto emit_coordinate(DecodedCoordinateProjector const& decoded,
                     std::span<CoordinateCube const> cover,
                     CoordinateWorkspace& workspace,
                     Sink&& sink) -> std::expected<void, ScratchError> {
	auto const outer = decoded.controls.size();
	auto const derived = static_cast<std::size_t>(decoded.arity) - 1U;
	if (outer > std::numeric_limits<std::size_t>::max() - derived) {
		return std::unexpected(scratch_detail::scratch_error(ScratchIssue{
				ScratchIssueCode::plan_inconsistent, ScratchField::coordinate_workspace,
				decoded.arity, outer, derived, workspace.controls_.size()}));
	}
	auto const combined = outer + derived;
	if (combined > workspace.controls_.size() ||
	    combined > workspace.states_.size()) {
		return std::unexpected(scratch_detail::scratch_error(ScratchIssue{
				ScratchIssueCode::plan_inconsistent, ScratchField::coordinate_workspace,
				decoded.arity, workspace.controls_.size(), combined,
				workspace.states_.size()}));
	}

	for (std::size_t index = 0U; index < outer; ++index) {
		workspace.controls_[index] =
				static_cast<int>(decoded.controls[index].qubit.value);
		workspace.states_[index] = decoded.controls[index].on ? 1 : 0;
	}
	auto const identity = qcomp{1.0, 0.0};
	auto const selected_value = decoded.values.baseline * decoded.values.relative;
	auto emit =
			[&](DiagMatr1 matrix, std::size_t pivot_bit,
	        std::size_t control_count) -> std::expected<void, ScratchError> {
		auto const step = CoordinateStep{
				.matrix = matrix,
				.pivot = static_cast<int>(decoded.targets[pivot_bit].value),
				.controls = {workspace.controls_.data(), control_count},
				.states = {workspace.states_.data(), control_count},
		};
		if (auto result = sink(step); !result) {
			return std::unexpected(
					ScratchError{std::in_place_type<NativeError>, result.error()});
		}
		return {};
	};
	auto emit_uniform = [&](qcomp value) -> std::expected<void, ScratchError> {
		if (value == identity) {
			return {};
		}
		return emit(make_diag1(value, value), 0U, outer);
	};

	if (cover.empty()) {
		return emit_uniform(decoded.values.baseline);
	}
	if (cover.size() == 1U && cover.front().fixed_mask == 0U) {
		return emit_uniform(selected_value);
	}
	if (cover.size() == 1U && std::has_single_bit(cover.front().fixed_mask)) {
		auto const cube = cover.front();
		auto const pivot_bit =
				static_cast<std::size_t>(std::countr_zero(cube.fixed_mask));
		auto const selected_on = (cube.fixed_bits & cube.fixed_mask) != 0U;
		auto const matrix =
				selected_on ? make_diag1(decoded.values.baseline, selected_value)
										: make_diag1(selected_value, decoded.values.baseline);
		if (matrix.elems[0] == identity && matrix.elems[1] == identity) {
			return {};
		}
		return emit(matrix, pivot_bit, outer);
	}

	if (auto baseline = emit_uniform(decoded.values.baseline); !baseline) {
		return baseline;
	}
	if (decoded.values.relative == identity) {
		return {};
	}
	auto const full_mask = decoded.dimension - 1U;
	for (auto const cube : cover) {
		auto const free_mask = full_mask & ~cube.fixed_mask;
		auto const pivot_bit =
				free_mask != 0U ? static_cast<std::size_t>(std::countr_zero(free_mask))
												: 0U;
		auto control_count = outer;
		for (auto const bit :
		     std::views::iota(std::size_t{}, decoded.targets.size())) {
			if ((cube.fixed_mask & (std::size_t{1U} << bit)) == 0U ||
			    bit == pivot_bit) {
				continue;
			}
			workspace.controls_[control_count] =
					static_cast<int>(decoded.targets[bit].value);
			workspace.states_[control_count] =
					(cube.fixed_bits & (std::size_t{1U} << bit)) != 0U ? 1 : 0;
			++control_count;
		}
		auto const matrix = free_mask != 0U ? make_diag1(decoded.values.relative,
		                                                 decoded.values.relative)
		                    : (cube.fixed_bits & std::size_t{1U}) != 0U
		                        ? make_diag1(identity, decoded.values.relative)
		                        : make_diag1(decoded.values.relative, identity);
		if (auto result = emit(matrix, pivot_bit, control_count); !result) {
			return result;
		}
	}
	return {};
}

}  // namespace qsvt_tools::backend::quest::detail

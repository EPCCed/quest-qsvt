#pragma once

#include "application_identity.hpp"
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
	ApplicationIdentity application{};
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
	                          ScratchEntryStorageSnapshot const&) noexcept{};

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
	ApplicationIdentity application{};

 private:
	SynchronizedScratchRef(Matrix const& matrix,
	                       UnitaryFlagIdentity flag_identity,
	                       std::uint64_t const* content_identity,
	                       std::uint64_t const* ready_generation,
	                       bool const* readiness,
	                       std::uint64_t selected_generation,
	                       ApplicationIdentity selected_application) noexcept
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
				stats_{std::exchange(other.stats_, {})} {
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

class CoordinateWorkspace;

[[nodiscard]] auto make_diag1(qcomp zero, qcomp one) noexcept -> DiagMatr1;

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
                                   CoordinateWorkspace&,
                                   Sink&&) -> std::expected<void, ScratchError>;

namespace testing {

[[nodiscard]] auto prepare_coordinate_workspace(ScratchPlan const&,
                                                ScratchLimits const&)
		-> std::expected<CoordinateWorkspace, ScratchIssue>;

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

struct ScratchStorageSnapshot final {
	StructuredVectorStorageSnapshot entries{};
	auto operator==(ScratchStorageSnapshot const&) const -> bool = default;
};

struct StructuredStorageProbe final {
	[[nodiscard]] static auto snapshot(
			CoordinateWorkspace const& workspace) noexcept
			-> CoordinateStorageSnapshot {
		return {
				.controls =
						{workspace.controls_.data(), workspace.controls_.size(),
						 workspace.controls_.capacity(), sizeof(int)},
				.states =
						{workspace.states_.data(), workspace.states_.size(),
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
			return entry.content_generation == 0U &&
			       entry.ready_generation == 0U && !entry.ready;
		});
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
	return refill_and_sync(std::get<DecodedStructuredProjector>(*decoded),
	                       use_stats);
}

template <NativeCompMatrApi Api>
auto StructuredScratchPool<Api>::refill_and_sync(
		DecodedStructuredProjector const& request,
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
	if (auto synchronized = api_->sync_comp(entry->matrix->get()); !synchronized) {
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
			request.application,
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
	for (std::size_t index = 1U; index < decoded.targets.size(); ++index) {
		workspace.controls_[outer + index - 1U] =
				static_cast<int>(decoded.targets[index].value);
	}

	auto const pivot = static_cast<int>(decoded.targets[0].value);
	auto baseline_step = CoordinateStep{
			.matrix = make_diag1(decoded.values.baseline, decoded.values.baseline),
			.pivot = pivot,
			.controls = {workspace.controls_.data(), outer},
			.states = {workspace.states_.data(), outer},
	};
	if (auto result = sink(baseline_step); !result) {
		return std::unexpected(
				ScratchError{std::in_place_type<NativeError>, result.error()});
	}

	for (auto const basis : decoded.projector.get().basis_indices) {
		for (std::size_t bit = 1U; bit < decoded.targets.size(); ++bit) {
			workspace.states_[outer + bit - 1U] =
					((basis >> bit) & std::size_t{1}) == 0U ? 0 : 1;
		}
		auto const selected = (basis & std::size_t{1}) != 0U;
		auto relative_step = CoordinateStep{
				.matrix = selected
		                  ? make_diag1(qcomp{1.0, 0.0}, decoded.values.relative)
		                  : make_diag1(decoded.values.relative, qcomp{1.0, 0.0}),
				.pivot = pivot,
				.controls = {workspace.controls_.data(), combined},
				.states = {workspace.states_.data(), combined},
		};
		if (auto result = sink(relative_step); !result) {
			return std::unexpected(
					ScratchError{std::in_place_type<NativeError>, result.error()});
		}
	}
	return {};
}

}  // namespace qsvt_tools::backend::quest::detail

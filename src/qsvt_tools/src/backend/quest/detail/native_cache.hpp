#pragma once

#include "native_api.hpp"
#include "native_resource.hpp"
#include "unitary_certificate.hpp"
#include "validation.hpp"

#include <algorithm>
#include <bit>
#include <cassert>
#include <climits>
#include <compare>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace qsvt_tools::backend::quest::detail {

enum class NativeCacheBank : std::uint8_t {
	dense,
	diagonal,
	lookup,
};

enum class NativeCacheIssueCode : std::uint8_t {
	size_overflow,
	plan_exhausted,
};

struct NativeCacheIssue final {
	NativeCacheIssueCode code{};
	NativeCacheBank bank{};
	std::size_t current_size{};
	std::size_t append_count{};
	std::size_t capacity{};
	auto operator==(NativeCacheIssue const&) const -> bool = default;
};

using NativeCachePlanError = std::variant<NativeCacheIssue, PayloadIssue>;
using NativeCacheError =
		std::variant<NativeError, NativeCacheIssue, PayloadIssue>;

struct NativeCachePlan final {
	std::size_t dense_entries{};
	std::size_t diagonal_entries{};
	auto operator==(NativeCachePlan const&) const -> bool = default;
};

[[nodiscard]] auto plan_native_cache(ValidatedLoweredProgram const&) noexcept
		-> std::expected<NativeCachePlan, NativeCachePlanError>;

struct SaturatingSize final {
	std::size_t value{};
	bool overflow{};
	auto operator==(SaturatingSize const&) const -> bool = default;
};

[[nodiscard]] constexpr auto saturating_add(std::size_t left,
                                            std::size_t right) noexcept
		-> SaturatingSize {
	auto const maximum = std::numeric_limits<std::size_t>::max();
	if (right > maximum - left) {
		return {maximum, true};
	}
	return {left + right, false};
}

[[nodiscard]] constexpr auto saturating_multiply(std::size_t left,
                                                 std::size_t right) noexcept
		-> SaturatingSize {
	auto const maximum = std::numeric_limits<std::size_t>::max();
	if (left != 0U && right > maximum / left) {
		return {maximum, true};
	}
	return {left * right, false};
}

struct NativeCacheCapacityInput final {
	std::size_t dense_capacity{};
	std::size_t dense_element_bytes{};
	std::size_t diagonal_capacity{};
	std::size_t diagonal_element_bytes{};
	std::size_t lookup_capacity{};
	std::size_t lookup_element_bytes{};
	auto operator==(NativeCacheCapacityInput const&) const -> bool = default;
};

struct NativeCacheCapacityBytes final {
	std::size_t dense_owner_capacity_bytes{};
	std::size_t diagonal_owner_capacity_bytes{};
	std::size_t lookup_capacity_bytes{};
	bool overflow{};
	auto operator==(NativeCacheCapacityBytes const&) const -> bool = default;
};

[[nodiscard]] constexpr auto native_cache_capacity_bytes(
		NativeCacheCapacityInput input) noexcept -> NativeCacheCapacityBytes {
	auto const dense =
			saturating_multiply(input.dense_capacity, input.dense_element_bytes);
	auto const diagonal = saturating_multiply(input.diagonal_capacity,
	                                          input.diagonal_element_bytes);
	auto const lookup =
			saturating_multiply(input.lookup_capacity, input.lookup_element_bytes);
	return {
			.dense_owner_capacity_bytes = dense.value,
			.diagonal_owner_capacity_bytes = diagonal.value,
			.lookup_capacity_bytes = lookup.value,
			.overflow = dense.overflow || diagonal.overflow || lookup.overflow,
	};
}

struct NativeMatrixCacheStats final {
	std::size_t native_matrix_compilations{};
	std::size_t native_matrix_cache_hits{};
	std::size_t dense_native_matrices{};
	std::size_t diagonal_native_matrices{};
	std::size_t dense_owner_capacity_bytes{};
	std::size_t diagonal_owner_capacity_bytes{};
	std::size_t lookup_capacity_bytes{};
	std::size_t native_host_element_bytes{};
	std::size_t peak_native_host_element_bytes{};
	std::size_t live_native_handles{};
	bool host_arithmetic_overflow{};
	bool overflow{};
	auto operator==(NativeMatrixCacheStats const&) const -> bool = default;
};

template <class Api>
	requires NativeCompMatrApi<Api> && NativeDiagMatrApi<Api>
class NativeMatrixCache;

class DenseNativeIndex final {
 public:
	[[nodiscard]] constexpr auto value() const noexcept -> std::uint32_t {
		return value_;
	}
	auto operator<=>(DenseNativeIndex const&) const = default;

 private:
	explicit constexpr DenseNativeIndex(std::uint32_t value) noexcept
			: value_{value} {}
	std::uint32_t value_{};

	template <class Api>
		requires NativeCompMatrApi<Api> && NativeDiagMatrApi<Api>
	friend class NativeMatrixCache;
};

class DiagonalNativeIndex final {
 public:
	[[nodiscard]] constexpr auto value() const noexcept -> std::uint32_t {
		return value_;
	}
	auto operator<=>(DiagonalNativeIndex const&) const = default;

 private:
	explicit constexpr DiagonalNativeIndex(std::uint32_t value) noexcept
			: value_{value} {}
	std::uint32_t value_{};

	template <class Api>
		requires NativeCompMatrApi<Api> && NativeDiagMatrApi<Api>
	friend class NativeMatrixCache;
};

using NativeResourceRef =
		std::variant<std::monostate, DenseNativeIndex, DiagonalNativeIndex>;

namespace testing {

struct NativeCacheLimits final {
	std::size_t entry_limit{std::numeric_limits<std::uint32_t>::max()};
	std::size_t dense_max_size{std::numeric_limits<std::size_t>::max()};
	std::size_t diagonal_max_size{std::numeric_limits<std::size_t>::max()};
	std::size_t lookup_max_size{std::numeric_limits<std::size_t>::max()};
	std::size_t next_index_limit{std::numeric_limits<std::uint32_t>::max()};
	std::size_t native_arity_limit{static_cast<std::size_t>(INT_MAX)};
	bool operator==(NativeCacheLimits const&) const = default;
};

struct NativeCacheProbe;

}  // namespace testing

namespace native_cache_detail {

struct NativeLookupEntry final {
	NativeMatrixKey key{};
	NativeResourceRef resource{};
};

static_assert(std::is_nothrow_move_constructible_v<NativeMatrixKey>);
static_assert(std::is_nothrow_move_constructible_v<DenseNativeIndex>);
static_assert(std::is_nothrow_move_constructible_v<DiagonalNativeIndex>);
static_assert(std::is_nothrow_move_constructible_v<NativeResourceRef>);
static_assert(std::is_nothrow_move_constructible_v<NativeLookupEntry>);
static_assert(std::is_nothrow_constructible_v<NativeMatrixKey,
                                              ContentId,
                                              NativeRepresentation,
                                              gates::Orientation>);
static_assert(
		std::is_nothrow_constructible_v<NativeResourceRef, DenseNativeIndex>);
static_assert(
		std::is_nothrow_constructible_v<NativeResourceRef, DiagonalNativeIndex>);
static_assert(std::is_nothrow_constructible_v<NativeLookupEntry,
                                              NativeMatrixKey,
                                              NativeResourceRef>);

[[nodiscard]] inline auto validate_plan(
		NativeCachePlan plan,
		testing::NativeCacheLimits limits) noexcept
		-> std::expected<NativeCachePlan, NativeCacheIssue> {
	if (plan.dense_entries > limits.entry_limit) {
		return std::unexpected(NativeCacheIssue{
				.code = NativeCacheIssueCode::size_overflow,
				.bank = NativeCacheBank::dense,
				.current_size = 0U,
				.append_count = plan.dense_entries,
				.capacity = limits.entry_limit,
		});
	}
	if (plan.diagonal_entries > limits.entry_limit) {
		return std::unexpected(NativeCacheIssue{
				.code = NativeCacheIssueCode::size_overflow,
				.bank = NativeCacheBank::diagonal,
				.current_size = 0U,
				.append_count = plan.diagonal_entries,
				.capacity = limits.entry_limit,
		});
	}
	auto const lookup = saturating_add(plan.dense_entries, plan.diagonal_entries);
	if (lookup.overflow || lookup.value > limits.entry_limit) {
		return std::unexpected(NativeCacheIssue{
				.code = NativeCacheIssueCode::size_overflow,
				.bank = NativeCacheBank::lookup,
				.current_size = plan.dense_entries,
				.append_count = plan.diagonal_entries,
				.capacity = lookup.overflow ? std::numeric_limits<std::size_t>::max()
		                                : limits.entry_limit,
		});
	}
	if (plan.dense_entries > limits.dense_max_size) {
		return std::unexpected(NativeCacheIssue{
				.code = NativeCacheIssueCode::size_overflow,
				.bank = NativeCacheBank::dense,
				.current_size = 0U,
				.append_count = plan.dense_entries,
				.capacity = limits.dense_max_size,
		});
	}
	if (plan.diagonal_entries > limits.diagonal_max_size) {
		return std::unexpected(NativeCacheIssue{
				.code = NativeCacheIssueCode::size_overflow,
				.bank = NativeCacheBank::diagonal,
				.current_size = 0U,
				.append_count = plan.diagonal_entries,
				.capacity = limits.diagonal_max_size,
		});
	}
	if (lookup.value > limits.lookup_max_size) {
		return std::unexpected(NativeCacheIssue{
				.code = NativeCacheIssueCode::size_overflow,
				.bank = NativeCacheBank::lookup,
				.current_size = 0U,
				.append_count = lookup.value,
				.capacity = limits.lookup_max_size,
		});
	}
	return plan;
}

inline void add_stat(NativeMatrixCacheStats& stats,
                     std::size_t NativeMatrixCacheStats::* field,
                     std::size_t amount) noexcept {
	auto const sum = saturating_add(stats.*field, amount);
	stats.*field = sum.value;
	stats.overflow = stats.overflow || sum.overflow;
	stats.host_arithmetic_overflow =
			stats.host_arithmetic_overflow ||
			(sum.overflow &&
	     field == &NativeMatrixCacheStats::native_host_element_bytes);
}

inline void record_capacity_bytes(NativeMatrixCacheStats& stats,
                                  NativeCacheCapacityBytes bytes) noexcept {
	stats.dense_owner_capacity_bytes = bytes.dense_owner_capacity_bytes;
	stats.diagonal_owner_capacity_bytes = bytes.diagonal_owner_capacity_bytes;
	stats.lookup_capacity_bytes = bytes.lookup_capacity_bytes;
	stats.host_arithmetic_overflow =
			stats.host_arithmetic_overflow || bytes.overflow;
	stats.overflow = stats.overflow || bytes.overflow;
}

[[nodiscard]] inline auto native_value(std::complex<double> value) noexcept
		-> qcomp {
	return {value.real(), value.imag()};
}

[[nodiscard]] inline auto dense_arity(
		circuit::UnitaryHandle const& payload) noexcept -> std::size_t {
	assert(payload != nullptr);
	auto const rows = static_cast<std::size_t>(payload->value().rows());
	assert(rows > 0U);
	assert(std::has_single_bit(rows));
	return static_cast<std::size_t>(std::countr_zero(rows));
}

[[nodiscard]] inline auto diagonal_arity(
		circuit::DiagonalHandle const& payload) noexcept -> std::size_t {
	assert(payload != nullptr);
	auto const elements = static_cast<std::size_t>(payload->value().size());
	assert(elements > 0U);
	assert(std::has_single_bit(elements));
	return static_cast<std::size_t>(std::countr_zero(elements));
}

}  // namespace native_cache_detail

template <class Api>
	requires NativeCompMatrApi<Api> && NativeDiagMatrApi<Api>
class NativeMatrixCache final {
 public:
	[[nodiscard]] static auto create(
			Api& api,
			NativeCachePlan plan,
			ContentCatalogLimits content_catalog_limits = {})
			-> std::expected<NativeMatrixCache, NativeCacheError> {
		NativeMatrixCache cache{api, plan, content_catalog_limits};
		auto limits = testing::NativeCacheLimits{};
		limits.dense_max_size = cache.dense_.max_size();
		limits.diagonal_max_size = cache.diagonal_.max_size();
		limits.lookup_max_size = cache.lookup_.max_size();
		return std::move(cache).reserve(limits);
	}

	~NativeMatrixCache() noexcept {
		while (!dense_.empty()) {
			dense_.pop_back();
		}
		while (!diagonal_.empty()) {
			diagonal_.pop_back();
		}
	}

	NativeMatrixCache(NativeMatrixCache const&) = delete;
	auto operator=(NativeMatrixCache const&) -> NativeMatrixCache& = delete;

	NativeMatrixCache(NativeMatrixCache&& other) noexcept
			: api_{std::exchange(other.api_, nullptr)},
				dense_capacity_{std::exchange(other.dense_capacity_, 0U)},
				diagonal_capacity_{std::exchange(other.diagonal_capacity_, 0U)},
				lookup_capacity_{std::exchange(other.lookup_capacity_, 0U)},
				stats_{std::exchange(other.stats_, NativeMatrixCacheStats{})},
				catalog_{std::move(other.catalog_)} {
		dense_.swap(other.dense_);
		diagonal_.swap(other.diagonal_);
		lookup_.swap(other.lookup_);
		other.catalog_.reset();
	}

	auto operator=(NativeMatrixCache&&) -> NativeMatrixCache& = delete;

	[[nodiscard]] auto get_or_compile(circuit::UnitaryHandle const& payload,
	                                  gates::Orientation orientation)
			-> std::expected<DenseNativeIndex, NativeCacheError> {
		return get_or_compile_dense(payload, orientation,
		                            testing::NativeCacheLimits{});
	}

	[[nodiscard]] auto get_or_compile(circuit::DiagonalHandle const& payload,
	                                  gates::Orientation orientation)
			-> std::expected<DiagonalNativeIndex, NativeCacheError> {
		return get_or_compile_diagonal(payload, orientation,
		                               testing::NativeCacheLimits{});
	}

	[[nodiscard]] auto diagonal_at(DiagonalNativeIndex index) const noexcept ->
			typename Api::DiagMatrix const& {
		assert(index.value() < diagonal_.size());
		return diagonal_[index.value()].get();
	}

	[[nodiscard]] auto dense_application_key(
			circuit::UnitaryHandle const& payload,
			gates::Orientation orientation)
			-> std::expected<ApplicationKey, PayloadIssue> {
		auto classified =
				classify_native_request(PreparedPayloadHandle{payload}, 0U);
		if (!classified) {
			return std::unexpected(classified.error());
		}
		assert(classified->has_value());
		assert((*classified)->representation == NativeRepresentation::dense);
		assert(catalog_.has_value());
		return detail::dense_application_key(known_content_id(payload),
		                                     orientation);
	}

	template <class Handle>
	[[nodiscard]] auto content_id(Handle const& payload) -> ContentId {
		return known_content_id(payload);
	}

	[[nodiscard]] auto catalog_payloads(
			std::span<PreparedPayloadHandle const> payloads)
			-> std::expected<void, ContentCatalogIssue> {
		auto counts = ContentCatalogCounts{};
		for (auto const& payload : payloads) {
			std::visit(
					[&](auto const& handle) {
						using Handle = std::remove_cvref_t<decltype(handle)>;
						if constexpr (std::same_as<Handle, circuit::UnitaryHandle>) {
							++counts.unitaries;
						} else if constexpr (std::same_as<Handle,
				                                      circuit::IsometryHandle>) {
							++counts.isometries;
						} else if constexpr (std::same_as<Handle,
				                                      circuit::DiagonalHandle>) {
							++counts.diagonals;
						} else if constexpr (std::same_as<Handle, circuit::PauliHandle>) {
							++counts.paulis;
						} else if constexpr (std::same_as<Handle,
				                                      circuit::DenseProjectorHandle>) {
							++counts.dense_projectors;
						} else if constexpr (std::same_as<Handle,
				                                      circuit::ProjectorHandle>) {
							if (handle &&
					        std::holds_alternative<circuit::CoordinateProjector>(
											*handle)) {
								++counts.coordinate_projectors;
							}
						}
					},
					payload);
		}
		assert(catalog_.has_value());
		catalog_->reserve(counts);
		for (auto const& payload : payloads) {
			auto interned = std::visit(
					[&](auto const& handle) {
						using Handle = std::remove_cvref_t<decltype(handle)>;
						if constexpr (!std::same_as<Handle, circuit::ProjectorHandle>) {
							assert(handle != nullptr);
							auto id = catalog_->intern(handle);
							if (!id) {
								return std::expected<void, ContentCatalogIssue>{
										std::unexpected(id.error())};
							}
						} else if (handle &&
				               std::holds_alternative<circuit::CoordinateProjector>(
													 *handle)) {
							auto id = catalog_->intern(handle);
							if (!id) {
								return std::expected<void, ContentCatalogIssue>{
										std::unexpected(id.error())};
							}
						}
						return std::expected<void, ContentCatalogIssue>{};
					},
					payload);
			if (!interned) {
				return interned;
			}
		}
		return {};
	}

	[[nodiscard]] auto active_content_catalog() noexcept
			-> PreparationContentCatalog& {
		assert(catalog_.has_value());
		return *catalog_;
	}

	void release_content_catalog() noexcept { catalog_.reset(); }

	[[nodiscard]] auto bind_dense_certificate(DenseNativeIndex index,
	                                          ProofContext context) const noexcept
			-> CertifiedCompMatrRef
		requires std::same_as<typename Api::CompMatrix, CompMatr>
	{
		assert(index.value() < dense_.size());
		auto const& entry = dense_[index.value()];
		context.application = dense_application_key(index);
		return CertifiedCompMatrRef{entry.owner.get(),
		                            std::addressof(entry.owner.get()),
		                            entry.owner.unitary_flag_identity(),
		                            std::addressof(entry.content_generation),
		                            std::addressof(entry.ready_generation),
		                            std::addressof(entry.ready),
		                            entry.ready_generation,
		                            context};
	}

	[[nodiscard]] auto dense_application_key(
			DenseNativeIndex index) const noexcept -> ApplicationKey {
		assert(index.value() < dense_.size());
		return dense_[index.value()].application;
	}

	[[nodiscard]] auto stats() const noexcept -> NativeMatrixCacheStats {
		return stats_;
	}

 private:
	using DenseOwner = UniqueNativeCompMatr<Api>;
	using DiagonalOwner = UniqueNativeDiagMatr<Api>;
	using LookupEntry = native_cache_detail::NativeLookupEntry;
	[[nodiscard]] auto dense_at(DenseNativeIndex index) const noexcept ->
			typename Api::CompMatrix const& {
		assert(index.value() < dense_.size());
		return dense_[index.value()].owner.get();
	}
	struct DenseEntry final {
		DenseOwner owner;
		std::uint64_t content_generation{};
		std::uint64_t ready_generation{};
		bool ready{};
		ApplicationKey application{};

		explicit DenseEntry(DenseOwner&& value, ApplicationKey key) noexcept
				: owner{std::move(value)}, application{key} {}
		DenseEntry(DenseEntry&&) noexcept = default;
		auto operator=(DenseEntry&&) -> DenseEntry& = delete;
		DenseEntry(DenseEntry const&) = delete;
		auto operator=(DenseEntry const&) -> DenseEntry& = delete;
	};

	inline static constexpr bool publication_types_nothrow =
			std::is_nothrow_move_constructible_v<DenseEntry> &&
			std::is_nothrow_move_constructible_v<DiagonalOwner> &&
			std::is_nothrow_constructible_v<NativeMatrixKey,
	                                    ContentId,
	                                    NativeRepresentation,
	                                    gates::Orientation> &&
			std::is_nothrow_move_constructible_v<NativeMatrixKey> &&
			noexcept(DenseNativeIndex{0U}) && noexcept(DiagonalNativeIndex{0U}) &&
			std::is_nothrow_move_constructible_v<DenseNativeIndex> &&
			std::is_nothrow_move_constructible_v<DiagonalNativeIndex> &&
			std::is_nothrow_constructible_v<NativeResourceRef, DenseNativeIndex> &&
			std::is_nothrow_constructible_v<NativeResourceRef, DiagonalNativeIndex> &&
			std::is_nothrow_move_constructible_v<NativeResourceRef> &&
			std::is_nothrow_constructible_v<LookupEntry,
	                                    NativeMatrixKey,
	                                    NativeResourceRef> &&
			std::is_nothrow_move_constructible_v<LookupEntry>;

	static_assert(publication_types_nothrow);

	explicit NativeMatrixCache(
			Api& api,
			NativeCachePlan plan,
			ContentCatalogLimits content_catalog_limits = {}) noexcept
			: api_{std::addressof(api)},
				dense_capacity_{plan.dense_entries},
				diagonal_capacity_{plan.diagonal_entries},
				catalog_{std::in_place, content_catalog_limits} {}

	[[nodiscard]] static auto create_with_limits(
			Api& api,
			NativeCachePlan plan,
			testing::NativeCacheLimits limits)
			-> std::expected<NativeMatrixCache, NativeCacheError> {
		NativeMatrixCache cache{api, plan};
		return std::move(cache).reserve(limits);
	}

	[[nodiscard]] auto reserve(
			testing::NativeCacheLimits
					limits) && -> std::expected<NativeMatrixCache, NativeCacheError> {
		auto const plan = NativeCachePlan{dense_capacity_, diagonal_capacity_};
		auto validated = native_cache_detail::validate_plan(plan, limits);
		if (!validated) {
			return std::unexpected(NativeCacheError{validated.error()});
		}
		lookup_capacity_ = dense_capacity_ + diagonal_capacity_;
		dense_.reserve(dense_capacity_);
		diagonal_.reserve(diagonal_capacity_);
		lookup_.reserve(lookup_capacity_);
		auto const capacity_bytes =
				native_cache_capacity_bytes(NativeCacheCapacityInput{
						.dense_capacity = dense_.capacity(),
						.dense_element_bytes = sizeof(DenseEntry),
						.diagonal_capacity = diagonal_.capacity(),
						.diagonal_element_bytes = sizeof(DiagonalOwner),
						.lookup_capacity = lookup_.capacity(),
						.lookup_element_bytes = sizeof(LookupEntry),
				});
		native_cache_detail::record_capacity_bytes(stats_, capacity_bytes);
		return std::expected<NativeMatrixCache, NativeCacheError>{std::move(*this)};
	}

	[[nodiscard]] auto find(NativeMatrixKey const& key) noexcept -> LookupEntry* {
		auto found = std::ranges::find(lookup_, key, &LookupEntry::key);
		return found == lookup_.end() ? nullptr : std::addressof(*found);
	}

	template <class Handle>
	[[nodiscard]] auto known_content_id(Handle const& payload) -> ContentId {
		assert(catalog_.has_value());
		auto id = catalog_->intern(payload);
		assert(id.has_value());
		return *id;
	}

	[[nodiscard]] auto check_miss(NativeCacheBank bank,
	                              std::size_t current,
	                              std::size_t capacity,
	                              std::size_t arity,
	                              testing::NativeCacheLimits limits)
			const noexcept -> std::expected<void, NativeCacheIssue> {
		if (current >= capacity) {
			return std::unexpected(NativeCacheIssue{
					.code = NativeCacheIssueCode::plan_exhausted,
					.bank = bank,
					.current_size = current,
					.append_count = 1U,
					.capacity = capacity,
			});
		}
		if (lookup_.size() >= lookup_capacity_) {
			return std::unexpected(NativeCacheIssue{
					.code = NativeCacheIssueCode::plan_exhausted,
					.bank = NativeCacheBank::lookup,
					.current_size = lookup_.size(),
					.append_count = 1U,
					.capacity = lookup_capacity_,
			});
		}
		if (current >= limits.next_index_limit) {
			return std::unexpected(NativeCacheIssue{
					.code = NativeCacheIssueCode::size_overflow,
					.bank = bank,
					.current_size = current,
					.append_count = 1U,
					.capacity = limits.next_index_limit,
			});
		}
		if (arity > limits.native_arity_limit) {
			return std::unexpected(NativeCacheIssue{
					.code = NativeCacheIssueCode::size_overflow,
					.bank = bank,
					.current_size = arity,
					.append_count = 0U,
					.capacity = limits.native_arity_limit,
			});
		}
		return {};
	}

	void commit_compilation(NativeCacheBank bank, std::size_t bytes) noexcept {
		native_cache_detail::add_stat(
				stats_, &NativeMatrixCacheStats::native_matrix_compilations, 1U);
		auto resource_field =
				bank == NativeCacheBank::dense
						? &NativeMatrixCacheStats::dense_native_matrices
						: &NativeMatrixCacheStats::diagonal_native_matrices;
		native_cache_detail::add_stat(stats_, resource_field, 1U);
		native_cache_detail::add_stat(
				stats_, &NativeMatrixCacheStats::native_host_element_bytes, bytes);
		stats_.peak_native_host_element_bytes =
				std::max(stats_.peak_native_host_element_bytes,
		             stats_.native_host_element_bytes);
		native_cache_detail::add_stat(
				stats_, &NativeMatrixCacheStats::live_native_handles, 1U);
	}

	void commit_hit() noexcept {
		native_cache_detail::add_stat(
				stats_, &NativeMatrixCacheStats::native_matrix_cache_hits, 1U);
	}

	[[nodiscard]] auto get_or_compile_dense(circuit::UnitaryHandle const& payload,
	                                        gates::Orientation orientation,
	                                        testing::NativeCacheLimits limits)
			-> std::expected<DenseNativeIndex, NativeCacheError> {
		auto classified =
				classify_native_request(PreparedPayloadHandle{payload}, 0U);
		if (!classified) {
			return std::unexpected(NativeCacheError{classified.error()});
		}
		assert(classified->has_value());
		auto const request = **classified;
		assert(request.representation == NativeRepresentation::dense);
		auto const key = NativeMatrixKey{
				.content = known_content_id(payload),
				.representation = request.representation,
				.orientation = orientation,
		};
		if (auto* cached = find(key)) {
			commit_hit();
			return std::get<DenseNativeIndex>(cached->resource);
		}
		auto const arity = native_cache_detail::dense_arity(payload);
		if (auto checked = check_miss(NativeCacheBank::dense, dense_.size(),
		                              dense_capacity_, arity, limits);
		    !checked) {
			return std::unexpected(NativeCacheError{checked.error()});
		}
		auto owner = DenseOwner::create(*api_, static_cast<std::uint32_t>(arity));
		if (!owner) {
			return std::unexpected(NativeCacheError{owner.error()});
		}
		auto dense_entry =
				DenseEntry{std::move(*owner),
		               detail::dense_application_key(key.content, orientation)};
		++dense_entry.content_generation;
		auto const dimension = static_cast<std::size_t>(payload->value().rows());
		for (auto const row : std::views::iota(std::size_t{}, dimension)) {
			for (auto const column : std::views::iota(std::size_t{}, dimension)) {
				auto const source =
						orientation == gates::Orientation::forward
								? payload->value()(static_cast<Eigen::Index>(row),
				                           static_cast<Eigen::Index>(column))
								: std::conj(payload->value()(static_cast<Eigen::Index>(column),
				                                     static_cast<Eigen::Index>(row)));
				auto written =
						api_->write_comp(dense_entry.owner.get(), row, column,
				                     native_cache_detail::native_value(source));
				if (!written) {
					return std::unexpected(NativeCacheError{written.error()});
				}
			}
		}
		if (auto synced = api_->sync_comp(dense_entry.owner.get()); !synced) {
			return std::unexpected(NativeCacheError{synced.error()});
		}
		dense_entry.ready_generation = dense_entry.content_generation;
		dense_entry.ready = true;
		auto const index =
				DenseNativeIndex{static_cast<std::uint32_t>(dense_.size())};
		auto entry = LookupEntry{.key = key, .resource = NativeResourceRef{index}};
		assert(dense_.size() < dense_.capacity());
		assert(lookup_.size() < lookup_.capacity());
		dense_.push_back(std::move(dense_entry));
		lookup_.push_back(std::move(entry));
		commit_compilation(NativeCacheBank::dense, payload->bytes());
		return index;
	}

	[[nodiscard]] auto get_or_compile_diagonal(
			circuit::DiagonalHandle const& payload,
			gates::Orientation orientation,
			testing::NativeCacheLimits limits)
			-> std::expected<DiagonalNativeIndex, NativeCacheError> {
		auto classified =
				classify_native_request(PreparedPayloadHandle{payload}, 0U);
		if (!classified) {
			return std::unexpected(NativeCacheError{classified.error()});
		}
		assert(classified->has_value());
		auto const request = **classified;
		assert(request.representation == NativeRepresentation::diagonal);
		auto const key = NativeMatrixKey{
				.content = known_content_id(payload),
				.representation = request.representation,
				.orientation = orientation,
		};
		if (auto* cached = find(key)) {
			commit_hit();
			return std::get<DiagonalNativeIndex>(cached->resource);
		}
		auto const arity = native_cache_detail::diagonal_arity(payload);
		if (auto checked = check_miss(NativeCacheBank::diagonal, diagonal_.size(),
		                              diagonal_capacity_, arity, limits);
		    !checked) {
			return std::unexpected(NativeCacheError{checked.error()});
		}
		auto owner =
				DiagonalOwner::create(*api_, static_cast<std::uint32_t>(arity));
		if (!owner) {
			return std::unexpected(NativeCacheError{owner.error()});
		}
		auto const dimension = static_cast<std::size_t>(payload->value().size());
		for (auto const index : std::views::iota(std::size_t{}, dimension)) {
			auto const source =
					orientation == gates::Orientation::forward
							? payload->value()[static_cast<Eigen::Index>(index)]
							: std::conj(payload->value()[static_cast<Eigen::Index>(index)]);
			auto written = api_->write_diag(
					owner->get(), index, native_cache_detail::native_value(source));
			if (!written) {
				return std::unexpected(NativeCacheError{written.error()});
			}
		}
		if (auto synced = api_->sync_diag(owner->get()); !synced) {
			return std::unexpected(NativeCacheError{synced.error()});
		}
		auto const index =
				DiagonalNativeIndex{static_cast<std::uint32_t>(diagonal_.size())};
		auto entry = LookupEntry{.key = key, .resource = NativeResourceRef{index}};
		assert(diagonal_.size() < diagonal_.capacity());
		assert(lookup_.size() < lookup_.capacity());
		diagonal_.push_back(std::move(*owner));
		lookup_.push_back(std::move(entry));
		commit_compilation(NativeCacheBank::diagonal, payload->bytes());
		return index;
	}

	Api* api_{};
	std::size_t dense_capacity_{};
	std::size_t diagonal_capacity_{};
	std::size_t lookup_capacity_{};
	NativeMatrixCacheStats stats_{};
	std::vector<DenseEntry> dense_{};
	std::vector<DiagonalOwner> diagonal_{};
	std::vector<LookupEntry> lookup_{};
	std::optional<PreparationContentCatalog> catalog_;

	friend struct testing::NativeCacheProbe;
};

namespace testing {

struct NativeCacheVectorStorageSnapshot final {
	std::size_t size{};
	std::size_t capacity{};
	std::size_t element_bytes{};
	void const* data_identity{};
	auto operator==(NativeCacheVectorStorageSnapshot const&) const
			-> bool = default;
};

struct NativeCacheStorageSnapshot final {
	NativeCacheVectorStorageSnapshot dense{};
	NativeCacheVectorStorageSnapshot diagonal{};
	NativeCacheVectorStorageSnapshot lookup{};
	auto operator==(NativeCacheStorageSnapshot const&) const -> bool = default;
};

struct NativeCacheProbe final {
	struct DenseGeneration final {
		std::uint64_t const* content_identity{};
		std::uint64_t const* ready_identity{};
		bool const* readiness_identity{};
		std::uint64_t content{};
		std::uint64_t ready{};
		bool readiness{};
	};
	[[nodiscard]] static auto validate_plan(NativeCachePlan plan,
	                                        NativeCacheLimits limits) noexcept
			-> std::expected<NativeCachePlan, NativeCacheIssue> {
		return native_cache_detail::validate_plan(plan, limits);
	}

	[[nodiscard]] static constexpr auto capacity_bytes(
			NativeCacheCapacityInput input) noexcept -> NativeCacheCapacityBytes {
		return native_cache_capacity_bytes(input);
	}

	[[nodiscard]] static auto record_capacity_bytes(
			NativeMatrixCacheStats stats,
			NativeCacheCapacityBytes bytes) noexcept -> NativeMatrixCacheStats {
		native_cache_detail::record_capacity_bytes(stats, bytes);
		return stats;
	}

	template <class Api>
		requires NativeCompMatrApi<Api> && NativeDiagMatrApi<Api>
	[[nodiscard]] static auto storage_snapshot(
			NativeMatrixCache<Api> const& cache) noexcept
			-> NativeCacheStorageSnapshot {
		using Cache = NativeMatrixCache<Api>;
		return {
				.dense =
						NativeCacheVectorStorageSnapshot{
								.size = cache.dense_.size(),
								.capacity = cache.dense_.capacity(),
								.element_bytes = sizeof(typename Cache::DenseEntry),
								.data_identity = cache.dense_.data(),
						},
				.diagonal =
						NativeCacheVectorStorageSnapshot{
								.size = cache.diagonal_.size(),
								.capacity = cache.diagonal_.capacity(),
								.element_bytes = sizeof(typename Cache::DiagonalOwner),
								.data_identity = cache.diagonal_.data(),
						},
				.lookup =
						NativeCacheVectorStorageSnapshot{
								.size = cache.lookup_.size(),
								.capacity = cache.lookup_.capacity(),
								.element_bytes = sizeof(typename Cache::LookupEntry),
								.data_identity = cache.lookup_.data(),
						},
		};
	}

	template <class Api>
		requires NativeCompMatrApi<Api> && NativeDiagMatrApi<Api>
	[[nodiscard]] static auto content_catalog_active(
			NativeMatrixCache<Api> const& cache) noexcept -> bool {
		return cache.catalog_.has_value();
	}

	template <class Api>
		requires NativeCompMatrApi<Api> && NativeDiagMatrApi<Api>
	[[nodiscard]] static auto content_catalog_backing_blocks(
			NativeMatrixCache<Api> const& cache) noexcept -> std::size_t {
		return cache.catalog_.has_value()
		           ? ContentCatalogProbe::backing_blocks(*cache.catalog_)
		           : 0U;
	}

	template <class Api>
		requires NativeCompMatrApi<Api> && NativeDiagMatrApi<Api>
	[[nodiscard]] static auto content_catalog_work(
			NativeMatrixCache<Api> const& cache) noexcept -> ContentCatalogWork {
		assert(cache.catalog_.has_value());
		return ContentCatalogProbe::work(*cache.catalog_);
	}

	template <class Api>
		requires NativeCompMatrApi<Api> && NativeDiagMatrApi<Api>
	[[nodiscard]] static auto create(Api& api,
	                                 NativeCachePlan plan,
	                                 NativeCacheLimits limits)
			-> std::expected<NativeMatrixCache<Api>, NativeCacheError> {
		return NativeMatrixCache<Api>::create_with_limits(api, plan, limits);
	}

	template <class Api>
		requires NativeCompMatrApi<Api> && NativeDiagMatrApi<Api>
	[[nodiscard]] static auto get_or_compile(
			NativeMatrixCache<Api>& cache,
			circuit::UnitaryHandle const& payload,
			gates::Orientation orientation,
			NativeCacheLimits limits)
			-> std::expected<DenseNativeIndex, NativeCacheError> {
		return cache.get_or_compile_dense(payload, orientation, limits);
	}

	template <class Api>
		requires NativeCompMatrApi<Api> && NativeDiagMatrApi<Api>
	[[nodiscard]] static auto get_or_compile(
			NativeMatrixCache<Api>& cache,
			circuit::DiagonalHandle const& payload,
			gates::Orientation orientation,
			NativeCacheLimits limits)
			-> std::expected<DiagonalNativeIndex, NativeCacheError> {
		return cache.get_or_compile_diagonal(payload, orientation, limits);
	}

	template <class Api>
		requires NativeCompMatrApi<Api> && NativeDiagMatrApi<Api>
	static void set_logical_capacities(NativeMatrixCache<Api>& cache,
	                                   NativeCachePlan plan,
	                                   std::size_t lookup) noexcept {
		cache.dense_capacity_ = plan.dense_entries;
		cache.diagonal_capacity_ = plan.diagonal_entries;
		cache.lookup_capacity_ = lookup;
	}

	template <class Api>
		requires NativeCompMatrApi<Api> && NativeDiagMatrApi<Api>
	[[nodiscard]] static auto dense_generation(
			NativeMatrixCache<Api> const& cache,
			DenseNativeIndex index) noexcept -> DenseGeneration {
		auto const& entry = cache.dense_[index.value()];
		return DenseGeneration{
				.content_identity = std::addressof(entry.content_generation),
				.ready_identity = std::addressof(entry.ready_generation),
				.readiness_identity = std::addressof(entry.ready),
				.content = entry.content_generation,
				.ready = entry.ready_generation,
				.readiness = entry.ready,
		};
	}

	template <class Api>
		requires NativeCompMatrApi<Api> && NativeDiagMatrApi<Api>
	[[nodiscard]] static auto dense_matrix(NativeMatrixCache<Api> const& cache,
	                                       DenseNativeIndex index) noexcept ->
			typename Api::CompMatrix const& {
		return cache.dense_at(index);
	}

	[[nodiscard]] static auto add_stat(
			NativeMatrixCacheStats stats,
			std::size_t NativeMatrixCacheStats::* field,
			std::size_t amount) noexcept -> NativeMatrixCacheStats {
		native_cache_detail::add_stat(stats, field, amount);
		return stats;
	}

	template <class Api>
		requires NativeCompMatrApi<Api> && NativeDiagMatrApi<Api>
	inline static constexpr bool publication_types_nothrow =
			NativeMatrixCache<Api>::publication_types_nothrow;
};

}  // namespace testing

}  // namespace qsvt_tools::backend::quest::detail

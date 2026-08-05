#pragma once

#include <circuit/content_identity.hpp>
#include <circuit/payloads.hpp>

#include <cassert>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <memory>
#include <ranges>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

namespace qsvt_tools::backend::quest::detail {

namespace content_catalog_detail {
template <class Handle>
class TypedContentCatalog;
}
namespace testing {
struct ContentCatalogProbe;
}
struct ContentIdHash;

struct ContentCatalogCounts final {
	std::size_t unitaries{};
	std::size_t isometries{};
	std::size_t diagonals{};
	std::size_t paulis{};
	std::size_t dense_projectors{};
	std::size_t coordinate_projectors{};
};

struct ContentCatalogWork final {
	std::size_t alias_index_lookups{};
	std::size_t digest_index_lookups{};
	std::size_t exact_content_comparisons{};
	auto operator==(ContentCatalogWork const&) const -> bool = default;
};

struct ContentCatalogLimits final {
	std::size_t max_content_ids{std::numeric_limits<std::size_t>::max()};
};

enum class ContentCatalogIssueCode : std::uint8_t {
	exhausted,
};

struct ContentCatalogIssue final {
	ContentCatalogIssueCode code{};
	std::size_t current_size{};
	std::size_t capacity{};
	auto operator==(ContentCatalogIssue const&) const -> bool = default;
};

/**
 * An opaque value name allocated by one local preparation traversal.
 *
 * ContentId is deliberately neither a UUID nor a digest. A UUID names an
 * allocation rather than its value, while a digest can collide. Each MPI rank
 * builds the same kind-safe catalog locally and uses these IDs only within its
 * own preparation; no identity collective or cross-rank comparison is needed.
 */
class ContentId final {
 public:
	ContentId() noexcept = default;
	auto operator<=>(ContentId const&) const = default;
	[[nodiscard]] constexpr auto valid() const noexcept -> bool {
		return ordinal_ != std::numeric_limits<std::size_t>::max();
	}

 private:
	explicit ContentId(std::size_t ordinal) noexcept : ordinal_{ordinal} {}
	std::size_t ordinal_{std::numeric_limits<std::size_t>::max()};

	template <class Handle>
	friend class content_catalog_detail::TypedContentCatalog;
	friend struct ContentIdHash;
	friend struct testing::ContentCatalogProbe;
};

struct ContentIdHash final {
	[[nodiscard]] auto operator()(ContentId id) const noexcept -> std::size_t {
		return std::hash<std::size_t>{}(id.ordinal_);
	}
};

namespace content_catalog_detail {

template <class Handle>
using ContentPointer = decltype(circuit::PayloadContentAccess::content_address(
		std::declval<Handle const&>()));

template <class Handle>
struct AliasEntry final {
	ContentId id{};
	Handle retained;
};

template <class Handle>
struct CanonicalEntry final {
	ContentId id{};
	Handle retained;
};

struct ContentDigestHash final {
	[[nodiscard]] auto operator()(circuit::detail::ContentDigest const& digest)
			const noexcept -> std::size_t {
		auto const first = std::hash<std::uint64_t>{}(digest.first);
		auto const second = std::hash<std::uint64_t>{}(digest.second);
		return first ^
		       (second + std::size_t{0x9e3779b9U} + (first << 6U) + (first >> 2U));
	}
};

template <class Handle>
class TypedContentCatalog final {
 public:
	void reserve(std::size_t count) {
		aliases_.reserve(count);
		buckets_.reserve(count);
	}

	[[nodiscard]] auto intern(Handle const& handle,
	                          std::size_t& next_ordinal,
	                          std::size_t ordinal_limit,
	                          ContentCatalogWork& work)
			-> std::expected<ContentId, ContentCatalogIssue> {
		assert(handle != nullptr);
		auto const address = circuit::PayloadContentAccess::content_address(handle);
		++work.alias_index_lookups;
		if (auto const alias = aliases_.find(address); alias != aliases_.end()) {
			return alias->second.id;
		}

		auto const digest = circuit::PayloadContentAccess::content_digest(handle);
		++work.digest_index_lookups;
		auto bucket = buckets_.find(digest);
		if (bucket != buckets_.end()) {
			auto const equal = std::ranges::find_if(
					bucket->second, [&](CanonicalEntry<Handle> const& candidate) {
						++work.exact_content_comparisons;
						return circuit::PayloadContentAccess::same_content(
								handle, candidate.retained);
					});
			if (equal != bucket->second.end()) {
				aliases_.emplace(address, AliasEntry<Handle>{equal->id, handle});
				return equal->id;
			}
		}
		if (next_ordinal >= ordinal_limit) {
			return std::unexpected(ContentCatalogIssue{
					.code = ContentCatalogIssueCode::exhausted,
					.current_size = next_ordinal,
					.capacity = ordinal_limit,
			});
		}
		if (bucket == buckets_.end()) {
			bucket = buckets_.try_emplace(digest).first;
		}

		auto const id = ContentId{next_ordinal++};
		bucket->second.push_back(CanonicalEntry<Handle>{id, handle});
		aliases_.emplace(address, AliasEntry<Handle>{id, handle});
		return id;
	}

	[[nodiscard]] auto retained_count() const noexcept -> std::size_t {
		auto total = std::size_t{};
		for (auto const& [digest, entries] : buckets_) {
			(void)digest;
			total += entries.size();
		}
		return total;
	}

	[[nodiscard]] auto backing_blocks() const noexcept -> std::size_t {
		auto blocks = aliases_.empty() ? 0U : aliases_.size() + 1U;
		blocks += buckets_.empty() ? 0U : buckets_.size() + 1U;
		for (auto const& [digest, entries] : buckets_) {
			(void)digest;
			blocks += entries.capacity() == 0U ? 0U : 1U;
		}
		return blocks;
	}

	[[nodiscard]] auto retains_alias(
			ContentPointer<Handle> address) const noexcept -> bool {
		return aliases_.contains(address);
	}

 private:
	std::unordered_map<ContentPointer<Handle>, AliasEntry<Handle>> aliases_;
	std::unordered_map<circuit::detail::ContentDigest,
	                   std::vector<CanonicalEntry<Handle>>,
	                   ContentDigestHash>
			buckets_;
};

}  // namespace content_catalog_detail

/** Preparation-local, rank-local exact-content canonicalization catalog. */
class PreparationContentCatalog final {
 public:
	explicit PreparationContentCatalog(ContentCatalogLimits limits = {}) noexcept
			: ordinal_limit_{limits.max_content_ids} {}

	void reserve(ContentCatalogCounts const& counts) {
		unitaries_.reserve(counts.unitaries);
		isometries_.reserve(counts.isometries);
		diagonals_.reserve(counts.diagonals);
		paulis_.reserve(counts.paulis);
		dense_projectors_.reserve(counts.dense_projectors);
		coordinate_projectors_.reserve(counts.coordinate_projectors);
	}

	template <class Handle>
	[[nodiscard]] auto intern(Handle const& handle)
			-> std::expected<ContentId, ContentCatalogIssue> {
		return selected<Handle>().intern(handle, next_ordinal_, ordinal_limit_,
		                                 work_);
	}

 private:
	template <class Handle>
	[[nodiscard]] auto selected() -> auto& {
		if constexpr (std::same_as<Handle, circuit::UnitaryHandle>) {
			return unitaries_;
		} else if constexpr (std::same_as<Handle, circuit::IsometryHandle>) {
			return isometries_;
		} else if constexpr (std::same_as<Handle, circuit::DiagonalHandle>) {
			return diagonals_;
		} else if constexpr (std::same_as<Handle, circuit::PauliHandle>) {
			return paulis_;
		} else if constexpr (std::same_as<Handle, circuit::ProjectorHandle>) {
			return coordinate_projectors_;
		} else {
			static_assert(std::same_as<Handle, circuit::DenseProjectorHandle>);
			return dense_projectors_;
		}
	}

	std::size_t next_ordinal_{};
	std::size_t ordinal_limit_{};
	ContentCatalogWork work_{};
	content_catalog_detail::TypedContentCatalog<circuit::UnitaryHandle>
			unitaries_;
	content_catalog_detail::TypedContentCatalog<circuit::IsometryHandle>
			isometries_;
	content_catalog_detail::TypedContentCatalog<circuit::DiagonalHandle>
			diagonals_;
	content_catalog_detail::TypedContentCatalog<circuit::PauliHandle> paulis_;
	content_catalog_detail::TypedContentCatalog<circuit::DenseProjectorHandle>
			dense_projectors_;
	content_catalog_detail::TypedContentCatalog<circuit::ProjectorHandle>
			coordinate_projectors_;

	friend struct testing::ContentCatalogProbe;
};

namespace testing {

struct ContentCatalogProbe final {
	[[nodiscard]] static auto ordinal(ContentId id) noexcept -> std::size_t {
		return id.ordinal_;
	}

	[[nodiscard]] static auto retained_count(
			PreparationContentCatalog const& catalog) noexcept -> std::size_t {
		return catalog.unitaries_.retained_count() +
		       catalog.isometries_.retained_count() +
		       catalog.diagonals_.retained_count() +
		       catalog.paulis_.retained_count() +
		       catalog.dense_projectors_.retained_count() +
		       catalog.coordinate_projectors_.retained_count();
	}

	[[nodiscard]] static auto work(
			PreparationContentCatalog const& catalog) noexcept -> ContentCatalogWork {
		return catalog.work_;
	}

	[[nodiscard]] static auto backing_blocks(
			PreparationContentCatalog const& catalog) noexcept -> std::size_t {
		return catalog.unitaries_.backing_blocks() +
		       catalog.isometries_.backing_blocks() +
		       catalog.diagonals_.backing_blocks() +
		       catalog.paulis_.backing_blocks() +
		       catalog.dense_projectors_.backing_blocks() +
		       catalog.coordinate_projectors_.backing_blocks();
	}

	[[nodiscard]] static auto retains_coordinate_alias(
			PreparationContentCatalog const& catalog,
			circuit::detail::CoordinateProjectorDescriptor const* address) noexcept
			-> bool {
		return catalog.coordinate_projectors_.retains_alias(address);
	}
};

}  // namespace testing

}  // namespace qsvt_tools::backend::quest::detail

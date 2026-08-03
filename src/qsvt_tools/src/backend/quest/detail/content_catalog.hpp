#pragma once

#include <circuit/content_identity.hpp>
#include <circuit/payloads.hpp>

#include <algorithm>
#include <cassert>
#include <compare>
#include <cstddef>
#include <iterator>
#include <memory>
#include <ranges>
#include <type_traits>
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

 private:
	explicit ContentId(std::size_t ordinal) noexcept : ordinal_{ordinal} {}
	std::size_t ordinal_{};

	template <class Handle>
	friend class content_catalog_detail::TypedContentCatalog;
	friend struct testing::ContentCatalogProbe;
};

namespace content_catalog_detail {

template <class Handle>
using ContentPointer = decltype(circuit::PayloadContentAccess::content_address(
		std::declval<Handle const&>()));

template <class Handle>
struct AliasEntry final {
	ContentPointer<Handle> address{};
	ContentId id{};
	Handle retained;
};

template <class Handle>
struct CanonicalEntry final {
	ContentId id{};
	Handle retained;
};

template <class Handle>
struct DigestBucket final {
	circuit::detail::ContentDigest digest{};
	std::vector<CanonicalEntry<Handle>> entries;
};

template <class Handle>
class TypedContentCatalog final {
 public:
	[[nodiscard]] auto intern(Handle const& handle, std::size_t& next_ordinal)
			-> ContentId {
		assert(handle != nullptr);
		auto const address = circuit::PayloadContentAccess::content_address(handle);
		if (auto const alias =
		        std::ranges::find(aliases_, address, &AliasEntry<Handle>::address);
		    alias != aliases_.end()) {
			return alias->id;
		}

		auto const digest = circuit::PayloadContentAccess::content_digest(handle);
		auto bucket =
				std::ranges::find(buckets_, digest, &DigestBucket<Handle>::digest);
		if (bucket != buckets_.end()) {
			auto const equal = std::ranges::find_if(
					bucket->entries, [&](CanonicalEntry<Handle> const& candidate) {
						return circuit::PayloadContentAccess::same_content(
								handle, candidate.retained);
					});
			if (equal != bucket->entries.end()) {
				aliases_.push_back(AliasEntry<Handle>{address, equal->id, handle});
				return equal->id;
			}
		} else {
			buckets_.push_back(DigestBucket<Handle>{.digest = digest, .entries = {}});
			bucket = std::prev(buckets_.end());
		}

		auto const id = ContentId{next_ordinal++};
		bucket->entries.push_back(CanonicalEntry<Handle>{id, handle});
		aliases_.push_back(AliasEntry<Handle>{address, id, handle});
		return id;
	}

	[[nodiscard]] auto retained_count() const noexcept -> std::size_t {
		auto total = std::size_t{};
		for (auto const& bucket : buckets_) {
			total += bucket.entries.size();
		}
		return total;
	}

 private:
	std::vector<AliasEntry<Handle>> aliases_;
	std::vector<DigestBucket<Handle>> buckets_;
};

}  // namespace content_catalog_detail

/** Preparation-local, rank-local exact-content canonicalization catalog. */
class PreparationContentCatalog final {
 public:
	template <class Handle>
	[[nodiscard]] auto intern(Handle const& handle) -> ContentId {
		return selected<Handle>().intern(handle, next_ordinal_);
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
		} else {
			static_assert(std::same_as<Handle, circuit::DenseProjectorHandle>);
			return dense_projectors_;
		}
	}

	std::size_t next_ordinal_{};
	content_catalog_detail::TypedContentCatalog<circuit::UnitaryHandle>
			unitaries_;
	content_catalog_detail::TypedContentCatalog<circuit::IsometryHandle>
			isometries_;
	content_catalog_detail::TypedContentCatalog<circuit::DiagonalHandle>
			diagonals_;
	content_catalog_detail::TypedContentCatalog<circuit::PauliHandle> paulis_;
	content_catalog_detail::TypedContentCatalog<circuit::DenseProjectorHandle>
			dense_projectors_;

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
		       catalog.dense_projectors_.retained_count();
	}
};

}  // namespace testing

}  // namespace qsvt_tools::backend::quest::detail

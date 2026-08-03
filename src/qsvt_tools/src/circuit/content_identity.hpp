#pragma once

#include <circuit/payloads.hpp>

#include <array>
#include <bit>
#include <cassert>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <functional>
#include <memory>
#include <ranges>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace qsvt_tools::circuit::detail {

enum class ContentKind : std::uint64_t {
	unitary = 1U,
	isometry = 2U,
	diagonal = 3U,
	pauli = 4U,
	dense_projector = 5U,
	coordinate_projector = 6U,
};

struct ContentDigest final {
	std::uint64_t first{};
	std::uint64_t second{};
	auto operator==(ContentDigest const&) const -> bool = default;
};

namespace testing {

struct ContentDigestWork final {
	std::size_t canonical_words{};
	std::size_t canonical_value_bytes{};
	auto operator==(ContentDigestWork const&) const -> bool = default;
};

struct ExactContentIndexWork final {
	std::size_t alias_index_lookups{};
	std::size_t digest_index_lookups{};
	std::size_t exact_content_comparisons{};
	auto operator==(ExactContentIndexWork const&) const -> bool = default;
};

inline thread_local auto active_content_digest_work = ContentDigestWork{};
inline thread_local auto active_exact_content_index_work =
		ExactContentIndexWork{};
inline thread_local bool force_content_digest_collision{};

inline void reset_content_digest_work() noexcept {
	active_content_digest_work = {};
}

[[nodiscard]] inline auto content_digest_work() noexcept -> ContentDigestWork {
	return active_content_digest_work;
}

inline void reset_exact_content_index_work() noexcept {
	active_exact_content_index_work = {};
}

[[nodiscard]] inline auto exact_content_index_work() noexcept
		-> ExactContentIndexWork {
	return active_exact_content_index_work;
}

class ScopedContentDigestCollision final {
 public:
	ScopedContentDigestCollision() noexcept
			: previous_{force_content_digest_collision} {
		force_content_digest_collision = true;
	}
	~ScopedContentDigestCollision() {
		force_content_digest_collision = previous_;
	}
	ScopedContentDigestCollision(ScopedContentDigestCollision const&) = delete;
	auto operator=(ScopedContentDigestCollision const&)
			-> ScopedContentDigestCollision& = delete;

 private:
	bool previous_{};
};

struct ContentToken final {
	void const* value{};
	auto operator==(ContentToken const&) const -> bool = default;
};

}  // namespace testing

class DigestBuilder final {
 public:
	void metadata(std::uint64_t word) noexcept { mix(word); }

	void value(std::uint64_t word,
	           std::size_t bytes = sizeof(std::uint64_t)) noexcept {
		mix(word);
		testing::active_content_digest_work.canonical_value_bytes += bytes;
	}

	[[nodiscard]] auto finish() const noexcept -> ContentDigest {
		if (testing::force_content_digest_collision) {
			return ContentDigest{0x6a09e667f3bcc909ULL, 0xbb67ae8584caa73bULL};
		}
		return digest_;
	}

 private:
	void mix(std::uint64_t word) noexcept {
		++testing::active_content_digest_work.canonical_words;
		auto mixed = word + 0x9e3779b97f4a7c15ULL;
		mixed = (mixed ^ (mixed >> 30U)) * 0xbf58476d1ce4e5b9ULL;
		mixed = (mixed ^ (mixed >> 27U)) * 0x94d049bb133111ebULL;
		mixed ^= mixed >> 31U;
		digest_.first ^= mixed + (digest_.first << 6U) + (digest_.first >> 2U);
		digest_.second += std::rotl(mixed, 23) ^ 0xd6e8feb86659fd93ULL;
		digest_.second = std::rotl(digest_.second, 29);
	}

	ContentDigest digest_{0x243f6a8885a308d3ULL, 0x13198a2e03707344ULL};
};

[[nodiscard]] inline auto canonical_bits(double value) noexcept
		-> std::uint64_t {
	return value == 0.0 ? 0U : std::bit_cast<std::uint64_t>(value);
}

inline void append_complex(DigestBuilder& builder,
                           std::complex<double> value) noexcept {
	builder.value(canonical_bits(value.real()));
	builder.value(canonical_bits(value.imag()));
}

[[nodiscard]] inline auto make_digest(ContentKind kind,
                                      Eigen::MatrixXcd const& value) noexcept
		-> ContentDigest {
	auto builder = DigestBuilder{};
	builder.metadata(static_cast<std::uint64_t>(kind));
	builder.metadata(static_cast<std::uint64_t>(value.rows()));
	builder.metadata(static_cast<std::uint64_t>(value.cols()));
	for (Eigen::Index row = 0; row < value.rows(); ++row) {
		for (Eigen::Index column = 0; column < value.cols(); ++column) {
			append_complex(builder, value(row, column));
		}
	}
	return builder.finish();
}

[[nodiscard]] inline auto make_digest(ContentKind kind,
                                      Eigen::VectorXcd const& value) noexcept
		-> ContentDigest {
	auto builder = DigestBuilder{};
	builder.metadata(static_cast<std::uint64_t>(kind));
	builder.metadata(static_cast<std::uint64_t>(value.size()));
	builder.metadata(1U);
	for (Eigen::Index index = 0; index < value.size(); ++index) {
		append_complex(builder, value(index));
	}
	return builder.finish();
}

[[nodiscard]] inline auto make_digest(ContentKind kind,
                                      std::string const& value) noexcept
		-> ContentDigest {
	auto builder = DigestBuilder{};
	builder.metadata(static_cast<std::uint64_t>(kind));
	builder.metadata(value.size());
	builder.metadata(1U);
	for (auto const symbol : value) {
		builder.value(static_cast<unsigned char>(symbol), sizeof(char));
	}
	return builder.finish();
}

[[nodiscard]] inline auto make_digest(ContentKind kind,
                                      CoordinateProjector const& value) noexcept
		-> ContentDigest {
	auto builder = DigestBuilder{};
	builder.metadata(static_cast<std::uint64_t>(kind));
	builder.metadata(static_cast<std::uint64_t>(value.dimension));
	builder.metadata(static_cast<std::uint64_t>(value.basis_indices.size()));
	for (auto const basis : value.basis_indices) {
		builder.value(static_cast<std::uint64_t>(basis), sizeof(std::size_t));
	}
	return builder.finish();
}

template <class Value>
class PayloadContent final {
 public:
	PayloadContent(ContentKind kind,
	               Value value,
	               std::size_t bytes,
	               ContentDigest digest)
			: kind_{kind}, value_{std::move(value)}, bytes_{bytes}, digest_{digest} {}

	[[nodiscard]] auto kind() const noexcept -> ContentKind { return kind_; }
	[[nodiscard]] auto value() const noexcept -> Value const& { return value_; }
	[[nodiscard]] auto bytes() const noexcept -> std::size_t { return bytes_; }
	[[nodiscard]] auto digest() const noexcept -> ContentDigest {
		return digest_;
	}

 private:
	ContentKind kind_;
	Value value_;
	std::size_t bytes_;
	ContentDigest digest_;
};

template <class Value>
[[nodiscard]] auto make_payload_content(ContentKind kind,
                                        Value value,
                                        std::size_t bytes)
		-> std::shared_ptr<PayloadContent<Value> const> {
	auto const digest = make_digest(kind, value);
	return std::make_shared<PayloadContent<Value> const>(kind, std::move(value),
	                                                     bytes, digest);
}

template <class Value>
[[nodiscard]] auto exact_values_equal(Value const& left,
                                      Value const& right) noexcept -> bool;

template <>
[[nodiscard]] inline auto exact_values_equal(
		Eigen::MatrixXcd const& left,
		Eigen::MatrixXcd const& right) noexcept -> bool {
	if (left.rows() != right.rows() || left.cols() != right.cols()) {
		return false;
	}
	for (Eigen::Index row = 0; row < left.rows(); ++row) {
		for (Eigen::Index column = 0; column < left.cols(); ++column) {
			auto const first = left(row, column);
			auto const second = right(row, column);
			if (canonical_bits(first.real()) != canonical_bits(second.real()) ||
			    canonical_bits(first.imag()) != canonical_bits(second.imag())) {
				return false;
			}
		}
	}
	return true;
}

template <>
[[nodiscard]] inline auto exact_values_equal(
		Eigen::VectorXcd const& left,
		Eigen::VectorXcd const& right) noexcept -> bool {
	if (left.size() != right.size()) {
		return false;
	}
	for (Eigen::Index index = 0; index < left.size(); ++index) {
		auto const first = left(index);
		auto const second = right(index);
		if (canonical_bits(first.real()) != canonical_bits(second.real()) ||
		    canonical_bits(first.imag()) != canonical_bits(second.imag())) {
			return false;
		}
	}
	return true;
}

template <>
[[nodiscard]] inline auto exact_values_equal(std::string const& left,
                                             std::string const& right) noexcept
		-> bool {
	return left == right;
}

template <class Value>
[[nodiscard]] auto exact_content_equal(
		std::shared_ptr<PayloadContent<Value> const> const& left,
		std::shared_ptr<PayloadContent<Value> const> const& right) noexcept
		-> bool {
	if (left.get() == right.get()) {
		return true;
	}
	if (!left || !right || left->kind() != right->kind() ||
	    left->digest() != right->digest()) {
		return false;
	}
	return exact_values_equal(left->value(), right->value());
}

/** Immutable owner for one public projector descriptor. */
class ProjectorDescriptor {
 public:
	explicit ProjectorDescriptor(Projector value) : value_{std::move(value)} {}

	[[nodiscard]] auto value() const noexcept -> Projector const& {
		return value_;
	}

 private:
	Projector value_;

	friend class qsvt_tools::circuit::PayloadFactoryAccess;
	friend class qsvt_tools::circuit::PayloadContentAccess;
};

/** Coordinate-only descriptor extension retaining its structural digest. */
class CoordinateProjectorDescriptor final : public ProjectorDescriptor {
 public:
	CoordinateProjectorDescriptor(Projector value, ContentDigest digest)
			: ProjectorDescriptor{std::move(value)}, digest_{digest} {}

 private:
	ContentDigest digest_{};

	friend class qsvt_tools::circuit::PayloadFactoryAccess;
	friend class qsvt_tools::circuit::PayloadContentAccess;
};

}  // namespace qsvt_tools::circuit::detail

namespace qsvt_tools::circuit {

class PayloadContentAccess final {
 public:
	[[nodiscard]] static auto content_address(
			ProjectorHandle const& handle) noexcept
			-> detail::CoordinateProjectorDescriptor const* {
		assert(handle != nullptr);
		assert(std::holds_alternative<CoordinateProjector>(*handle));
		return static_cast<detail::CoordinateProjectorDescriptor const*>(
				handle.owner_.get());
	}

	template <class Handle>
	[[nodiscard]] static auto content_address(Handle const& handle) noexcept {
		return handle ? handle->content_.get() : nullptr;
	}

	template <class Handle>
	[[nodiscard]] static auto content_digest(Handle const& handle) noexcept
			-> detail::ContentDigest {
		assert(handle != nullptr);
		return handle->content_->digest();
	}

	[[nodiscard]] static auto content_digest(
			ProjectorHandle const& handle) noexcept -> detail::ContentDigest {
		assert(handle != nullptr);
		return std::visit(
				[&handle](auto const& projector) noexcept {
					using projector_type = std::remove_cvref_t<decltype(projector)>;
					if constexpr (std::same_as<projector_type, CoordinateProjector>) {
						return content_address(handle)->digest_;
					} else if constexpr (std::same_as<projector_type,
			                                      IsometryProjector>) {
						return content_digest(projector.isometry);
					} else {
						static_assert(std::same_as<projector_type, DenseProjector>);
						return content_digest(projector.projector);
					}
				},
				*handle);
	}

	[[nodiscard]] static auto same_content(UnitaryHandle const& left,
	                                       UnitaryHandle const& right) noexcept
			-> bool {
		return left && right &&
		       detail::exact_content_equal(left->content_, right->content_);
	}
	[[nodiscard]] static auto same_content(IsometryHandle const& left,
	                                       IsometryHandle const& right) noexcept
			-> bool {
		return left && right &&
		       detail::exact_content_equal(left->content_, right->content_);
	}
	[[nodiscard]] static auto same_content(DiagonalHandle const& left,
	                                       DiagonalHandle const& right) noexcept
			-> bool {
		return left && right &&
		       detail::exact_content_equal(left->content_, right->content_);
	}
	[[nodiscard]] static auto same_content(PauliHandle const& left,
	                                       PauliHandle const& right) noexcept
			-> bool {
		return left && right &&
		       detail::exact_content_equal(left->content_, right->content_);
	}
	[[nodiscard]] static auto same_content(
			DenseProjectorHandle const& left,
			DenseProjectorHandle const& right) noexcept -> bool {
		return left && right &&
		       detail::exact_content_equal(left->content_, right->content_);
	}
	[[nodiscard]] static auto same_content(ProjectorHandle const& left,
	                                       ProjectorHandle const& right) noexcept
			-> bool {
		if (left.get() == right.get()) {
			return true;
		}
		if (!left || !right || left->index() != right->index()) {
			return false;
		}
		return std::visit(
				[&left, &right](auto const& first, auto const& second) noexcept {
					using first_type = std::remove_cvref_t<decltype(first)>;
					using second_type = std::remove_cvref_t<decltype(second)>;
					if constexpr (!std::same_as<first_type, second_type>) {
						return false;
					} else if constexpr (std::same_as<first_type, CoordinateProjector>) {
						return content_digest(left) == content_digest(right) &&
				           first.dimension == second.dimension &&
				           first.basis_indices == second.basis_indices;
					} else if constexpr (std::same_as<first_type, IsometryProjector>) {
						return same_content(first.isometry, second.isometry);
					} else {
						static_assert(std::same_as<first_type, DenseProjector>);
						return same_content(first.projector, second.projector);
					}
				},
				*left, *right);
	}

	[[nodiscard]] static auto content_token(
			ProjectorHandle const& handle) noexcept -> detail::testing::ContentToken {
		return {content_address(handle)};
	}

	template <class Handle>
	[[nodiscard]] static auto content_token(Handle const& handle) noexcept
			-> detail::testing::ContentToken {
		if (!handle) {
			return {};
		}
		return {handle->content_.get()};
	}

	[[nodiscard]] static auto share_content(UnitaryHandle const& descriptor,
	                                        UnitaryHandle const& canonical)
			-> UnitaryHandle {
		if (descriptor->content_.get() == canonical->content_.get()) {
			return descriptor;
		}
		return UnitaryHandle{new UnitaryPayload{
				canonical->content_, descriptor->fingerprint_, descriptor->numerics_}};
	}
	[[nodiscard]] static auto share_content(IsometryHandle const& descriptor,
	                                        IsometryHandle const& canonical)
			-> IsometryHandle {
		if (descriptor->content_.get() == canonical->content_.get()) {
			return descriptor;
		}
		return IsometryHandle{new IsometryPayload{
				canonical->content_, descriptor->fingerprint_, descriptor->numerics_}};
	}
	[[nodiscard]] static auto share_content(DiagonalHandle const& descriptor,
	                                        DiagonalHandle const& canonical)
			-> DiagonalHandle {
		if (descriptor->content_.get() == canonical->content_.get()) {
			return descriptor;
		}
		return DiagonalHandle{new DiagonalPayload{
				canonical->content_, descriptor->fingerprint_, descriptor->numerics_}};
	}
	[[nodiscard]] static auto share_content(
			DenseProjectorHandle const& descriptor,
			DenseProjectorHandle const& canonical) -> DenseProjectorHandle {
		if (descriptor->content_.get() == canonical->content_.get()) {
			return descriptor;
		}
		return DenseProjectorHandle{new DenseProjectorPayload{
				canonical->content_, descriptor->fingerprint_, descriptor->numerics_}};
	}
	[[nodiscard]] static auto share_content(ProjectorHandle const& descriptor,
	                                        ProjectorHandle const& canonical)
			-> ProjectorHandle {
		assert(descriptor != nullptr);
		assert(canonical != nullptr);
		assert(std::holds_alternative<CoordinateProjector>(*descriptor));
		assert(std::holds_alternative<CoordinateProjector>(*canonical));
		return descriptor.get() == canonical.get() ? descriptor : canonical;
	}
	[[nodiscard]] static auto share_nested_content(
			ProjectorHandle const& descriptor,
			IsometryHandle const& replacement) -> ProjectorHandle {
		if (!descriptor ||
		    !std::holds_alternative<IsometryProjector>(*descriptor)) {
			return descriptor;
		}
		auto const& original = std::get<IsometryProjector>(*descriptor).isometry;
		if (original.get() == replacement.get()) {
			return descriptor;
		}
		return ProjectorHandle{std::make_shared<detail::ProjectorDescriptor const>(
				IsometryProjector{replacement})};
	}
	[[nodiscard]] static auto share_nested_content(
			ProjectorHandle const& descriptor,
			DenseProjectorHandle const& replacement) -> ProjectorHandle {
		if (!descriptor || !std::holds_alternative<DenseProjector>(*descriptor)) {
			return descriptor;
		}
		auto const& original = std::get<DenseProjector>(*descriptor).projector;
		if (original.get() == replacement.get()) {
			return descriptor;
		}
		return ProjectorHandle{std::make_shared<detail::ProjectorDescriptor const>(
				DenseProjector{replacement})};
	}
};

}  // namespace qsvt_tools::circuit

namespace qsvt_tools::circuit::detail {

struct ContentDigestHash final {
	[[nodiscard]] auto operator()(ContentDigest const& digest) const noexcept
			-> std::size_t {
		auto const first = std::hash<std::uint64_t>{}(digest.first);
		auto const second = std::hash<std::uint64_t>{}(digest.second);
		return first ^
		       (second + std::size_t{0x9e3779b9U} + (first << 6U) + (first >> 2U));
	}
};

template <class Handle>
using DescriptorPointer = decltype(std::declval<Handle const&>().get());

template <class Handle>
struct ExactContentIndexResult final {
	Handle retained;
	bool first_descriptor{};
	bool first_content{};
};

/**
 * Descriptor-alias fast path followed by digest-bucketed exact comparison.
 *
 * A digest only chooses candidates. Equality is always confirmed by
 * PayloadContentAccess::same_content(), so a collision changes work rather than
 * correctness. Bucket insertion order preserves first-encounter
 * canonicalization.
 */
template <class Handle>
class ExactContentIndex final {
 public:
	template <class Canonicalize>
	[[nodiscard]] auto intern(Handle const& handle, Canonicalize&& canonicalize)
			-> ExactContentIndexResult<Handle> {
		++testing::active_exact_content_index_work.alias_index_lookups;
		auto const descriptor = handle.get();
		if (auto const alias = aliases_.find(descriptor); alias != aliases_.end()) {
			return ExactContentIndexResult<Handle>{
					.retained = alias->second,
					.first_descriptor = false,
					.first_content = false,
			};
		}

		++testing::active_exact_content_index_work.digest_index_lookups;
		auto const digest = PayloadContentAccess::content_digest(handle);
		auto bucket = buckets_.find(digest);
		if (bucket != buckets_.end()) {
			auto const equal = std::ranges::find_if(
					bucket->second, [&handle](Handle const& candidate) {
						++testing::active_exact_content_index_work
								.exact_content_comparisons;
						return PayloadContentAccess::same_content(handle, candidate);
					});
			if (equal != bucket->second.end()) {
				auto retained = std::invoke(std::forward<Canonicalize>(canonicalize),
				                            handle, *equal);
				aliases_.emplace(descriptor, retained);
				return ExactContentIndexResult<Handle>{
						.retained = std::move(retained),
						.first_descriptor = true,
						.first_content = false,
				};
			}
		} else {
			bucket = buckets_.try_emplace(digest).first;
		}

		bucket->second.push_back(handle);
		aliases_.emplace(descriptor, handle);
		return ExactContentIndexResult<Handle>{
				.retained = handle,
				.first_descriptor = true,
				.first_content = true,
		};
	}

	[[nodiscard]] auto retained_alias(Handle const& source) const
			-> Handle const* {
		++testing::active_exact_content_index_work.alias_index_lookups;
		auto const found = aliases_.find(source.get());
		return found == aliases_.end() ? nullptr : std::addressof(found->second);
	}

 private:
	std::unordered_map<DescriptorPointer<Handle>, Handle> aliases_;
	std::unordered_map<ContentDigest, std::vector<Handle>, ContentDigestHash>
			buckets_;
};

}  // namespace qsvt_tools::circuit::detail

#pragma once

#include <circuit/payloads.hpp>
#include <circuit/values.hpp>

#include <array>
#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <limits>
#include <utility>
#include <variant>
#include <vector>

namespace qsvt_tools::circuit::detail {

struct NodeId {
	std::uint32_t value{};
	auto operator==(NodeId const&) const -> bool = default;
};

struct SegmentSlot {
	std::uint32_t value{};
	auto operator==(SegmentSlot const&) const -> bool = default;
};

struct NodeRef {
	SegmentSlot segment{};
	NodeId node{};
	auto operator==(NodeRef const&) const -> bool = default;
};

enum class NodeKind : std::uint8_t {
	empty,
	gate,
	sequence,
	adjoint,
	control,
	shift,
};

struct Slice32 {
	std::uint32_t offset{};
	std::uint32_t count{};
	auto operator==(Slice32 const&) const -> bool = default;
};

using PayloadValue = std::variant<UnitaryHandle,
                                  IsometryHandle,
                                  DiagonalHandle,
                                  PauliHandle,
                                  DenseProjectorHandle,
                                  ProjectorHandle>;

struct NodeRecord {
	NodeKind kind{NodeKind::empty};
	std::uint16_t gate_ordinal{};
	Slice32 targets{};
	Slice32 scalars{};
	Slice32 payload_indices{};
	Slice32 edges{};
	Slice32 controls{};
	NodeRef child{};
	std::int64_t offset{};
};

struct SemanticSummary {
	std::vector<Qubit> used_qubits;
	std::vector<Qubit> target_qubits;
	std::vector<Control> root_guards;
};

class ArenaSegment;

class SegmentHandle final {
 public:
	SegmentHandle() noexcept = default;
	explicit SegmentHandle(ArenaSegment* segment) noexcept : segment_(segment) {}
	~SegmentHandle() noexcept;
	SegmentHandle(SegmentHandle const& other) noexcept;
	SegmentHandle(SegmentHandle&& other) noexcept;
	auto operator=(SegmentHandle const& other) noexcept -> SegmentHandle&;
	auto operator=(SegmentHandle&& other) noexcept -> SegmentHandle&;

	[[nodiscard]] auto get() const noexcept -> ArenaSegment const* {
		return segment_;
	}
	[[nodiscard]] auto operator->() noexcept -> ArenaSegment* { return segment_; }
	[[nodiscard]] auto operator->() const noexcept -> ArenaSegment const* {
		return segment_;
	}
	[[nodiscard]] explicit operator bool() const noexcept {
		return segment_ != nullptr;
	}

 private:
	static void retain(ArenaSegment* segment) noexcept;
	void release() noexcept;

	ArenaSegment* segment_{};
};

struct PoolAccounting {
	std::array<std::uint64_t, 6> planned{};
	std::array<std::uint32_t, 6> reserve_calls{};
	std::uint64_t planned_nodes{};
	std::uint64_t planned_imports{};
	std::uint32_t node_reserve_calls{};
	std::uint32_t import_reserve_calls{};
};

class ArenaSegment final {
 public:
	ArenaSegment() noexcept {
		live_segments_.fetch_add(1U, std::memory_order_relaxed);
	}
	ArenaSegment(ArenaSegment const&) = delete;
	auto operator=(ArenaSegment const&) -> ArenaSegment& = delete;
	ArenaSegment(ArenaSegment&&) = delete;
	auto operator=(ArenaSegment&&) -> ArenaSegment& = delete;

	[[nodiscard]] static auto live_segment_count() noexcept -> std::uint64_t {
		return live_segments_.load(std::memory_order_relaxed);
	}

	std::vector<NodeRecord> nodes;
	std::vector<NodeRef> edges;
	std::vector<Qubit> qubits;
	std::vector<Control> controls;
	std::vector<double> scalars;
	std::vector<std::uint32_t> payload_indices;
	std::vector<PayloadValue> payloads;
	std::vector<SegmentHandle> imports;
	PoolAccounting accounting;

 private:
	~ArenaSegment() { live_segments_.fetch_sub(1U, std::memory_order_relaxed); }

	std::atomic<std::uint64_t> references_{1U};
	ArenaSegment* release_next_{};
	inline static std::atomic<std::uint64_t> live_segments_{0U};

	friend class SegmentHandle;
};

inline SegmentHandle::~SegmentHandle() noexcept {
	release();
}

inline SegmentHandle::SegmentHandle(SegmentHandle const& other) noexcept
		: segment_(other.segment_) {
	retain(segment_);
}

inline SegmentHandle::SegmentHandle(SegmentHandle&& other) noexcept
		: segment_(std::exchange(other.segment_, nullptr)) {}

inline auto SegmentHandle::operator=(SegmentHandle const& other) noexcept
		-> SegmentHandle& {
	auto* next = other.segment_;
	retain(next);
	release();
	segment_ = next;
	return *this;
}

inline auto SegmentHandle::operator=(SegmentHandle&& other) noexcept
		-> SegmentHandle& {
	auto* next = std::exchange(other.segment_, nullptr);
	release();
	segment_ = next;
	return *this;
}

inline void SegmentHandle::retain(ArenaSegment* segment) noexcept {
	if (segment == nullptr) {
		return;
	}
	auto observed = segment->references_.load(std::memory_order_relaxed);
	for (;;) {
		assert(observed > 0U);
		assert(observed < std::numeric_limits<std::uint64_t>::max());
		if (observed == 0U ||
		    observed == std::numeric_limits<std::uint64_t>::max()) {
			std::terminate();
		}
		if (segment->references_.compare_exchange_weak(observed, observed + 1U,
		                                               std::memory_order_relaxed,
		                                               std::memory_order_relaxed)) {
			return;
		}
	}
}

inline void SegmentHandle::release() noexcept {
	auto* ready = static_cast<ArenaSegment*>(nullptr);
	auto schedule = [&ready](ArenaSegment* segment) noexcept {
		if (segment == nullptr) {
			return;
		}
		auto const observed = segment->references_.load(std::memory_order_relaxed);
		assert(observed > 0U);
		if (observed == 0U) {
			std::terminate();
		}
		if (segment->references_.fetch_sub(1U, std::memory_order_acq_rel) == 1U) {
			segment->release_next_ = ready;
			ready = segment;
		}
	};

	schedule(std::exchange(segment_, nullptr));
	while (ready != nullptr) {
		auto* segment = ready;
		ready = std::exchange(segment->release_next_, nullptr);
		for (auto& imported : segment->imports) {
			auto* dependency = std::exchange(imported.segment_, nullptr);
			schedule(dependency);
		}
		delete segment;
	}
}

}  // namespace qsvt_tools::circuit::detail

#pragma once

#include <circuit/payloads.hpp>
#include <circuit/values.hpp>

#include <array>
#include <cstdint>
#include <memory>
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
	std::int32_t offset{};
};

struct SemanticSummary {
	std::vector<Qubit> used_qubits;
	std::vector<Qubit> target_qubits;
	std::vector<Control> root_guards;
};

class ArenaSegment;

class SegmentHandle final {
 public:
	SegmentHandle() = default;
	explicit SegmentHandle(std::shared_ptr<ArenaSegment const> segment)
			: segment_(std::move(segment)) {}

	[[nodiscard]] auto get() const noexcept -> ArenaSegment const* {
		return segment_.get();
	}
	[[nodiscard]] auto shared() const noexcept
			-> std::shared_ptr<ArenaSegment const> const& {
		return segment_;
	}
	[[nodiscard]] explicit operator bool() const noexcept {
		return static_cast<bool>(segment_);
	}

 private:
	std::shared_ptr<ArenaSegment const> segment_;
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
	std::vector<NodeRecord> nodes;
	std::vector<NodeRef> edges;
	std::vector<Qubit> qubits;
	std::vector<Control> controls;
	std::vector<double> scalars;
	std::vector<std::uint32_t> payload_indices;
	std::vector<PayloadValue> payloads;
	std::vector<SegmentHandle> imports;
	PoolAccounting accounting;
};

}  // namespace qsvt_tools::circuit::detail

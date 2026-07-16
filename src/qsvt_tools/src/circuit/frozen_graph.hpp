#pragma once

#include "arena.hpp"

#include <circuit/values.hpp>

#include <utility>

namespace qsvt_tools::circuit::detail {

class FrozenGraph final {
 public:
	FrozenGraph(RegisterShape shape,
	            SegmentHandle segment,
	            NodeId root,
	            SemanticSummary summary,
	            bool empty) noexcept
			: shape_(shape),
				segment_(std::move(segment)),
				root_(root),
				summary_(std::move(summary)),
				empty_(empty) {}

	[[nodiscard]] auto shape() const noexcept -> RegisterShape { return shape_; }
	[[nodiscard]] auto segment() const noexcept -> SegmentHandle const& {
		return segment_;
	}
	[[nodiscard]] auto root() const noexcept -> NodeId { return root_; }
	[[nodiscard]] auto summary() const noexcept -> SemanticSummary const& {
		return summary_;
	}
	[[nodiscard]] auto empty() const noexcept -> bool { return empty_; }

 private:
	RegisterShape shape_;
	SegmentHandle segment_;
	NodeId root_;
	SemanticSummary summary_;
	bool empty_;
};

}  // namespace qsvt_tools::circuit::detail

#include <transform.hpp>

#include <optional>
#include <utility>

namespace qsvt_tools {

LogicalSubspaceLayout::LogicalSubspaceLayout(
		circuit::Controls ancillas,
		std::vector<circuit::Qubit> query,
		circuit::IsometryHandle isometry,
		circuit::ProjectorHandle projector) noexcept
		: ancillas_(std::move(ancillas)),
			query_(std::move(query)),
			isometry_(std::move(isometry)),
			projector_(std::move(projector)) {}

auto LogicalSubspaceLayout::ancillas() const noexcept
		-> circuit::Controls const& {
	return ancillas_;
}

auto LogicalSubspaceLayout::query() const noexcept
		-> std::span<circuit::Qubit const> {
	return query_;
}

auto LogicalSubspaceLayout::isometry() const noexcept
		-> circuit::IsometryHandle const& {
	return isometry_;
}

auto LogicalSubspaceLayout::projector() const noexcept
		-> circuit::ProjectorHandle const& {
	return projector_;
}

PostselectionContinuation::PostselectionContinuation(
		std::shared_ptr<LogicalSubspaceLayout const> layout,
		circuit::UnitaryCircuit circuit) noexcept
		: layout_(std::move(layout)), circuit_(std::move(circuit)) {}

auto PostselectionContinuation::layout() const noexcept
		-> std::shared_ptr<LogicalSubspaceLayout const> const& {
	return layout_;
}

auto PostselectionContinuation::circuit() const noexcept
		-> circuit::UnitaryCircuit const& {
	return circuit_;
}

PostselectionContract::PostselectionContract(
		GQSVTPostselection requested,
		std::shared_ptr<LogicalSubspaceLayout const> input,
		std::optional<std::shared_ptr<LogicalSubspaceLayout const>> output,
		std::optional<PostselectionContinuation> continuation) noexcept
		: requested_(requested),
			input_(std::move(input)),
			output_(std::move(output)),
			continuation_(std::move(continuation)) {}

auto PostselectionContract::requested() const noexcept -> GQSVTPostselection {
	return requested_;
}

auto PostselectionContract::input() const noexcept
		-> std::shared_ptr<LogicalSubspaceLayout const> const& {
	return input_;
}

auto PostselectionContract::output() const noexcept
		-> std::optional<std::shared_ptr<LogicalSubspaceLayout const>> const& {
	return output_;
}

auto PostselectionContract::continuation() const noexcept
		-> std::optional<PostselectionContinuation> const& {
	return continuation_;
}

}  // namespace qsvt_tools

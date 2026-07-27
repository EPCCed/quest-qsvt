#include <transform.hpp>

#include <utility>

namespace qsvt_tools {

LogicalSubspaceLayout::LogicalSubspaceLayout(
		circuit::Controls ancillas,
		std::vector<circuit::Qubit> query,
		circuit::IsometryHandle isometry) noexcept
		: ancillas_(std::move(ancillas)),
		  query_(std::move(query)),
		  isometry_(std::move(isometry)) {}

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

}  // namespace qsvt_tools

#pragma once

#include "arena.hpp"
#include "content_identity.hpp"

#include <type_traits>
#include <variant>

namespace qsvt_tools::circuit::detail::testing {

template <class Handle>
[[nodiscard]] auto content_token(Handle const& handle) noexcept
		-> ContentToken {
	return PayloadContentAccess::content_token(handle);
}

[[nodiscard]] inline auto exact_projector_equal(
		ProjectorHandle const& left,
		ProjectorHandle const& right) noexcept -> bool {
	return PayloadContentAccess::same_content(left, right);
}

[[nodiscard]] inline auto exact_content_equal(
		PayloadValue const& left,
		PayloadValue const& right) noexcept -> bool {
	if (left.index() != right.index()) {
		return false;
	}
	return std::visit(
			[](auto const& first, auto const& second) noexcept {
				using first_type = std::remove_cvref_t<decltype(first)>;
				using second_type = std::remove_cvref_t<decltype(second)>;
				if constexpr (!std::same_as<first_type, second_type>) {
					return false;
				} else if constexpr (std::same_as<first_type, ProjectorHandle>) {
					return exact_projector_equal(first, second);
				} else {
					return PayloadContentAccess::same_content(first, second);
				}
			},
			left, right);
}

}  // namespace qsvt_tools::circuit::detail::testing

#pragma once

#include <intervals/core.hpp>

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <initializer_list>
#include <ranges>
#include <type_traits>
#include <utility>
#include <vector>

namespace quest_qsvt::intervals {

/**
 * @brief Immutable normalized finite union of closed real intervals.
 *
 * Empty components are discarded. Remaining components are sorted by their
 * exact endpoints and merged only when their represented closed sets overlap
 * or share an endpoint.
 */
template <detail::interval_endpoint T>
class interval_union {
 public:
	using value_type = interval<T>;
	using container_type = std::vector<value_type>;
	using const_iterator = typename container_type::const_iterator;

	interval_union() = default;

	interval_union(std::initializer_list<value_type> components)
			: components_{components} {
		normalize();
	}

	template <std::ranges::input_range Range>
		requires std::same_as<
				std::remove_cvref_t<std::ranges::range_value_t<Range>>,
				value_type>
	explicit interval_union(Range&& components) {
		for (auto const& component : components) {
			components_.push_back(component);
		}
		normalize();
	}

	[[nodiscard]] auto empty() const noexcept -> bool {
		return components_.empty();
	}

	[[nodiscard]] auto size() const noexcept -> std::size_t {
		return components_.size();
	}

	[[nodiscard]] auto begin() const noexcept -> const_iterator {
		return components_.cbegin();
	}

	[[nodiscard]] auto end() const noexcept -> const_iterator {
		return components_.cend();
	}

	[[nodiscard]] auto begin() noexcept -> const_iterator {
		return components_.cbegin();
	}

	[[nodiscard]] auto end() noexcept -> const_iterator {
		return components_.cend();
	}

	[[nodiscard]] auto contains(T value) const -> bool {
		return std::ranges::any_of(components_, [value](auto const& component) {
			return component.contains(value);
		});
	}

	[[nodiscard]] auto contains(value_type const& value) const -> bool {
		if (value.is_empty()) {
			return true;
		}
		return std::ranges::any_of(components_, [&value](auto const& component) {
			return component.contains(value);
		});
	}

	[[nodiscard]] auto intersection(value_type const& value) const
			-> interval_union {
		if (value.is_empty()) {
			return {};
		}

		auto intersections = container_type{};
		intersections.reserve(components_.size());
		for (auto const& component : components_) {
			auto const lower =
					std::max(component.lower_unchecked(), value.lower_unchecked());
			auto const upper =
					std::min(component.upper_unchecked(), value.upper_unchecked());
			intersections.emplace_back(lower, upper);
		}
		return interval_union{std::move(intersections)};
	}

 private:
	container_type components_;

	void normalize() {
		std::erase_if(components_,
		              [](auto const& component) { return component.is_empty(); });
		std::ranges::sort(components_, [](auto const& lhs, auto const& rhs) {
			if (lhs.lower_unchecked() != rhs.lower_unchecked()) {
				return lhs.lower_unchecked() < rhs.lower_unchecked();
			}
			return lhs.upper_unchecked() < rhs.upper_unchecked();
		});

		auto normalized = container_type{};
		normalized.reserve(components_.size());
		for (auto const& component : components_) {
			if (normalized.empty() ||
			    normalized.back().upper_unchecked() < component.lower_unchecked()) {
				normalized.push_back(component);
				continue;
			}

			auto const lower = normalized.back().lower_unchecked();
			auto const upper = std::max(normalized.back().upper_unchecked(),
			                            component.upper_unchecked());
			normalized.back() = value_type{lower, upper};
		}
		components_ = std::move(normalized);
	}
};

template <detail::interval_endpoint T>
[[nodiscard]] auto same_interval_union(interval_union<T> const& lhs,
                                       interval_union<T> const& rhs) -> bool {
	return lhs.size() == rhs.size() &&
	       std::ranges::equal(lhs, rhs, [](auto const& a, auto const& b) {
					 return same_interval(a, b);
				 });
}

}  // namespace quest_qsvt::intervals

#pragma once

#include <intervals/core.hpp>
#include <intervals/decorations.hpp>

namespace quest_qsvt::intervals {

template <detail::interval_endpoint T>
class decorated_interval {
public:
	using value_type = T;
	using interval_type = interval<T>;

	constexpr decorated_interval() = default;

	constexpr explicit decorated_interval(interval_type bare)
		: decorated_interval{bare, decoration::com}
	{}

	constexpr decorated_interval(interval_type bare, decoration value)
		: bare_{bare}
		, decoration_{value}
	{
		canonicalize();
	}

	[[nodiscard]] static constexpr auto nai() -> decorated_interval
	{
		return {};
	}

	[[nodiscard]] constexpr auto bare() const -> interval_type const&
	{
		return bare_;
	}

	[[nodiscard]] constexpr auto decoration_value() const -> decoration
	{
		return decoration_;
	}

	[[nodiscard]] constexpr auto is_nai() const -> bool
	{
		return decoration_ == decoration::ill;
	}

	[[nodiscard]] constexpr auto is_empty() const -> bool
	{
		return bare_.is_empty();
	}

private:
	constexpr auto canonicalize() -> void
	{
		if (!is_valid_decoration(decoration_) || decoration_ == decoration::ill) {
			bare_ = interval_type::empty();
			decoration_ = decoration::ill;
			return;
		}

		if (bare_.is_empty()) {
			decoration_ = min_decoration(decoration_, decoration::trv);
		}
	}

	interval_type bare_{interval_type::empty()};
	decoration decoration_{decoration::ill};
};

template <detail::interval_endpoint T, detail::interval_endpoint U>
	requires detail::common_interval_endpoint<T, U>
[[nodiscard]] constexpr auto same_decorated_interval(decorated_interval<T> const& a,
													 decorated_interval<U> const& b) -> bool
{
	return same_interval(a.bare(), b.bare()) && a.decoration_value() == b.decoration_value();
}

} // namespace quest_qsvt::intervals

#pragma once

#include <intervals/core.hpp>

#include <initializer_list>
#include <ranges>
#include <type_traits>
#include <utility>

namespace quest_qsvt::intervals {

namespace detail {

template <typename T>
struct is_bare_interval : std::false_type {};

template <interval_endpoint T>
struct is_bare_interval<interval<T>> : std::true_type {};

template <typename T>
inline constexpr auto is_bare_interval_v =
		is_bare_interval<std::remove_cvref_t<T>>::value;

}  // namespace detail

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto lower(interval<T> const& x) -> T {
	return x.lower();
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto upper(interval<T> const& x) -> T {
	return x.upper();
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto width(interval<T> const& x) -> T {
	return x.width();
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto midpoint(interval<T> const& x) -> T {
	return x.midpoint();
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto contains(interval<T> const& x, T value) -> bool {
	return x.contains(value);
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto zero_in(interval<T> const& x) -> bool {
	return x.contains(T{0});
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto overlap(interval<T> const& a, interval<T> const& b)
		-> bool {
	return a.overlaps(b);
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto hull(interval<T> const& a, interval<T> const& b)
		-> interval<T> {
	if (a.is_empty()) {
		return b;
	}
	if (b.is_empty()) {
		return a;
	}

	auto const lower_bound = b.lower_unchecked() < a.lower_unchecked()
	                             ? b.lower_unchecked()
	                             : a.lower_unchecked();
	auto const upper_bound = a.upper_unchecked() < b.upper_unchecked()
	                             ? b.upper_unchecked()
	                             : a.upper_unchecked();
	return {lower_bound, upper_bound};
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto hull(std::initializer_list<interval<T>> values)
		-> interval<T> {
	auto result = interval<T>::empty();
	for (auto const& value : values) {
		result = hull(result, value);
	}
	return result;
}

template <std::ranges::input_range Range>
	requires detail::is_bare_interval_v<std::ranges::range_value_t<Range>>
[[nodiscard]] constexpr auto hull(Range&& values)
		-> std::remove_cvref_t<std::ranges::range_value_t<Range>> {
	using interval_type = std::remove_cvref_t<std::ranges::range_value_t<Range>>;

	auto result = interval_type::empty();
	for (auto const& value : values) {
		result = hull(result, value);
	}
	return result;
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto intersection(interval<T> const& a,
                                          interval<T> const& b) -> interval<T> {
	if (a.is_empty() || b.is_empty()) {
		return interval<T>::empty();
	}

	auto const lower_bound = a.lower_unchecked() < b.lower_unchecked()
	                             ? b.lower_unchecked()
	                             : a.lower_unchecked();
	auto const upper_bound = a.upper_unchecked() < b.upper_unchecked()
	                             ? a.upper_unchecked()
	                             : b.upper_unchecked();
	return {lower_bound, upper_bound};
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto intersection(
		std::initializer_list<interval<T>> values) -> interval<T> {
	if (values.size() == 0U) {
		return interval<T>::empty();
	}

	auto current = values.begin();
	auto result = *current;
	++current;
	for (; current != values.end(); ++current) {
		result = intersection(result, *current);
	}
	return result;
}

template <std::ranges::input_range Range>
	requires detail::is_bare_interval_v<std::ranges::range_value_t<Range>>
[[nodiscard]] constexpr auto intersection(Range&& values)
		-> std::remove_cvref_t<std::ranges::range_value_t<Range>> {
	using interval_type = std::remove_cvref_t<std::ranges::range_value_t<Range>>;

	auto current = std::ranges::begin(values);
	auto const last = std::ranges::end(values);
	if (current == last) {
		return interval_type::empty();
	}

	auto result = *current;
	++current;
	for (; current != last; ++current) {
		result = intersection(result, *current);
	}
	return result;
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto bisect(interval<T> const& x)
		-> std::pair<interval<T>, interval<T>> {
	if (x.is_empty()) {
		return {interval<T>::empty(), interval<T>::empty()};
	}

	auto const split = x.midpoint();
	return {{x.lower_unchecked(), split}, {split, x.upper_unchecked()}};
}

}  // namespace quest_qsvt::intervals

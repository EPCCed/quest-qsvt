#pragma once

#include <cassert>
#include <concepts>
#include <expected>
#include <numeric>
#include <string_view>
#include <type_traits>
#include <utility>

namespace quest_qsvt::intervals {

namespace detail {

template <typename T>
struct endpoint_traits_impl {
	using endpoint_type = T;

	static constexpr bool is_supported = false;
	static constexpr bool supports_directed_rounding = false;
	static constexpr bool uses_fenv_rounding = false;
};

template <>
struct endpoint_traits_impl<float> {
	using endpoint_type = float;

	static constexpr bool is_supported = true;
	static constexpr bool supports_directed_rounding = true;
	static constexpr bool uses_fenv_rounding = true;
};

template <>
struct endpoint_traits_impl<double> {
	using endpoint_type = double;

	static constexpr bool is_supported = true;
	static constexpr bool supports_directed_rounding = true;
	static constexpr bool uses_fenv_rounding = true;
};

template <>
struct endpoint_traits_impl<long double> {
	using endpoint_type = long double;

	static constexpr bool is_supported = true;
	static constexpr bool supports_directed_rounding = true;
	static constexpr bool uses_fenv_rounding = true;
};

} // namespace detail

template <typename T>
struct endpoint_traits : detail::endpoint_traits_impl<std::remove_cvref_t<T>> {
	using endpoint_type = std::remove_cvref_t<T>;
};

template <typename T>
concept directed_rounding_endpoint = endpoint_traits<T>::supports_directed_rounding;

enum class rounding_error {
	current_mode_unavailable,
	set_upward_failed,
};

[[nodiscard]] constexpr auto to_string(rounding_error error) noexcept -> std::string_view
{
	switch (error) {
	case rounding_error::current_mode_unavailable:
		return "current floating-point rounding mode is unavailable";
	case rounding_error::set_upward_failed:
		return "failed to set upward floating-point rounding mode";
	}

	return "unknown rounding error";
}

[[nodiscard]] auto rounding_mode_is_upward() noexcept -> bool;

class scoped_rounding {
public:
	[[nodiscard]] static auto create() -> std::expected<scoped_rounding, rounding_error>;

	~scoped_rounding() noexcept;

	scoped_rounding(scoped_rounding const&) = delete;
	auto operator=(scoped_rounding const&) -> scoped_rounding& = delete;

	scoped_rounding(scoped_rounding&& other) noexcept;
	auto operator=(scoped_rounding&& other) -> scoped_rounding& = delete;

	[[nodiscard]] auto previous_mode() const noexcept -> int;

private:
	explicit scoped_rounding(int previous_mode) noexcept;

	int previous_mode_{};
	bool active_{false};
};

namespace detail {

template <typename T>
concept interval_endpoint =
	directed_rounding_endpoint<T> && std::floating_point<std::remove_cv_t<T>> && std::regular<T> &&
	std::totally_ordered<T> &&
	requires(T lhs, T rhs) {
		T{0};
		T{2};
		{ lhs + rhs } -> std::convertible_to<T>;
		{ lhs - rhs } -> std::convertible_to<T>;
		{ lhs / T{2} } -> std::convertible_to<T>;
	};

} // namespace detail

/**
 * @brief Closed real interval with explicit empty-set representation.
 *
 * The non-empty interval stores the closed set [lower, upper]. Empty intervals
 * are represented explicitly and canonicalized so all empty intervals compare
 * equal.
 */
template <detail::interval_endpoint T>
class interval {
public:
	using value_type = T;

	constexpr interval() = default;

	constexpr interval(T lower, T upper)
	{
		if (lower <= upper) {
			lower_ = lower;
			upper_ = upper;
			empty_ = false;
		}
	}

	[[nodiscard]] static constexpr auto empty() -> interval
	{
		return {};
	}

	[[nodiscard]] static constexpr auto point(T value) -> interval
	{
		return {value, value};
	}

	[[nodiscard]] static constexpr auto from_unordered_bounds(T a, T b) -> interval
	{
		if (b < a) {
			return {b, a};
		}
		return {a, b};
	}

	[[nodiscard]] constexpr auto lower() const -> T
	{
		assert(!is_empty());
		return lower_;
	}

	[[nodiscard]] constexpr auto upper() const -> T
	{
		assert(!is_empty());
		return upper_;
	}

	[[nodiscard]] constexpr auto lower_unchecked() const -> T
	{
		return lower_;
	}

	[[nodiscard]] constexpr auto upper_unchecked() const -> T
	{
		return upper_;
	}

	[[nodiscard]] constexpr auto is_empty() const -> bool
	{
		return empty_;
	}

	[[nodiscard]] constexpr auto width() const -> T
	{
		if (is_empty()) {
			return T{};
		}
		return upper_ - lower_;
	}

	[[nodiscard]] constexpr auto midpoint() const -> T
	{
		if (is_empty()) {
			return T{};
		}
		return std::midpoint(lower_, upper_);
	}

	[[nodiscard]] constexpr auto contains(T value) const -> bool
	{
		return !is_empty() && lower_ <= value && value <= upper_;
	}

	[[nodiscard]] constexpr auto contains(interval const& other) const -> bool
	{
		if (other.is_empty()) {
			return true;
		}
		return !is_empty() && lower_ <= other.lower_ && other.upper_ <= upper_;
	}

	[[nodiscard]] constexpr auto overlaps(interval const& other) const -> bool
	{
		return !is_empty() && !other.is_empty() && lower_ <= other.upper_ && other.lower_ <= upper_;
	}

	[[nodiscard]] constexpr auto singleton() const -> bool
	{
		return !is_empty() && lower_ == upper_;
	}

	[[nodiscard]] constexpr auto operator==(interval const&) const -> bool = default;

private:
	T lower_{};
	T upper_{};
	bool empty_{true};
};

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto lower(interval<T> const& x) -> T
{
	return x.lower();
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto upper(interval<T> const& x) -> T
{
	return x.upper();
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto width(interval<T> const& x) -> T
{
	return x.width();
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto midpoint(interval<T> const& x) -> T
{
	return x.midpoint();
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto contains(interval<T> const& x, T value) -> bool
{
	return x.contains(value);
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto zero_in(interval<T> const& x) -> bool
{
	return x.contains(T{0});
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto overlap(interval<T> const& a, interval<T> const& b) -> bool
{
	return a.overlaps(b);
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto hull(interval<T> const& a, interval<T> const& b) -> interval<T>
{
	if (a.is_empty()) {
		return b;
	}
	if (b.is_empty()) {
		return a;
	}

	auto const lower_bound =
		b.lower_unchecked() < a.lower_unchecked() ? b.lower_unchecked() : a.lower_unchecked();
	auto const upper_bound =
		a.upper_unchecked() < b.upper_unchecked() ? b.upper_unchecked() : a.upper_unchecked();
	return {lower_bound, upper_bound};
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto intersection(interval<T> const& a, interval<T> const& b) -> interval<T>
{
	if (a.is_empty() || b.is_empty()) {
		return interval<T>::empty();
	}

	auto const lower_bound =
		a.lower_unchecked() < b.lower_unchecked() ? b.lower_unchecked() : a.lower_unchecked();
	auto const upper_bound =
		a.upper_unchecked() < b.upper_unchecked() ? a.upper_unchecked() : b.upper_unchecked();
	return {lower_bound, upper_bound};
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto bisect(interval<T> const& x) -> std::pair<interval<T>, interval<T>>
{
	if (x.is_empty()) {
		return {interval<T>::empty(), interval<T>::empty()};
	}

	auto const split = x.midpoint();
	return {{x.lower_unchecked(), split}, {split, x.upper_unchecked()}};
}

/**
 * @brief Version marker for the interval library.
 */
[[nodiscard]] constexpr auto version() noexcept -> std::string_view
{
	return "0.1.0";
}

} // namespace quest_qsvt::intervals

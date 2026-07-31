#pragma once

#include <intervals/core.hpp>
#include <intervals/detail/rounded_arithmetic.hpp>
#include <intervals/detail/scalar.hpp>
#include <intervals/rounding.hpp>
#include <intervals/set_ops.hpp>

#include <algorithm>
#include <limits>
#include <type_traits>

namespace quest_qsvt::intervals {

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto operator+(interval<T> const& x) -> interval<T> {
	return x;
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto operator-(interval<T> const& x) -> interval<T> {
	if (x.is_empty()) {
		return interval<T>::empty();
	}
	return {-x.upper_unchecked(), -x.lower_unchecked()};
}

namespace detail {

template <interval_endpoint T>
[[nodiscard]] auto upward_nonnegative_power(T value, unsigned int exponent)
		-> T {
	auto result = T{1};
	for (auto i = 0U; i < exponent; ++i) {
		result = upward_product(result, value);
	}
	return result;
}

template <interval_endpoint T>
[[nodiscard]] auto downward_nonnegative_power(T value, unsigned int exponent)
		-> T {
	auto result = T{1};
	for (auto i = 0U; i < exponent; ++i) {
		result = downward_product(result, value);
	}
	return result;
}

template <interval_endpoint T>
[[nodiscard]] auto upward_signed_power(T value, unsigned int exponent) -> T {
	if (value < T{0} && exponent % 2U != 0U) {
		return -downward_nonnegative_power(-value, exponent);
	}
	return upward_nonnegative_power(value < T{0} ? -value : value, exponent);
}

template <interval_endpoint T>
[[nodiscard]] auto downward_signed_power(T value, unsigned int exponent) -> T {
	if (value < T{0} && exponent % 2U != 0U) {
		return -upward_nonnegative_power(-value, exponent);
	}
	return downward_nonnegative_power(value < T{0} ? -value : value, exponent);
}

}  // namespace detail

template <detail::interval_endpoint T>
[[nodiscard]] auto operator+(interval<T> const& lhs, interval<T> const& rhs)
		-> interval<T> {
	if (lhs.is_empty() || rhs.is_empty()) {
		return interval<T>::empty();
	}

	detail::require_upward_rounding();
	return {detail::downward_sum(lhs.lower_unchecked(), rhs.lower_unchecked()),
	        lhs.upper_unchecked() + rhs.upper_unchecked()};
}

template <detail::interval_endpoint T, detail::interval_endpoint U>
	requires(!std::same_as<T, U> && detail::common_interval_endpoint<T, U>)
[[nodiscard]] auto operator+(interval<T> const& lhs, interval<U> const& rhs)
		-> interval<detail::common_endpoint_t<T, U>> {
	using common_type = detail::common_endpoint_t<T, U>;
	return detail::convert_interval<common_type>(lhs) +
	       detail::convert_interval<common_type>(rhs);
}

template <detail::interval_endpoint T, typename U>
	requires detail::interval_scalar_for<U, T>
[[nodiscard]] auto operator+(interval<T> const& lhs, U const& rhs)
		-> interval<detail::common_endpoint_t<T, U>> {
	using common_type = detail::common_endpoint_t<T, U>;
	return detail::convert_interval<common_type>(lhs) +
	       detail::scalar_interval<common_type>(rhs);
}

template <typename U, detail::interval_endpoint T>
	requires detail::interval_scalar_for<U, T>
[[nodiscard]] auto operator+(U const& lhs, interval<T> const& rhs)
		-> interval<detail::common_endpoint_t<T, U>> {
	using common_type = detail::common_endpoint_t<T, U>;
	return detail::scalar_interval<common_type>(lhs) +
	       detail::convert_interval<common_type>(rhs);
}

template <detail::interval_endpoint T>
auto operator+=(interval<T>& lhs, interval<T> const& rhs) -> interval<T>& {
	lhs = lhs + rhs;
	return lhs;
}

template <detail::interval_endpoint T, typename U>
	requires detail::interval_scalar_for<U, T> &&
           std::same_as<detail::common_endpoint_t<T, U>, T>
auto operator+=(interval<T>& lhs, U const& rhs) -> interval<T>& {
	lhs = lhs + rhs;
	return lhs;
}

template <detail::interval_endpoint T>
[[nodiscard]] auto operator-(interval<T> const& lhs, interval<T> const& rhs)
		-> interval<T> {
	if (lhs.is_empty() || rhs.is_empty()) {
		return interval<T>::empty();
	}

	detail::require_upward_rounding();
	return {
			detail::downward_difference(lhs.lower_unchecked(), rhs.upper_unchecked()),
			lhs.upper_unchecked() - rhs.lower_unchecked()};
}

template <detail::interval_endpoint T, detail::interval_endpoint U>
	requires(!std::same_as<T, U> && detail::common_interval_endpoint<T, U>)
[[nodiscard]] auto operator-(interval<T> const& lhs, interval<U> const& rhs)
		-> interval<detail::common_endpoint_t<T, U>> {
	using common_type = detail::common_endpoint_t<T, U>;
	return detail::convert_interval<common_type>(lhs) -
	       detail::convert_interval<common_type>(rhs);
}

template <detail::interval_endpoint T, typename U>
	requires detail::interval_scalar_for<U, T>
[[nodiscard]] auto operator-(interval<T> const& lhs, U const& rhs)
		-> interval<detail::common_endpoint_t<T, U>> {
	using common_type = detail::common_endpoint_t<T, U>;
	return detail::convert_interval<common_type>(lhs) -
	       detail::scalar_interval<common_type>(rhs);
}

template <typename U, detail::interval_endpoint T>
	requires detail::interval_scalar_for<U, T>
[[nodiscard]] auto operator-(U const& lhs, interval<T> const& rhs)
		-> interval<detail::common_endpoint_t<T, U>> {
	using common_type = detail::common_endpoint_t<T, U>;
	return detail::scalar_interval<common_type>(lhs) -
	       detail::convert_interval<common_type>(rhs);
}

template <detail::interval_endpoint T>
auto operator-=(interval<T>& lhs, interval<T> const& rhs) -> interval<T>& {
	lhs = lhs - rhs;
	return lhs;
}

template <detail::interval_endpoint T, typename U>
	requires detail::interval_scalar_for<U, T> &&
           std::same_as<detail::common_endpoint_t<T, U>, T>
auto operator-=(interval<T>& lhs, U const& rhs) -> interval<T>& {
	lhs = lhs - rhs;
	return lhs;
}

template <detail::interval_endpoint T>
[[nodiscard]] auto operator*(interval<T> const& lhs, interval<T> const& rhs)
		-> interval<T> {
	if (lhs.is_empty() || rhs.is_empty()) {
		return interval<T>::empty();
	}

	detail::require_upward_rounding();

	auto const lower_lower =
			detail::downward_product(lhs.lower_unchecked(), rhs.lower_unchecked());
	auto const lower_upper =
			detail::downward_product(lhs.lower_unchecked(), rhs.upper_unchecked());
	auto const upper_lower =
			detail::downward_product(lhs.upper_unchecked(), rhs.lower_unchecked());
	auto const upper_upper =
			detail::downward_product(lhs.upper_unchecked(), rhs.upper_unchecked());

	auto const upper_lower_lower =
			detail::upward_product(lhs.lower_unchecked(), rhs.lower_unchecked());
	auto const upper_lower_upper =
			detail::upward_product(lhs.lower_unchecked(), rhs.upper_unchecked());
	auto const upper_upper_lower =
			detail::upward_product(lhs.upper_unchecked(), rhs.lower_unchecked());
	auto const upper_upper_upper =
			detail::upward_product(lhs.upper_unchecked(), rhs.upper_unchecked());

	return {detail::min4(lower_lower, lower_upper, upper_lower, upper_upper),
	        detail::max4(upper_lower_lower, upper_lower_upper, upper_upper_lower,
	                     upper_upper_upper)};
}

template <detail::interval_endpoint T, detail::interval_endpoint U>
	requires(!std::same_as<T, U> && detail::common_interval_endpoint<T, U>)
[[nodiscard]] auto operator*(interval<T> const& lhs, interval<U> const& rhs)
		-> interval<detail::common_endpoint_t<T, U>> {
	using common_type = detail::common_endpoint_t<T, U>;
	return detail::convert_interval<common_type>(lhs) *
	       detail::convert_interval<common_type>(rhs);
}

template <detail::interval_endpoint T, typename U>
	requires detail::interval_scalar_for<U, T>
[[nodiscard]] auto operator*(interval<T> const& lhs, U const& rhs)
		-> interval<detail::common_endpoint_t<T, U>> {
	using common_type = detail::common_endpoint_t<T, U>;
	return detail::convert_interval<common_type>(lhs) *
	       detail::scalar_interval<common_type>(rhs);
}

template <typename U, detail::interval_endpoint T>
	requires detail::interval_scalar_for<U, T>
[[nodiscard]] auto operator*(U const& lhs, interval<T> const& rhs)
		-> interval<detail::common_endpoint_t<T, U>> {
	using common_type = detail::common_endpoint_t<T, U>;
	return detail::scalar_interval<common_type>(lhs) *
	       detail::convert_interval<common_type>(rhs);
}

template <detail::interval_endpoint T>
auto operator*=(interval<T>& lhs, interval<T> const& rhs) -> interval<T>& {
	lhs = lhs * rhs;
	return lhs;
}

template <detail::interval_endpoint T, typename U>
	requires detail::interval_scalar_for<U, T> &&
           std::same_as<detail::common_endpoint_t<T, U>, T>
auto operator*=(interval<T>& lhs, U const& rhs) -> interval<T>& {
	lhs = lhs * rhs;
	return lhs;
}

template <detail::interval_endpoint T>
[[nodiscard]] auto operator/(interval<T> const& lhs, interval<T> const& rhs)
		-> interval<T> {
	if (lhs.is_empty() || rhs.is_empty()) {
		return interval<T>::empty();
	}

	detail::require_upward_rounding();

	if (zero_in(rhs)) {
		auto const infinity = std::numeric_limits<T>::infinity();
		return {-infinity, infinity};
	}

	return lhs * reciprocal(rhs);
}

template <detail::interval_endpoint T, detail::interval_endpoint U>
	requires(!std::same_as<T, U> && detail::common_interval_endpoint<T, U>)
[[nodiscard]] auto operator/(interval<T> const& lhs, interval<U> const& rhs)
		-> interval<detail::common_endpoint_t<T, U>> {
	using common_type = detail::common_endpoint_t<T, U>;
	return detail::convert_interval<common_type>(lhs) /
	       detail::convert_interval<common_type>(rhs);
}

template <detail::interval_endpoint T, typename U>
	requires detail::interval_scalar_for<U, T>
[[nodiscard]] auto operator/(interval<T> const& lhs, U const& rhs)
		-> interval<detail::common_endpoint_t<T, U>> {
	using common_type = detail::common_endpoint_t<T, U>;
	return detail::convert_interval<common_type>(lhs) /
	       detail::scalar_interval<common_type>(rhs);
}

template <typename U, detail::interval_endpoint T>
	requires detail::interval_scalar_for<U, T>
[[nodiscard]] auto operator/(U const& lhs, interval<T> const& rhs)
		-> interval<detail::common_endpoint_t<T, U>> {
	using common_type = detail::common_endpoint_t<T, U>;
	return detail::scalar_interval<common_type>(lhs) /
	       detail::convert_interval<common_type>(rhs);
}

template <detail::interval_endpoint T>
auto operator/=(interval<T>& lhs, interval<T> const& rhs) -> interval<T>& {
	lhs = lhs / rhs;
	return lhs;
}

template <detail::interval_endpoint T, typename U>
	requires detail::interval_scalar_for<U, T> &&
           std::same_as<detail::common_endpoint_t<T, U>, T>
auto operator/=(interval<T>& lhs, U const& rhs) -> interval<T>& {
	lhs = lhs / rhs;
	return lhs;
}

template <detail::interval_endpoint T>
[[nodiscard]] auto reciprocal(interval<T> const& x) -> interval<T> {
	if (x.is_empty()) {
		return interval<T>::empty();
	}

	detail::require_upward_rounding();

	if (zero_in(x)) {
		auto const infinity = std::numeric_limits<T>::infinity();
		return {-infinity, infinity};
	}

	return {detail::downward_quotient(T{1}, x.upper_unchecked()),
	        T{1} / x.lower_unchecked()};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto square(interval<T> const& x) -> interval<T> {
	if (x.is_empty()) {
		return interval<T>::empty();
	}

	detail::require_upward_rounding();

	if (T{0} <= x.lower_unchecked()) {
		return {detail::downward_product(x.lower_unchecked(), x.lower_unchecked()),
		        detail::upward_product(x.upper_unchecked(), x.upper_unchecked())};
	}
	if (x.upper_unchecked() <= T{0}) {
		return {detail::downward_product(x.upper_unchecked(), x.upper_unchecked()),
		        detail::upward_product(x.lower_unchecked(), x.lower_unchecked())};
	}

	auto const lower_magnitude = -x.lower_unchecked();
	auto const upper_magnitude = x.upper_unchecked();
	auto const max_magnitude =
			lower_magnitude < upper_magnitude ? upper_magnitude : lower_magnitude;
	return {T{0}, detail::upward_product(max_magnitude, max_magnitude)};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto cube(interval<T> const& x) -> interval<T> {
	if (x.is_empty()) {
		return interval<T>::empty();
	}

	detail::require_upward_rounding();
	return {detail::downward_signed_power(x.lower_unchecked(), 3U),
	        detail::upward_signed_power(x.upper_unchecked(), 3U)};
}

namespace detail {

template <interval_endpoint T>
[[nodiscard]] auto positive_integer_power(interval<T> const& x,
                                          unsigned int exponent)
		-> interval<T> {
	if (exponent == 1U) {
		return x;
	}
	if (exponent == 2U) {
		return square(x);
	}
	if (exponent == 3U) {
		return cube(x);
	}

	detail::require_upward_rounding();

	if (exponent % 2U != 0U) {
		return {detail::downward_signed_power(x.lower_unchecked(), exponent),
		        detail::upward_signed_power(x.upper_unchecked(), exponent)};
	}

	if (T{0} <= x.lower_unchecked()) {
		return {detail::downward_nonnegative_power(x.lower_unchecked(), exponent),
		        detail::upward_nonnegative_power(x.upper_unchecked(), exponent)};
	}
	if (x.upper_unchecked() <= T{0}) {
		return {detail::downward_nonnegative_power(-x.upper_unchecked(), exponent),
		        detail::upward_nonnegative_power(-x.lower_unchecked(), exponent)};
	}

	auto const lower_magnitude = -x.lower_unchecked();
	auto const upper_magnitude = x.upper_unchecked();
	auto const max_magnitude =
			lower_magnitude < upper_magnitude ? upper_magnitude : lower_magnitude;
	return {T{0}, detail::upward_nonnegative_power(max_magnitude, exponent)};
}

}  // namespace detail

template <detail::interval_endpoint T>
[[nodiscard]] auto pow(interval<T> const& x, int exponent) -> interval<T> {
	if (x.is_empty()) {
		return interval<T>::empty();
	}
	if (exponent == 0) {
		return interval<T>::point(T{1});
	}

	auto const positive_exponent =
			exponent < 0 ? static_cast<unsigned int>(-(exponent + 1)) +
												 static_cast<unsigned int>(1)
									 : static_cast<unsigned int>(exponent);
	auto const positive_power =
			detail::positive_integer_power(x, positive_exponent);
	if (exponent < 0) {
		return reciprocal(positive_power);
	}
	return positive_power;
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto radius(interval<T> const& x) -> T {
	if (x.is_empty()) {
		return T{};
	}

	return (x.upper_unchecked() / T{2}) - (x.lower_unchecked() / T{2});
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto magnitude(interval<T> const& x) -> T {
	if (x.is_empty()) {
		return T{};
	}

	auto const lower_magnitude =
			x.lower_unchecked() < T{0} ? -x.lower_unchecked() : x.lower_unchecked();
	auto const upper_magnitude =
			x.upper_unchecked() < T{0} ? -x.upper_unchecked() : x.upper_unchecked();
	return lower_magnitude < upper_magnitude ? upper_magnitude : lower_magnitude;
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto mignitude(interval<T> const& x) -> T {
	if (x.is_empty() || zero_in(x)) {
		return T{};
	}

	auto const lower_magnitude =
			x.lower_unchecked() < T{0} ? -x.lower_unchecked() : x.lower_unchecked();
	auto const upper_magnitude =
			x.upper_unchecked() < T{0} ? -x.upper_unchecked() : x.upper_unchecked();
	return lower_magnitude < upper_magnitude ? lower_magnitude : upper_magnitude;
}

}  // namespace quest_qsvt::intervals

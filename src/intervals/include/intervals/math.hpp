#pragma once

#include <intervals/arithmetic.hpp>
#include <intervals/detail/rounded_arithmetic.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace quest_qsvt::intervals {

namespace detail {

template <interval_endpoint T>
[[nodiscard]] auto next_down(T value) -> T {
	if (std::isinf(value) && value < T{0}) {
		return value;
	}
	return std::nextafter(value, -std::numeric_limits<T>::infinity());
}

template <interval_endpoint T>
[[nodiscard]] auto next_up(T value) -> T {
	if (std::isinf(value) && T{0} < value) {
		return value;
	}
	return std::nextafter(value, std::numeric_limits<T>::infinity());
}

template <interval_endpoint T, typename Function>
[[nodiscard]] auto downward_libm(Function&& function, T value) -> T {
	return next_down(static_cast<T>(function(value)));
}

template <interval_endpoint T, typename Function>
[[nodiscard]] auto upward_libm(Function&& function, T value) -> T {
	return next_up(static_cast<T>(function(value)));
}

template <interval_endpoint T>
[[nodiscard]] constexpr auto pi() -> T {
	return std::numbers::pi_v<T>;
}

template <interval_endpoint T>
[[nodiscard]] auto periodic_reduction_margin(interval<T> const& x)
		-> long double {
	auto const lower = static_cast<long double>(x.lower_unchecked());
	auto const upper = static_cast<long double>(x.upper_unchecked());
	auto const scale = std::max({std::fabs(lower), std::fabs(upper), 1.0L});
	auto const endpoint_epsilon =
			static_cast<long double>(std::numeric_limits<T>::epsilon());
	auto const reduction_epsilon = std::numeric_limits<long double>::epsilon();
	return 256.0L * (endpoint_epsilon + reduction_epsilon) * scale;
}

template <interval_endpoint T>
[[nodiscard]] auto contains_periodic_point(interval<T> const& x,
                                           long double phase,
                                           long double period) -> bool {
	if (x.is_empty()) {
		return false;
	}

	auto const lower = static_cast<long double>(x.lower_unchecked());
	auto const upper = static_cast<long double>(x.upper_unchecked());
	if (!std::isfinite(lower) || !std::isfinite(upper)) {
		return true;
	}

	auto const margin = periodic_reduction_margin(x);
	if (period <= 2.0L * margin) {
		return true;
	}

	auto const first_index = std::ceil((lower - margin - phase) / period);
	auto const last_index = std::floor((upper + margin - phase) / period);
	return first_index <= last_index;
}

template <interval_endpoint T>
[[nodiscard]] auto too_wide_for_periodic_reduction(interval<T> const& x,
                                                   long double period) -> bool {
	if (x.is_empty()) {
		return false;
	}
	if (!std::isfinite(x.lower_unchecked()) ||
	    !std::isfinite(x.upper_unchecked())) {
		return true;
	}

	auto const width = static_cast<long double>(x.upper_unchecked()) -
	                   static_cast<long double>(x.lower_unchecked());
	return period <= width + (2.0L * periodic_reduction_margin(x));
}

template <interval_endpoint T>
[[nodiscard]] auto tan_crosses_pole(interval<T> const& x) -> bool {
	if (x.is_empty()) {
		return false;
	}
	return too_wide_for_periodic_reduction(x, pi<long double>()) ||
	       contains_periodic_point(x, pi<long double>() / 2.0L,
	                               pi<long double>());
}

}  // namespace detail

template <detail::interval_endpoint T>
[[nodiscard]] auto abs(interval<T> const& x) -> interval<T> {
	if (x.is_empty()) {
		return interval<T>::empty();
	}

	if (T{0} <= x.lower_unchecked()) {
		return x;
	}

	if (x.upper_unchecked() <= T{0}) {
		return -x;
	}

	return {T{0}, std::max(-x.lower_unchecked(), x.upper_unchecked())};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto cbrt(interval<T> const& x) -> interval<T> {
	if (x.is_empty()) {
		return interval<T>::empty();
	}

	detail::require_upward_rounding();
	return {detail::next_down(detail::downward_cbrt(x.lower_unchecked())),
	        detail::next_up(std::cbrt(x.upper_unchecked()))};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto floor(interval<T> const& x) -> interval<T> {
	if (x.is_empty()) {
		return interval<T>::empty();
	}

	return {std::floor(x.lower_unchecked()), std::floor(x.upper_unchecked())};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto ceil(interval<T> const& x) -> interval<T> {
	if (x.is_empty()) {
		return interval<T>::empty();
	}

	return {std::ceil(x.lower_unchecked()), std::ceil(x.upper_unchecked())};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto round(interval<T> const& x) -> interval<T> {
	if (x.is_empty()) {
		return interval<T>::empty();
	}

	return {std::round(x.lower_unchecked()), std::round(x.upper_unchecked())};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto frac(interval<T> const& x) -> interval<T> {
	if (x.is_empty()) {
		return interval<T>::empty();
	}

	auto const unit = T{1};
	auto const lower = x.lower_unchecked();
	auto const upper = x.upper_unchecked();
	auto const lower_floor = std::floor(lower);
	auto const upper_floor = std::floor(upper);
	auto const first_integer = std::ceil(lower);
	if (unit <= upper - lower ||
	    (lower <= first_integer && first_integer <= upper) ||
	    lower_floor != upper_floor) {
		return {T{0}, unit};
	}

	detail::require_upward_rounding();
	return {detail::downward_difference(lower, lower_floor), upper - lower_floor};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto sqrt(interval<T> const& x) -> interval<T> {
	if (x.is_empty() || x.upper_unchecked() < T{0}) {
		return interval<T>::empty();
	}

	detail::require_upward_rounding();

	auto const lower_bound = x.lower_unchecked() <= T{0}
	                             ? T{0}
	                             : detail::downward_sqrt(x.lower_unchecked());
	return {lower_bound, std::sqrt(x.upper_unchecked())};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto exp(interval<T> const& x) -> interval<T> {
	if (x.is_empty()) {
		return interval<T>::empty();
	}

	detail::require_upward_rounding();
	return {detail::downward_exp(x.lower_unchecked()),
	        std::exp(x.upper_unchecked())};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto log(interval<T> const& x) -> interval<T> {
	if (x.is_empty() || x.upper_unchecked() <= T{0}) {
		return interval<T>::empty();
	}

	detail::require_upward_rounding();

	auto const lower_bound = x.lower_unchecked() <= T{0}
	                             ? -std::numeric_limits<T>::infinity()
	                             : detail::downward_log(x.lower_unchecked());
	return {lower_bound, std::log(x.upper_unchecked())};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto asin(interval<T> const& x) -> interval<T> {
	if (x.is_empty() || x.upper_unchecked() < T{-1} ||
	    T{1} < x.lower_unchecked()) {
		return interval<T>::empty();
	}

	detail::require_upward_rounding();
	auto const lower = std::max(x.lower_unchecked(), T{-1});
	auto const upper = std::min(x.upper_unchecked(), T{1});
	auto const function = [](T value) { return std::asin(value); };
	return {detail::downward_libm(function, lower),
	        detail::upward_libm(function, upper)};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto acos(interval<T> const& x) -> interval<T> {
	if (x.is_empty() || x.upper_unchecked() < T{-1} ||
	    T{1} < x.lower_unchecked()) {
		return interval<T>::empty();
	}

	detail::require_upward_rounding();
	auto const lower = std::max(x.lower_unchecked(), T{-1});
	auto const upper = std::min(x.upper_unchecked(), T{1});
	auto const function = [](T value) { return std::acos(value); };
	return {detail::downward_libm(function, upper),
	        detail::upward_libm(function, lower)};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto atan(interval<T> const& x) -> interval<T> {
	if (x.is_empty()) {
		return interval<T>::empty();
	}

	detail::require_upward_rounding();
	auto const function = [](T value) { return std::atan(value); };
	return {detail::downward_libm(function, x.lower_unchecked()),
	        detail::upward_libm(function, x.upper_unchecked())};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto sin(interval<T> const& x) -> interval<T> {
	if (x.is_empty()) {
		return interval<T>::empty();
	}

	detail::require_upward_rounding();

	auto const two_pi = 2.0L * detail::pi<long double>();
	if (detail::too_wide_for_periodic_reduction(x, two_pi)) {
		return {T{-1}, T{1}};
	}

	auto const function = [](T value) { return std::sin(value); };
	auto lower = std::min(detail::downward_libm(function, x.lower_unchecked()),
	                      detail::downward_libm(function, x.upper_unchecked()));
	auto upper = std::max(detail::upward_libm(function, x.lower_unchecked()),
	                      detail::upward_libm(function, x.upper_unchecked()));

	if (detail::contains_periodic_point(x, detail::pi<long double>() / 2.0L,
	                                    two_pi)) {
		upper = T{1};
	}
	if (detail::contains_periodic_point(
					x, (3.0L * detail::pi<long double>()) / 2.0L, two_pi)) {
		lower = T{-1};
	}

	return {std::max(T{-1}, lower), std::min(T{1}, upper)};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto cos(interval<T> const& x) -> interval<T> {
	if (x.is_empty()) {
		return interval<T>::empty();
	}

	detail::require_upward_rounding();

	auto const two_pi = 2.0L * detail::pi<long double>();
	if (detail::too_wide_for_periodic_reduction(x, two_pi)) {
		return {T{-1}, T{1}};
	}

	auto const function = [](T value) { return std::cos(value); };
	auto lower = std::min(detail::downward_libm(function, x.lower_unchecked()),
	                      detail::downward_libm(function, x.upper_unchecked()));
	auto upper = std::max(detail::upward_libm(function, x.lower_unchecked()),
	                      detail::upward_libm(function, x.upper_unchecked()));

	if (detail::contains_periodic_point(x, 0.0L, two_pi)) {
		upper = T{1};
	}
	if (detail::contains_periodic_point(x, detail::pi<long double>(), two_pi)) {
		lower = T{-1};
	}

	return {std::max(T{-1}, lower), std::min(T{1}, upper)};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto tan(interval<T> const& x) -> interval<T> {
	if (x.is_empty()) {
		return interval<T>::empty();
	}

	detail::require_upward_rounding();

	if (detail::tan_crosses_pole(x)) {
		auto const infinity = std::numeric_limits<T>::infinity();
		return {-infinity, infinity};
	}

	auto const function = [](T value) { return std::tan(value); };
	return {detail::downward_libm(function, x.lower_unchecked()),
	        detail::upward_libm(function, x.upper_unchecked())};
}

}  // namespace quest_qsvt::intervals

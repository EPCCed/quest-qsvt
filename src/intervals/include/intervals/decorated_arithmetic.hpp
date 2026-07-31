#pragma once

#include <intervals/arithmetic.hpp>
#include <intervals/decorated.hpp>
#include <intervals/set_ops.hpp>

#include <limits>

namespace quest_qsvt::intervals {

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto operator+(decorated_interval<T> const& x)
		-> decorated_interval<T> {
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}
	return {+x.bare(), x.decoration_value()};
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto operator-(decorated_interval<T> const& x)
		-> decorated_interval<T> {
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}
	return {-x.bare(), x.decoration_value()};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto operator+(decorated_interval<T> const& lhs,
                             decorated_interval<T> const& rhs)
		-> decorated_interval<T> {
	if (lhs.is_nai() || rhs.is_nai()) {
		return decorated_interval<T>::nai();
	}

	auto const propagated = min_decoration(
			min_decoration(lhs.decoration_value(), rhs.decoration_value()),
			decoration::com);
	return {lhs.bare() + rhs.bare(), propagated};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto operator-(decorated_interval<T> const& lhs,
                             decorated_interval<T> const& rhs)
		-> decorated_interval<T> {
	if (lhs.is_nai() || rhs.is_nai()) {
		return decorated_interval<T>::nai();
	}

	auto const propagated = min_decoration(
			min_decoration(lhs.decoration_value(), rhs.decoration_value()),
			decoration::com);
	return {lhs.bare() - rhs.bare(), propagated};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto operator*(decorated_interval<T> const& lhs,
                             decorated_interval<T> const& rhs)
		-> decorated_interval<T> {
	if (lhs.is_nai() || rhs.is_nai()) {
		return decorated_interval<T>::nai();
	}

	auto const propagated = min_decoration(
			min_decoration(lhs.decoration_value(), rhs.decoration_value()),
			decoration::com);
	return {lhs.bare() * rhs.bare(), propagated};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto operator/(decorated_interval<T> const& lhs,
                             decorated_interval<T> const& rhs)
		-> decorated_interval<T> {
	if (lhs.is_nai() || rhs.is_nai()) {
		return decorated_interval<T>::nai();
	}

	if (!lhs.bare().is_empty() && zero_in(rhs.bare())) {
		auto const infinity = std::numeric_limits<T>::infinity();
		auto const propagated = min_decoration(
				min_decoration(lhs.decoration_value(), rhs.decoration_value()),
				decoration::trv);
		return {interval<T>{-infinity, infinity}, propagated};
	}

	auto const operation_decoration = decoration::com;
	auto const propagated = min_decoration(
			min_decoration(lhs.decoration_value(), rhs.decoration_value()),
			operation_decoration);
	return {lhs.bare() / rhs.bare(), propagated};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto reciprocal(decorated_interval<T> const& x)
		-> decorated_interval<T> {
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}

	auto const operation_decoration = !x.bare().is_empty() && zero_in(x.bare())
	                                      ? decoration::trv
	                                      : decoration::com;
	auto const propagated =
			min_decoration(x.decoration_value(), operation_decoration);
	return {reciprocal(x.bare()), propagated};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto square(decorated_interval<T> const& x)
		-> decorated_interval<T> {
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}

	return {square(x.bare()),
	        min_decoration(x.decoration_value(), decoration::com)};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto cube(decorated_interval<T> const& x)
		-> decorated_interval<T> {
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}

	return {cube(x.bare()),
	        min_decoration(x.decoration_value(), decoration::com)};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto pow(decorated_interval<T> const& x, int exponent)
		-> decorated_interval<T> {
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}

	auto const operation_decoration =
			exponent < 0 && !x.bare().is_empty() && zero_in(x.bare())
					? decoration::trv
					: decoration::com;
	auto const propagated =
			min_decoration(x.decoration_value(), operation_decoration);
	return {pow(x.bare(), exponent), propagated};
}

}  // namespace quest_qsvt::intervals

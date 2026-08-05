#pragma once

#include <intervals/decorated_arithmetic.hpp>
#include <intervals/math.hpp>

namespace quest_qsvt::intervals {

template <detail::interval_endpoint T>
[[nodiscard]] auto abs(decorated_interval<T> const& x)
		-> decorated_interval<T> {
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}

	return {abs(x.bare()), x.decoration_value()};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto cbrt(decorated_interval<T> const& x)
		-> decorated_interval<T> {
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}

	return {cbrt(x.bare()), x.decoration_value()};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto floor(decorated_interval<T> const& x)
		-> decorated_interval<T> {
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}

	return {floor(x.bare()), x.decoration_value()};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto ceil(decorated_interval<T> const& x)
		-> decorated_interval<T> {
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}

	return {ceil(x.bare()), x.decoration_value()};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto round(decorated_interval<T> const& x)
		-> decorated_interval<T> {
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}

	return {round(x.bare()), x.decoration_value()};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto frac(decorated_interval<T> const& x)
		-> decorated_interval<T> {
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}

	return {frac(x.bare()), x.decoration_value()};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto sqrt(decorated_interval<T> const& x)
		-> decorated_interval<T> {
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}

	auto const operation_decoration =
			!x.bare().is_empty() && x.bare().lower_unchecked() < T{0}
					? decoration::trv
					: decoration::com;
	return {sqrt(x.bare()),
	        min_decoration(x.decoration_value(), operation_decoration)};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto exp(decorated_interval<T> const& x)
		-> decorated_interval<T> {
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}

	return {exp(x.bare()), x.decoration_value()};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto log(decorated_interval<T> const& x)
		-> decorated_interval<T> {
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}

	auto const operation_decoration =
			!x.bare().is_empty() && x.bare().lower_unchecked() <= T{0}
					? decoration::trv
					: decoration::com;
	return {log(x.bare()),
	        min_decoration(x.decoration_value(), operation_decoration)};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto asin(decorated_interval<T> const& x)
		-> decorated_interval<T> {
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}

	auto const operation_decoration =
			!x.bare().is_empty() && (x.bare().lower_unchecked() < T{-1} ||
	                             T{1} < x.bare().upper_unchecked())
					? decoration::trv
					: decoration::com;
	return {asin(x.bare()),
	        min_decoration(x.decoration_value(), operation_decoration)};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto acos(decorated_interval<T> const& x)
		-> decorated_interval<T> {
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}

	auto const operation_decoration =
			!x.bare().is_empty() && (x.bare().lower_unchecked() < T{-1} ||
	                             T{1} < x.bare().upper_unchecked())
					? decoration::trv
					: decoration::com;
	return {acos(x.bare()),
	        min_decoration(x.decoration_value(), operation_decoration)};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto atan(decorated_interval<T> const& x)
		-> decorated_interval<T> {
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}

	return {atan(x.bare()), x.decoration_value()};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto sin(decorated_interval<T> const& x)
		-> decorated_interval<T> {
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}

	return {sin(x.bare()), x.decoration_value()};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto cos(decorated_interval<T> const& x)
		-> decorated_interval<T> {
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}

	return {cos(x.bare()), x.decoration_value()};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto tan(decorated_interval<T> const& x)
		-> decorated_interval<T> {
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}

	auto const operation_decoration =
			detail::tan_crosses_pole(x.bare()) ? decoration::trv : decoration::com;
	return {tan(x.bare()),
	        min_decoration(x.decoration_value(), operation_decoration)};
}

}  // namespace quest_qsvt::intervals

module;

#include <algorithm>
#include <cmath>
#include <limits>

export module intervals:rounded_arithemtic;
import :traits;

export namespace quest_qsvt::intervals::detail {

template <interval_endpoint T>
[[nodiscard]] auto upward_product(T lhs, T rhs) -> T
{
	if (lhs == T{0} || rhs == T{0}) {
		return T{0};
	}
	return lhs * rhs;
}

template <interval_endpoint T>
[[nodiscard]] auto downward_sum(T lhs, T rhs) -> T
{
	return -((-lhs) + (-rhs));
}

template <interval_endpoint T>
[[nodiscard]] auto downward_difference(T lhs, T rhs) -> T
{
	return -((-lhs) + rhs);
}

template <interval_endpoint T>
[[nodiscard]] auto downward_product(T lhs, T rhs) -> T
{
	if (lhs == T{0} || rhs == T{0}) {
		return T{0};
	}
	return -upward_product(-lhs, rhs);
}

template <interval_endpoint T>
[[nodiscard]] auto downward_quotient(T lhs, T rhs) -> T
{
	return -((-lhs) / rhs);
}

template <interval_endpoint T>
[[nodiscard]] auto downward_sqrt(T value) -> T
{
	if (value == T{0} || std::isinf(value)) {
		return value;
	}

	auto const reciprocal = T{1} / value;
	if (reciprocal == T{0}) {
		return std::nextafter(std::sqrt(value), -std::numeric_limits<T>::infinity());
	}

	return downward_quotient(T{1}, std::sqrt(reciprocal));
}

template <interval_endpoint T>
[[nodiscard]] auto downward_cbrt(T value) -> T
{
	if (value == T{0} || std::isinf(value)) {
		return value;
	}

	return -std::cbrt(-value);
}

template <interval_endpoint T>
[[nodiscard]] auto downward_exp(T value) -> T
{
	auto const reciprocal_exp = std::exp(-value);
	if (reciprocal_exp == T{0}) {
		return std::nextafter(std::exp(value), -std::numeric_limits<T>::infinity());
	}

	return downward_quotient(T{1}, reciprocal_exp);
}

template <interval_endpoint T>
[[nodiscard]] auto downward_log(T value) -> T
{
	if (std::isinf(value)) {
		return value;
	}

	auto const reciprocal = T{1} / value;
	if (reciprocal == T{0}) {
		return std::nextafter(std::log(value), -std::numeric_limits<T>::infinity());
	}

	return -std::log(reciprocal);
}

template <interval_endpoint T>
[[nodiscard]] auto min4(T a, T b, T c, T d) -> T
{
	return std::min(std::min(a, b), std::min(c, d));
}

template <interval_endpoint T>
[[nodiscard]] auto max4(T a, T b, T c, T d) -> T
{
	return std::max(std::max(a, b), std::max(c, d));
}

} // namespace quest_qsvt::intervals::detail

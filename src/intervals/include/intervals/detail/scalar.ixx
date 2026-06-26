module;

#include <memory>
#include <cmath>
#include <concepts>
#include <limits>
#include <type_traits>

#include <boost/multiprecision/fwd.hpp>

export module intervals:scalar;
import :core;

export namespace quest_qsvt::intervals::detail {

template <typename U, typename T>
concept interval_scalar_for =
	production_scalar_operand<U> && std::convertible_to<U, T> && common_interval_endpoint<U, T>;

template <typename U, typename T>
inline constexpr bool scalar_conversion_is_always_exact =
	std::same_as<std::remove_cvref_t<U>, T> ||
	(std::integral<std::remove_cvref_t<U>> &&
	 std::numeric_limits<std::remove_cvref_t<U>>::digits <= std::numeric_limits<T>::digits) ||
	(std::floating_point<std::remove_cvref_t<U>> &&
	 std::numeric_limits<std::remove_cvref_t<U>>::digits <= std::numeric_limits<T>::digits &&
	 std::numeric_limits<std::remove_cvref_t<U>>::max_exponent <=
		 std::numeric_limits<T>::max_exponent);

template <interval_endpoint T, typename U>
	requires interval_scalar_for<U, T>
[[nodiscard]] auto scalar_interval(U const& value) -> interval<T>
{
	using scalar_type = std::remove_cvref_t<U>;

	if constexpr (scalar_conversion_is_always_exact<U, T>) {
		return interval<T>::point(static_cast<T>(value));
	} else {
		auto const rounded = static_cast<T>(value);
		if constexpr (std::floating_point<scalar_type>) {
			if (std::isnan(value)) {
				return interval<T>::empty();
			}
			if (static_cast<scalar_type>(rounded) == value) {
				return interval<T>::point(rounded);
			}
		}
		if (std::isnan(rounded)) {
			return interval<T>::empty();
		}

		auto constexpr negative_infinity = -std::numeric_limits<T>::infinity();
		auto constexpr positive_infinity = std::numeric_limits<T>::infinity();
		return {std::nextafter(rounded, negative_infinity),
				std::nextafter(rounded, positive_infinity)};
	}
}

template <interval_endpoint To, interval_endpoint From>
	requires std::convertible_to<From, To>
[[nodiscard]] constexpr auto convert_interval(interval<From> const& value) -> interval<To>
{
	if (value.is_empty()) {
		return interval<To>::empty();
	}

	return {static_cast<To>(value.lower_unchecked()), static_cast<To>(value.upper_unchecked())};
}

} // namespace quest_qsvt::intervals::detail

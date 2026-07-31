#pragma once

#include <intervals/core.hpp>
#include <intervals/set.hpp>

#include <array>
#include <cmath>
#include <concepts>
#include <optional>
#include <type_traits>

namespace quest_qsvt::intervals {

enum class sign { negative, zero, positive };

template <>
struct finite_set_traits<sign> {
	inline static constexpr auto values =
			std::array{sign::negative, sign::zero, sign::positive};
};

using sign_set = set<sign>;

namespace detail {

template <typename T>
concept arithmetic_scalar =
		scalar_operand<T> && requires(std::remove_cv_t<T> value) {
			{ value < std::remove_cv_t<T>{0} } -> std::convertible_to<bool>;
			{ std::remove_cv_t<T>{0} < value } -> std::convertible_to<bool>;
		};

}  // namespace detail

[[nodiscard]] constexpr auto operator+(sign value) -> sign {
	return value;
}

[[nodiscard]] constexpr auto operator-(sign value) -> sign {
	switch (value) {
		case sign::negative:
			return sign::positive;
		case sign::zero:
			return sign::zero;
		case sign::positive:
			return sign::negative;
	}
	return sign::zero;
}

[[nodiscard]] constexpr auto operator*(sign lhs, sign rhs) -> sign {
	if (lhs == sign::zero || rhs == sign::zero) {
		return sign::zero;
	}
	if (lhs == rhs) {
		return sign::positive;
	}
	return sign::negative;
}

template <detail::arithmetic_scalar T>
[[nodiscard]] constexpr auto sgn(T value) -> std::optional<sign> {
	if constexpr (std::floating_point<T>) {
		if (std::isnan(value)) {
			return std::nullopt;
		}
	}

	if (value < T{0}) {
		return sign::negative;
	}
	if (T{0} < value) {
		return sign::positive;
	}
	return sign::zero;
}

template <detail::arithmetic_scalar T>
[[nodiscard]] constexpr auto operator*(sign lhs, T rhs) -> std::optional<sign> {
	auto const rhs_sign = sgn(rhs);
	if (!rhs_sign) {
		return std::nullopt;
	}
	return lhs * *rhs_sign;
}

template <detail::arithmetic_scalar T>
[[nodiscard]] constexpr auto operator*(T lhs, sign rhs) -> std::optional<sign> {
	return rhs * lhs;
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto sgn(interval<T> const& value) -> sign_set {
	if (value.is_empty()) {
		return {};
	}

	auto bits = sign_set::bits_type{0};
	if (value.lower_unchecked() < T{0}) {
		bits |= sign_set{sign::negative}.to_bits();
	}
	if (value.contains(T{0})) {
		bits |= sign_set{sign::zero}.to_bits();
	}
	if (T{0} < value.upper_unchecked()) {
		bits |= sign_set{sign::positive}.to_bits();
	}
	return sign_set::from_bits(bits);
}

}  // namespace quest_qsvt::intervals

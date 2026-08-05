#pragma once

#include <intervals/set.hpp>

#include <type_traits>

namespace quest_qsvt::intervals {

[[nodiscard]] constexpr auto possibly(bool value) -> bool {
	return value;
}

[[nodiscard]] constexpr auto possibly_not(bool value) -> bool {
	return !value;
}

[[nodiscard]] constexpr auto always(bool value) -> bool {
	return value;
}

[[nodiscard]] constexpr auto never(bool value) -> bool {
	return !value;
}

[[nodiscard]] constexpr auto contingent(bool) -> bool {
	return false;
}

[[nodiscard]] constexpr auto vacuous(bool) -> bool {
	return false;
}

[[nodiscard]] constexpr auto possibly(set<bool> value) -> bool {
	return value.contains(true);
}

[[nodiscard]] constexpr auto possibly_not(set<bool> value) -> bool {
	return value.contains(false);
}

[[nodiscard]] constexpr auto always(set<bool> value) -> bool {
	return value.contains(true) && !value.contains(false);
}

[[nodiscard]] constexpr auto never(set<bool> value) -> bool {
	return value.contains(false) && !value.contains(true);
}

[[nodiscard]] constexpr auto contingent(set<bool> value) -> bool {
	return value.contains(false) && value.contains(true);
}

[[nodiscard]] constexpr auto vacuous(set<bool> value) -> bool {
	return value.empty();
}

[[nodiscard]] constexpr auto operator!(set<bool> value) -> set<bool> {
	auto result_bits = set<bool>::bits_type{0};
	if (value.contains(false)) {
		result_bits |= detail::finite_set_bit(true);
	}
	if (value.contains(true)) {
		result_bits |= detail::finite_set_bit(false);
	}
	return set<bool>::from_bits(result_bits);
}

namespace detail {

template <typename Operation>
[[nodiscard]] constexpr auto combine_bool_sets(set<bool> lhs,
                                               set<bool> rhs,
                                               Operation operation)
		-> set<bool> {
	auto result_bits = set<bool>::bits_type{0};
	for (auto const left : finite_set_values<bool>) {
		if (!lhs.contains(left)) {
			continue;
		}
		for (auto const right : finite_set_values<bool>) {
			if (rhs.contains(right)) {
				result_bits |= finite_set_bit(operation(left, right));
			}
		}
	}
	return set<bool>::from_bits(result_bits);
}

}  // namespace detail

[[nodiscard]] constexpr auto operator&(set<bool> lhs, set<bool> rhs)
		-> set<bool> {
	return detail::combine_bool_sets(
			lhs, rhs, [](bool left, bool right) { return left && right; });
}

[[nodiscard]] constexpr auto operator&(bool lhs, set<bool> rhs) -> set<bool> {
	return set<bool>{lhs} & rhs;
}

[[nodiscard]] constexpr auto operator&(set<bool> lhs, bool rhs) -> set<bool> {
	return lhs & set<bool>{rhs};
}

[[nodiscard]] constexpr auto operator|(set<bool> lhs, set<bool> rhs)
		-> set<bool> {
	return detail::combine_bool_sets(
			lhs, rhs, [](bool left, bool right) { return left || right; });
}

[[nodiscard]] constexpr auto operator|(bool lhs, set<bool> rhs) -> set<bool> {
	return set<bool>{lhs} | rhs;
}

[[nodiscard]] constexpr auto operator|(set<bool> lhs, bool rhs) -> set<bool> {
	return lhs | set<bool>{rhs};
}

[[nodiscard]] constexpr auto operator^(set<bool> lhs, set<bool> rhs)
		-> set<bool> {
	return detail::combine_bool_sets(
			lhs, rhs, [](bool left, bool right) { return left != right; });
}

[[nodiscard]] constexpr auto operator^(bool lhs, set<bool> rhs) -> set<bool> {
	return set<bool>{lhs} ^ rhs;
}

[[nodiscard]] constexpr auto operator^(set<bool> lhs, bool rhs) -> set<bool> {
	return lhs ^ set<bool>{rhs};
}

template <typename T>
[[nodiscard]] constexpr auto if_else(set<bool> condition,
                                     set<T> when_true,
                                     set<T> when_false) -> set<T> {
	auto result_bits = typename set<T>::bits_type{0};
	if (condition.contains(true)) {
		result_bits |= when_true.to_bits();
	}
	if (condition.contains(false)) {
		result_bits |= when_false.to_bits();
	}
	return set<T>::from_bits(result_bits);
}

template <typename T>
[[nodiscard]] constexpr auto if_else(bool condition,
                                     set<T> when_true,
                                     set<T> when_false) -> set<T> {
	return condition ? when_true : when_false;
}

template <typename T>
[[nodiscard]] constexpr auto if_else(set<bool> condition,
                                     T when_true,
                                     set<T> when_false) -> set<T> {
	return if_else(condition, set<T>{when_true}, when_false);
}

template <typename T>
[[nodiscard]] constexpr auto if_else(set<bool> condition,
                                     set<T> when_true,
                                     T when_false) -> set<T> {
	return if_else(condition, when_true, set<T>{when_false});
}

template <typename T>
[[nodiscard]] constexpr auto if_else(set<bool> condition,
                                     T when_true,
                                     T when_false) -> set<T> {
	return if_else(condition, set<T>{when_true}, set<T>{when_false});
}

template <typename T>
[[nodiscard]] constexpr auto if_else(bool condition,
                                     T when_true,
                                     set<T> when_false) -> set<T> {
	return if_else(condition, set<T>{when_true}, when_false);
}

template <typename T>
[[nodiscard]] constexpr auto if_else(bool condition,
                                     set<T> when_true,
                                     T when_false) -> set<T> {
	return if_else(condition, when_true, set<T>{when_false});
}

template <typename T>
[[nodiscard]] constexpr auto if_else(bool condition, T when_true, T when_false)
		-> set<T> {
	return set<T>{condition ? when_true : when_false};
}

}  // namespace quest_qsvt::intervals

#pragma once

#include <array>
#include <cassert>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <tuple>
#include <type_traits>

namespace quest_qsvt::intervals {

template <typename T>
struct finite_set_traits;

template <>
struct finite_set_traits<bool> {
	inline static constexpr auto values = std::array{false, true};
};

namespace detail {

template <typename T>
inline constexpr auto finite_set_values = finite_set_traits<T>::values;

template <typename T>
inline constexpr auto finite_set_size =
		std::tuple_size_v<std::remove_cvref_t<decltype(finite_set_values<T>)>>;

template <typename T>
[[nodiscard]] constexpr auto finite_set_domain_mask() -> std::uint64_t {
	static_assert(finite_set_size<T> <= 64U,
	              "finite set domains are limited to 64 values");
	if constexpr (finite_set_size<T> == 64U) {
		return ~std::uint64_t{0};
	} else {
		return (std::uint64_t{1} << finite_set_size<T>)-std::uint64_t{1};
	}
}

template <typename T>
[[nodiscard]] constexpr auto finite_set_index(T value) -> std::size_t {
	for (std::size_t index = 0; index < finite_set_size<T>; ++index) {
		if (finite_set_values<T>[index] == value) {
			return index;
		}
	}
	return finite_set_size<T>;
}

template <typename T>
[[nodiscard]] constexpr auto finite_set_bit(T value) -> std::uint64_t {
	auto const index = finite_set_index(value);
	if (index == finite_set_size<T>) {
		return std::uint64_t{0};
	}
	return std::uint64_t{1} << index;
}

}  // namespace detail

template <typename T>
class set {
 public:
	using value_type = T;
	using bits_type = std::uint64_t;

	static constexpr auto domain_size = detail::finite_set_size<T>;

	static_assert(domain_size > 0U,
	              "finite set domains must contain at least one value");
	static_assert(domain_size <= 64U,
	              "finite set domains are limited to 64 values");

	constexpr set() = default;

	constexpr set(T value) : bits_{detail::finite_set_bit(value)} {}

	constexpr set(std::initializer_list<T> values) {
		for (auto const value : values) {
			bits_ |= detail::finite_set_bit(value);
		}
	}

	[[nodiscard]] static constexpr auto from_bits(bits_type bits) -> set {
		auto result = set{};
		result.bits_ = bits & detail::finite_set_domain_mask<T>();
		return result;
	}

	[[nodiscard]] constexpr auto to_bits() const -> bits_type { return bits_; }

	[[nodiscard]] constexpr auto empty() const -> bool {
		return bits_ == bits_type{0};
	}

	[[nodiscard]] constexpr auto assigned() const -> bool { return !empty(); }

	[[nodiscard]] constexpr auto singleton() const -> bool {
		return bits_ != bits_type{0} &&
		       (bits_ & (bits_ - bits_type{1})) == bits_type{0};
	}

	[[nodiscard]] constexpr auto contains(T value) const -> bool {
		return (bits_ & detail::finite_set_bit(value)) != bits_type{0};
	}

	[[nodiscard]] constexpr auto contains(set other) const -> bool {
		return (bits_ & other.bits_) == other.bits_;
	}

	[[nodiscard]] constexpr auto matches(T value) const -> bool {
		return contains(value);
	}

	[[nodiscard]] constexpr auto matches(set other) const -> bool {
		return (bits_ & other.bits_) != bits_type{0};
	}

	[[nodiscard]] constexpr auto value() const -> std::optional<T> {
		if (!singleton()) {
			return std::nullopt;
		}

		for (std::size_t index = 0; index < domain_size; ++index) {
			if ((bits_ & (bits_type{1} << index)) != bits_type{0}) {
				return detail::finite_set_values<T>[index];
			}
		}
		return std::nullopt;
	}

	constexpr auto assign(T value) -> void {
		bits_ = detail::finite_set_bit(value);
	}

	constexpr auto assign(set other) -> void { bits_ = other.bits_; }

	constexpr auto reset() -> void { bits_ = bits_type{0}; }

	constexpr auto reset(T value) -> void {
		bits_ &= ~detail::finite_set_bit(value);
	}

	constexpr auto reset(set other) -> void { bits_ &= ~other.bits_; }

	[[nodiscard]] friend constexpr auto operator==(set lhs, set rhs)
			-> set<bool> {
		auto can_equal = false;
		auto can_differ = false;

		for (std::size_t lhs_index = 0; lhs_index < domain_size; ++lhs_index) {
			auto const lhs_bit = bits_type{1} << lhs_index;
			if ((lhs.bits_ & lhs_bit) == bits_type{0}) {
				continue;
			}

			for (std::size_t rhs_index = 0; rhs_index < domain_size; ++rhs_index) {
				auto const rhs_bit = bits_type{1} << rhs_index;
				if ((rhs.bits_ & rhs_bit) == bits_type{0}) {
					continue;
				}

				if (detail::finite_set_values<T>[lhs_index] ==
				    detail::finite_set_values<T>[rhs_index]) {
					can_equal = true;
				} else {
					can_differ = true;
				}
			}
		}

		auto result_bits = set<bool>::bits_type{0};
		if (can_differ) {
			result_bits |= detail::finite_set_bit(false);
		}
		if (can_equal) {
			result_bits |= detail::finite_set_bit(true);
		}
		return set<bool>::from_bits(result_bits);
	}

	[[nodiscard]] friend constexpr auto operator!=(set lhs, set rhs)
			-> set<bool> {
		auto const equal = lhs == rhs;
		auto result_bits = set<bool>::bits_type{0};
		if (equal.contains(false)) {
			result_bits |= detail::finite_set_bit(true);
		}
		if (equal.contains(true)) {
			result_bits |= detail::finite_set_bit(false);
		}
		return set<bool>::from_bits(result_bits);
	}

 private:
	bits_type bits_{0};
};

}  // namespace quest_qsvt::intervals

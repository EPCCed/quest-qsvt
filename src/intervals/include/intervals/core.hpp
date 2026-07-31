#pragma once

#include <intervals/traits.hpp>

#include <cassert>
#include <numeric>

namespace quest_qsvt::intervals {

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

	constexpr interval(T value) : interval{value, value} {}

	constexpr interval(T lower, T upper) {
		if (lower <= upper) {
			lower_ = lower;
			upper_ = upper;
			empty_ = false;
		}
	}

	[[nodiscard]] static constexpr auto empty() -> interval { return {}; }

	[[nodiscard]] static constexpr auto point(T value) -> interval {
		return {value, value};
	}

	[[nodiscard]] static constexpr auto from_unordered_bounds(T a, T b)
			-> interval {
		if (b < a) {
			return {b, a};
		}
		return {a, b};
	}

	[[nodiscard]] constexpr auto lower() const -> T {
		assert(!is_empty());
		return lower_;
	}

	[[nodiscard]] constexpr auto upper() const -> T {
		assert(!is_empty());
		return upper_;
	}

	[[nodiscard]] constexpr auto lower_unchecked() const -> T { return lower_; }

	[[nodiscard]] constexpr auto upper_unchecked() const -> T { return upper_; }

	[[nodiscard]] constexpr auto is_empty() const -> bool { return empty_; }

	[[nodiscard]] constexpr auto width() const -> T {
		if (is_empty()) {
			return T{};
		}
		return upper_ - lower_;
	}

	[[nodiscard]] constexpr auto midpoint() const -> T {
		if (is_empty()) {
			return T{};
		}
		return std::midpoint(lower_, upper_);
	}

	[[nodiscard]] constexpr auto contains(T value) const -> bool {
		return !is_empty() && lower_ <= value && value <= upper_;
	}

	[[nodiscard]] constexpr auto contains(interval const& other) const -> bool {
		if (other.is_empty()) {
			return true;
		}
		return !is_empty() && lower_ <= other.lower_ && other.upper_ <= upper_;
	}

	[[nodiscard]] constexpr auto overlaps(interval const& other) const -> bool {
		return !is_empty() && !other.is_empty() && lower_ <= other.upper_ &&
		       other.lower_ <= upper_;
	}

	[[nodiscard]] constexpr auto singleton() const -> bool {
		return !is_empty() && lower_ == upper_;
	}

 private:
	T lower_{};
	T upper_{};
	bool empty_{true};
};

template <detail::interval_endpoint T, detail::interval_endpoint U>
	requires detail::common_interval_endpoint<T, U>
[[nodiscard]] constexpr auto same_interval(interval<T> const& a,
                                           interval<U> const& b) -> bool {
	if (a.is_empty() || b.is_empty()) {
		return a.is_empty() && b.is_empty();
	}

	using common_type = detail::common_endpoint_t<T, U>;
	return static_cast<common_type>(a.lower_unchecked()) ==
	           static_cast<common_type>(b.lower_unchecked()) &&
	       static_cast<common_type>(a.upper_unchecked()) ==
	           static_cast<common_type>(b.upper_unchecked());
}

}  // namespace quest_qsvt::intervals

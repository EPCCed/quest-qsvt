#pragma once

#include <algorithm>
#include <cassert>
#include <cmath>
#include <concepts>
#include <cstdint>
#include <exception>
#include <expected>
#include <fmt/format.h>
#include <limits>
#include <numeric>
#include <string_view>
#include <type_traits>
#include <utility>

namespace quest_qsvt::intervals {

namespace detail {

template <typename T>
struct endpoint_traits_impl {
	using endpoint_type = T;

	static constexpr bool is_supported = false;
	static constexpr bool supports_directed_rounding = false;
	static constexpr bool uses_fenv_rounding = false;
};

template <>
struct endpoint_traits_impl<float> {
	using endpoint_type = float;

	static constexpr bool is_supported = true;
	static constexpr bool supports_directed_rounding = true;
	static constexpr bool uses_fenv_rounding = true;
};

template <>
struct endpoint_traits_impl<double> {
	using endpoint_type = double;

	static constexpr bool is_supported = true;
	static constexpr bool supports_directed_rounding = true;
	static constexpr bool uses_fenv_rounding = true;
};

template <>
struct endpoint_traits_impl<long double> {
	using endpoint_type = long double;

	static constexpr bool is_supported = true;
	static constexpr bool supports_directed_rounding = true;
	static constexpr bool uses_fenv_rounding = true;
};

} // namespace detail

template <typename T>
struct endpoint_traits : detail::endpoint_traits_impl<std::remove_cvref_t<T>> {
	using endpoint_type = std::remove_cvref_t<T>;
};

template <typename T>
concept directed_rounding_endpoint = endpoint_traits<T>::supports_directed_rounding;

enum class rounding_error {
	current_mode_unavailable,
	set_upward_failed,
};

enum class decoration : std::uint8_t { ill, trv, def, dac, com };

[[nodiscard]] constexpr auto to_string(decoration value) noexcept -> std::string_view
{
	switch (value) {
	case decoration::ill:
		return "ill";
	case decoration::trv:
		return "trv";
	case decoration::def:
		return "def";
	case decoration::dac:
		return "dac";
	case decoration::com:
		return "com";
	}

	return "unknown decoration";
}

[[nodiscard]] constexpr auto is_valid_decoration(decoration value) noexcept -> bool
{
	return decoration::ill <= value && value <= decoration::com;
}

[[nodiscard]] constexpr auto min_decoration(decoration lhs, decoration rhs) noexcept -> decoration
{
	return lhs < rhs ? lhs : rhs;
}

[[nodiscard]] constexpr auto to_string(rounding_error error) noexcept -> std::string_view
{
	switch (error) {
	case rounding_error::current_mode_unavailable:
		return "current floating-point rounding mode is unavailable";
	case rounding_error::set_upward_failed:
		return "failed to set upward floating-point rounding mode";
	}

	return "unknown rounding error";
}

[[nodiscard]] auto rounding_mode_is_upward() noexcept -> bool;

class scoped_rounding {
public:
	[[nodiscard]] static auto create() -> std::expected<scoped_rounding, rounding_error>;

	~scoped_rounding() noexcept;

	scoped_rounding(scoped_rounding const&) = delete;
	auto operator=(scoped_rounding const&) -> scoped_rounding& = delete;

	scoped_rounding(scoped_rounding&& other) noexcept;
	auto operator=(scoped_rounding&& other) -> scoped_rounding& = delete;

	[[nodiscard]] auto previous_mode() const noexcept -> int;

private:
	explicit scoped_rounding(int previous_mode) noexcept;

	int previous_mode_{};
	bool active_{false};
};

namespace detail {

template <typename T>
concept interval_endpoint =
	directed_rounding_endpoint<T> && std::floating_point<std::remove_cv_t<T>> && std::regular<T> &&
	std::totally_ordered<T> &&
	requires(T lhs, T rhs) {
		T{0};
		T{2};
		{ lhs + rhs } -> std::convertible_to<T>;
		{ lhs - rhs } -> std::convertible_to<T>;
		{ lhs / T{2} } -> std::convertible_to<T>;
	};

inline auto require_upward_rounding() noexcept -> void
{
	if (!rounding_mode_is_upward()) {
		assert(false && "interval arithmetic requires FE_UPWARD");
		std::terminate();
	}
}

} // namespace detail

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

	constexpr interval(T lower, T upper)
	{
		if (lower <= upper) {
			lower_ = lower;
			upper_ = upper;
			empty_ = false;
		}
	}

	[[nodiscard]] static constexpr auto empty() -> interval
	{
		return {};
	}

	[[nodiscard]] static constexpr auto point(T value) -> interval
	{
		return {value, value};
	}

	[[nodiscard]] static constexpr auto from_unordered_bounds(T a, T b) -> interval
	{
		if (b < a) {
			return {b, a};
		}
		return {a, b};
	}

	[[nodiscard]] constexpr auto lower() const -> T
	{
		assert(!is_empty());
		return lower_;
	}

	[[nodiscard]] constexpr auto upper() const -> T
	{
		assert(!is_empty());
		return upper_;
	}

	[[nodiscard]] constexpr auto lower_unchecked() const -> T
	{
		return lower_;
	}

	[[nodiscard]] constexpr auto upper_unchecked() const -> T
	{
		return upper_;
	}

	[[nodiscard]] constexpr auto is_empty() const -> bool
	{
		return empty_;
	}

	[[nodiscard]] constexpr auto width() const -> T
	{
		if (is_empty()) {
			return T{};
		}
		return upper_ - lower_;
	}

	[[nodiscard]] constexpr auto midpoint() const -> T
	{
		if (is_empty()) {
			return T{};
		}
		return std::midpoint(lower_, upper_);
	}

	[[nodiscard]] constexpr auto contains(T value) const -> bool
	{
		return !is_empty() && lower_ <= value && value <= upper_;
	}

	[[nodiscard]] constexpr auto contains(interval const& other) const -> bool
	{
		if (other.is_empty()) {
			return true;
		}
		return !is_empty() && lower_ <= other.lower_ && other.upper_ <= upper_;
	}

	[[nodiscard]] constexpr auto overlaps(interval const& other) const -> bool
	{
		return !is_empty() && !other.is_empty() && lower_ <= other.upper_ && other.lower_ <= upper_;
	}

	[[nodiscard]] constexpr auto singleton() const -> bool
	{
		return !is_empty() && lower_ == upper_;
	}

	[[nodiscard]] constexpr auto operator==(interval const&) const -> bool = default;

private:
	T lower_{};
	T upper_{};
	bool empty_{true};
};

template <detail::interval_endpoint T>
class decorated_interval {
public:
	using value_type = T;
	using interval_type = interval<T>;

	constexpr decorated_interval() = default;

	constexpr explicit decorated_interval(interval_type bare)
		: decorated_interval{bare, decoration::com}
	{}

	constexpr decorated_interval(interval_type bare, decoration value)
		: bare_{bare}
		, decoration_{value}
	{
		canonicalize();
	}

	[[nodiscard]] static constexpr auto nai() -> decorated_interval
	{
		return {};
	}

	[[nodiscard]] constexpr auto bare() const -> interval_type const&
	{
		return bare_;
	}

	[[nodiscard]] constexpr auto decoration_value() const -> decoration
	{
		return decoration_;
	}

	[[nodiscard]] constexpr auto is_nai() const -> bool
	{
		return decoration_ == decoration::ill;
	}

	[[nodiscard]] constexpr auto is_empty() const -> bool
	{
		return bare_.is_empty();
	}

	[[nodiscard]] constexpr auto operator==(decorated_interval const&) const -> bool = default;

private:
	constexpr auto canonicalize() -> void
	{
		if (!is_valid_decoration(decoration_) || decoration_ == decoration::ill) {
			bare_ = interval_type::empty();
			decoration_ = decoration::ill;
			return;
		}

		if (bare_.is_empty()) {
			decoration_ = min_decoration(decoration_, decoration::trv);
		}
	}

	interval_type bare_{interval_type::empty()};
	decoration decoration_{decoration::ill};
};

namespace detail {

template <typename T>
struct is_interval : std::false_type {};

template <interval_endpoint T>
struct is_interval<interval<T>> : std::true_type {};

template <typename U, typename T>
concept interval_scalar_for =
	std::is_arithmetic_v<std::remove_cvref_t<U>> && std::convertible_to<U, T> &&
	!is_interval<std::remove_cvref_t<U>>::value;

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

} // namespace detail

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto lower(interval<T> const& x) -> T
{
	return x.lower();
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto upper(interval<T> const& x) -> T
{
	return x.upper();
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto width(interval<T> const& x) -> T
{
	return x.width();
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto midpoint(interval<T> const& x) -> T
{
	return x.midpoint();
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto contains(interval<T> const& x, T value) -> bool
{
	return x.contains(value);
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto zero_in(interval<T> const& x) -> bool
{
	return x.contains(T{0});
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto overlap(interval<T> const& a, interval<T> const& b) -> bool
{
	return a.overlaps(b);
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto hull(interval<T> const& a, interval<T> const& b) -> interval<T>
{
	if (a.is_empty()) {
		return b;
	}
	if (b.is_empty()) {
		return a;
	}

	auto const lower_bound =
		b.lower_unchecked() < a.lower_unchecked() ? b.lower_unchecked() : a.lower_unchecked();
	auto const upper_bound =
		a.upper_unchecked() < b.upper_unchecked() ? b.upper_unchecked() : a.upper_unchecked();
	return {lower_bound, upper_bound};
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto intersection(interval<T> const& a, interval<T> const& b) -> interval<T>
{
	if (a.is_empty() || b.is_empty()) {
		return interval<T>::empty();
	}

	auto const lower_bound =
		a.lower_unchecked() < b.lower_unchecked() ? b.lower_unchecked() : a.lower_unchecked();
	auto const upper_bound =
		a.upper_unchecked() < b.upper_unchecked() ? a.upper_unchecked() : b.upper_unchecked();
	return {lower_bound, upper_bound};
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto bisect(interval<T> const& x) -> std::pair<interval<T>, interval<T>>
{
	if (x.is_empty()) {
		return {interval<T>::empty(), interval<T>::empty()};
	}

	auto const split = x.midpoint();
	return {{x.lower_unchecked(), split}, {split, x.upper_unchecked()}};
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto operator+(interval<T> const& x) -> interval<T>
{
	return x;
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto operator-(interval<T> const& x) -> interval<T>
{
	if (x.is_empty()) {
		return interval<T>::empty();
	}
	return {-x.upper_unchecked(), -x.lower_unchecked()};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto operator+(interval<T> const& lhs, interval<T> const& rhs) -> interval<T>
{
	if (lhs.is_empty() || rhs.is_empty()) {
		return interval<T>::empty();
	}

	detail::require_upward_rounding();
	return {detail::downward_sum(lhs.lower_unchecked(), rhs.lower_unchecked()),
			lhs.upper_unchecked() + rhs.upper_unchecked()};
}

template <detail::interval_endpoint T, typename U>
	requires detail::interval_scalar_for<U, T>
[[nodiscard]] auto operator+(interval<T> const& lhs, U const& rhs) -> interval<T>
{
	return lhs + detail::scalar_interval<T>(rhs);
}

template <typename U, detail::interval_endpoint T>
	requires detail::interval_scalar_for<U, T>
[[nodiscard]] auto operator+(U const& lhs, interval<T> const& rhs) -> interval<T>
{
	return detail::scalar_interval<T>(lhs) + rhs;
}

template <detail::interval_endpoint T>
[[nodiscard]] auto operator-(interval<T> const& lhs, interval<T> const& rhs) -> interval<T>
{
	if (lhs.is_empty() || rhs.is_empty()) {
		return interval<T>::empty();
	}

	detail::require_upward_rounding();
	return {detail::downward_difference(lhs.lower_unchecked(), rhs.upper_unchecked()),
			lhs.upper_unchecked() - rhs.lower_unchecked()};
}

template <detail::interval_endpoint T, typename U>
	requires detail::interval_scalar_for<U, T>
[[nodiscard]] auto operator-(interval<T> const& lhs, U const& rhs) -> interval<T>
{
	return lhs - detail::scalar_interval<T>(rhs);
}

template <typename U, detail::interval_endpoint T>
	requires detail::interval_scalar_for<U, T>
[[nodiscard]] auto operator-(U const& lhs, interval<T> const& rhs) -> interval<T>
{
	return detail::scalar_interval<T>(lhs) - rhs;
}

template <detail::interval_endpoint T>
[[nodiscard]] auto operator*(interval<T> const& lhs, interval<T> const& rhs) -> interval<T>
{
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

	auto const upper_lower_lower = detail::upward_product(lhs.lower_unchecked(), rhs.lower_unchecked());
	auto const upper_lower_upper = detail::upward_product(lhs.lower_unchecked(), rhs.upper_unchecked());
	auto const upper_upper_lower = detail::upward_product(lhs.upper_unchecked(), rhs.lower_unchecked());
	auto const upper_upper_upper = detail::upward_product(lhs.upper_unchecked(), rhs.upper_unchecked());

	return {detail::min4(lower_lower, lower_upper, upper_lower, upper_upper),
			detail::max4(upper_lower_lower, upper_lower_upper, upper_upper_lower, upper_upper_upper)};
}

template <detail::interval_endpoint T, typename U>
	requires detail::interval_scalar_for<U, T>
[[nodiscard]] auto operator*(interval<T> const& lhs, U const& rhs) -> interval<T>
{
	return lhs * detail::scalar_interval<T>(rhs);
}

template <typename U, detail::interval_endpoint T>
	requires detail::interval_scalar_for<U, T>
[[nodiscard]] auto operator*(U const& lhs, interval<T> const& rhs) -> interval<T>
{
	return detail::scalar_interval<T>(lhs) * rhs;
}

template <detail::interval_endpoint T>
[[nodiscard]] auto operator/(interval<T> const& lhs, interval<T> const& rhs) -> interval<T>
{
	if (lhs.is_empty() || rhs.is_empty()) {
		return interval<T>::empty();
	}

	detail::require_upward_rounding();

	if (zero_in(rhs)) {
		auto const infinity = std::numeric_limits<T>::infinity();
		return {-infinity, infinity};
	}

	auto const reciprocal =
		interval<T>{detail::downward_quotient(T{1}, rhs.upper_unchecked()),
					T{1} / rhs.lower_unchecked()};
	return lhs * reciprocal;
}

template <detail::interval_endpoint T, typename U>
	requires detail::interval_scalar_for<U, T>
[[nodiscard]] auto operator/(interval<T> const& lhs, U const& rhs) -> interval<T>
{
	return lhs / detail::scalar_interval<T>(rhs);
}

template <typename U, detail::interval_endpoint T>
	requires detail::interval_scalar_for<U, T>
[[nodiscard]] auto operator/(U const& lhs, interval<T> const& rhs) -> interval<T>
{
	return detail::scalar_interval<T>(lhs) / rhs;
}

template <detail::interval_endpoint T>
[[nodiscard]] auto abs(interval<T> const& x) -> interval<T>
{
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
[[nodiscard]] auto sqrt(interval<T> const& x) -> interval<T>
{
	if (x.is_empty() || x.upper_unchecked() < T{0}) {
		return interval<T>::empty();
	}

	detail::require_upward_rounding();

	auto const lower_bound =
		x.lower_unchecked() <= T{0} ? T{0} : detail::downward_sqrt(x.lower_unchecked());
	return {lower_bound, std::sqrt(x.upper_unchecked())};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto exp(interval<T> const& x) -> interval<T>
{
	if (x.is_empty()) {
		return interval<T>::empty();
	}

	detail::require_upward_rounding();
	return {detail::downward_exp(x.lower_unchecked()), std::exp(x.upper_unchecked())};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto log(interval<T> const& x) -> interval<T>
{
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
[[nodiscard]] constexpr auto operator+(decorated_interval<T> const& x) -> decorated_interval<T>
{
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}
	return {+x.bare(), x.decoration_value()};
}

template <detail::interval_endpoint T>
[[nodiscard]] constexpr auto operator-(decorated_interval<T> const& x) -> decorated_interval<T>
{
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}
	return {-x.bare(), x.decoration_value()};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto operator+(decorated_interval<T> const& lhs,
							 decorated_interval<T> const& rhs) -> decorated_interval<T>
{
	if (lhs.is_nai() || rhs.is_nai()) {
		return decorated_interval<T>::nai();
	}

	auto const propagated =
		min_decoration(min_decoration(lhs.decoration_value(), rhs.decoration_value()), decoration::com);
	return {lhs.bare() + rhs.bare(), propagated};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto operator-(decorated_interval<T> const& lhs,
							 decorated_interval<T> const& rhs) -> decorated_interval<T>
{
	if (lhs.is_nai() || rhs.is_nai()) {
		return decorated_interval<T>::nai();
	}

	auto const propagated =
		min_decoration(min_decoration(lhs.decoration_value(), rhs.decoration_value()), decoration::com);
	return {lhs.bare() - rhs.bare(), propagated};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto operator*(decorated_interval<T> const& lhs,
							 decorated_interval<T> const& rhs) -> decorated_interval<T>
{
	if (lhs.is_nai() || rhs.is_nai()) {
		return decorated_interval<T>::nai();
	}

	auto const propagated =
		min_decoration(min_decoration(lhs.decoration_value(), rhs.decoration_value()), decoration::com);
	return {lhs.bare() * rhs.bare(), propagated};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto operator/(decorated_interval<T> const& lhs,
							 decorated_interval<T> const& rhs) -> decorated_interval<T>
{
	if (lhs.is_nai() || rhs.is_nai()) {
		return decorated_interval<T>::nai();
	}

	if (!lhs.bare().is_empty() && zero_in(rhs.bare())) {
		auto const infinity = std::numeric_limits<T>::infinity();
		auto const propagated =
			min_decoration(min_decoration(lhs.decoration_value(), rhs.decoration_value()), decoration::trv);
		return {interval<T>{-infinity, infinity}, propagated};
	}

	auto const operation_decoration = decoration::com;
	auto const propagated = min_decoration(
		min_decoration(lhs.decoration_value(), rhs.decoration_value()), operation_decoration);
	return {lhs.bare() / rhs.bare(), propagated};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto abs(decorated_interval<T> const& x) -> decorated_interval<T>
{
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}

	return {abs(x.bare()), x.decoration_value()};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto sqrt(decorated_interval<T> const& x) -> decorated_interval<T>
{
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}

	auto const operation_decoration =
		!x.bare().is_empty() && x.bare().lower_unchecked() < T{0} ? decoration::trv : decoration::com;
	return {sqrt(x.bare()), min_decoration(x.decoration_value(), operation_decoration)};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto exp(decorated_interval<T> const& x) -> decorated_interval<T>
{
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}

	return {exp(x.bare()), x.decoration_value()};
}

template <detail::interval_endpoint T>
[[nodiscard]] auto log(decorated_interval<T> const& x) -> decorated_interval<T>
{
	if (x.is_nai()) {
		return decorated_interval<T>::nai();
	}

	auto const operation_decoration =
		!x.bare().is_empty() && x.bare().lower_unchecked() <= T{0} ? decoration::trv : decoration::com;
	return {log(x.bare()), min_decoration(x.decoration_value(), operation_decoration)};
}

/**
 * @brief Version marker for the interval library.
 */
[[nodiscard]] constexpr auto version() noexcept -> std::string_view
{
	return "0.1.0";
}

} // namespace quest_qsvt::intervals

namespace fmt {

template <quest_qsvt::intervals::detail::interval_endpoint T>
struct formatter<quest_qsvt::intervals::interval<T>> {
	fmt::formatter<T> endpoint_formatter;

	constexpr auto parse(fmt::format_parse_context& ctx)
	{
		return endpoint_formatter.parse(ctx);
	}

	template <typename FormatContext>
	auto format(quest_qsvt::intervals::interval<T> const& x, FormatContext& ctx) const
	{
		if (x.is_empty()) {
			return fmt::format_to(ctx.out(), "empty");
		}

		auto out = fmt::format_to(ctx.out(), "[");
		ctx.advance_to(out);
		out = endpoint_formatter.format(x.lower_unchecked(), ctx);
		out = fmt::format_to(out, ", ");
		ctx.advance_to(out);
		out = endpoint_formatter.format(x.upper_unchecked(), ctx);
		return fmt::format_to(out, "]");
	}
};

template <quest_qsvt::intervals::detail::interval_endpoint T>
struct formatter<quest_qsvt::intervals::decorated_interval<T>> {
	fmt::formatter<quest_qsvt::intervals::interval<T>> bare_formatter;

	constexpr auto parse(fmt::format_parse_context& ctx)
	{
		return bare_formatter.parse(ctx);
	}

	template <typename FormatContext>
	auto format(quest_qsvt::intervals::decorated_interval<T> const& x, FormatContext& ctx) const
	{
		if (x.is_nai()) {
			return fmt::format_to(ctx.out(), "nai");
		}

		auto out = bare_formatter.format(x.bare(), ctx);
		return fmt::format_to(out, "_{}", quest_qsvt::intervals::to_string(x.decoration_value()));
	}
};

} // namespace fmt

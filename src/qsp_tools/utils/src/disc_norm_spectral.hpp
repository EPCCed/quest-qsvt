#pragma once

#include <algorithm>
#include <bit>
#include <cfenv>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <memory>
#include <new>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

#include <boost/multiprecision/cpp_int.hpp>

#include "polynomial/disc_norm.hpp"

namespace qsp_tools::polynomial::detail::spectral {

enum class Failure : std::uint8_t {
	InvalidGridSize,
	InvalidSupport,
	NonFiniteCoefficient,
	DirectedRoundingFailure,
	OutwardArithmeticFailure,
	ResourceOverflow,
	AllocationFailure,
	MemoryLimit,
	GridLimit,
	WorkLimit
};

struct Limits {
	std::size_t maximum_grid_size{std::numeric_limits<std::size_t>::max()};
	std::size_t maximum_work_units{std::numeric_limits<std::size_t>::max()};
	std::size_t maximum_workspace_bytes{std::numeric_limits<std::size_t>::max()};
};

struct Accounting {
	// Logical structural work: one fused validation/materialization per retained
	// coefficient, one constructed twiddle, and one butterfly in either FFT lane.
	std::size_t coefficient_preparations{};
	std::size_t fft_twiddles{};
	std::size_t fft_butterflies{};
	std::size_t total_work_units{};
	std::size_t prepared_coefficient_bytes{};
	std::size_t fft_buffer_bytes{};
	std::size_t twiddle_table_bytes{};
	std::size_t logical_workspace_peak_bytes{};

	friend constexpr auto operator==(Accounting const&, Accounting const&)
			-> bool = default;
};

namespace implementation {

/**
 * Exact-capacity contiguous storage for resource-certified kernels.
 *
 * `std::vector::reserve(n)` may retain or choose a capacity larger than `n`.
 * That is useful generally, but it cannot back a proof that a configured byte
 * cap admits every live element slot. This owner allocates storage for exactly
 * the requested number of `T` objects, constructs only its logical prefix, and
 * excludes only allocator metadata from the public logical-byte evidence.
 */
template <typename T>
class ExactBuffer final {
 public:
	ExactBuffer(ExactBuffer const&) = delete;
	auto operator=(ExactBuffer const&) -> ExactBuffer& = delete;

	ExactBuffer(ExactBuffer&& other) noexcept
			: data_{std::exchange(other.data_, nullptr)},
				size_{std::exchange(other.size_, 0)},
				capacity_{std::exchange(other.capacity_, 0)} {}

	auto operator=(ExactBuffer&& other) noexcept -> ExactBuffer& {
		if (this != &other) {
			reset();
			data_ = std::exchange(other.data_, nullptr);
			size_ = std::exchange(other.size_, 0);
			capacity_ = std::exchange(other.capacity_, 0);
		}
		return *this;
	}

	~ExactBuffer() { reset(); }

	[[nodiscard]] static auto create(std::size_t capacity)
			-> std::expected<ExactBuffer, Failure> {
		using Traits = std::allocator_traits<std::allocator<T>>;
		auto allocator = std::allocator<T>{};
		if (capacity > Traits::max_size(allocator)) {
			return std::unexpected(Failure::ResourceOverflow);
		}
		try {
			return ExactBuffer{
					capacity == 0 ? nullptr : Traits::allocate(allocator, capacity),
					capacity};
		} catch (std::bad_array_new_length const&) {
			return std::unexpected(Failure::ResourceOverflow);
		} catch (std::bad_alloc const&) {
			return std::unexpected(Failure::AllocationFailure);
		}
	}

	[[nodiscard]] static auto maximum_size() noexcept -> std::size_t {
		auto allocator = std::allocator<T>{};
		return std::allocator_traits<std::allocator<T>>::max_size(allocator);
	}

	[[nodiscard]] static auto filled(std::size_t count, T const& value)
			-> std::expected<ExactBuffer, Failure> {
		auto result = create(count);
		if (!result) {
			return std::unexpected(result.error());
		}
		for (auto index = std::size_t{}; index < count; ++index) {
			auto inserted = result->emplace_back(value);
			if (!inserted) {
				return std::unexpected(inserted.error());
			}
		}
		return result;
	}

	template <typename... Args>
	// Used only after an exact-capacity transition has been admitted and all
	// potentially failing child construction has completed.
		requires std::is_nothrow_constructible_v<T, Args...>
	auto emplace_back_unchecked(Args&&... args) noexcept -> T& {
		std::construct_at(data_ + size_, std::forward<Args>(args)...);
		return data_[size_++];
	}

	template <typename... Args>
	// Used by deterministic indexed task batches. Every index is owned by one
	// task, and the logical size remains zero until the serial join validates
	// that every slot was constructed successfully.
		requires std::is_nothrow_constructible_v<T, Args...>
	auto construct_at_index_unchecked(std::size_t index, Args&&... args) noexcept
			-> T& {
		std::construct_at(data_ + index, std::forward<Args>(args)...);
		return data_[index];
	}

	// Paired cleanup for a failed indexed task batch while logical size is zero.
	auto destroy_at_index_unchecked(std::size_t index) noexcept -> void {
		std::destroy_at(data_ + index);
	}

	// Called only after the serial join proves all exact-capacity slots live.
	auto assume_fully_constructed_unchecked() noexcept -> void {
		size_ = capacity_;
	}

	[[nodiscard]] static auto copy_with_capacity(std::span<T const> source,
	                                             std::size_t capacity)
			-> std::expected<ExactBuffer, Failure> {
		if (source.size() > capacity) {
			return std::unexpected(Failure::ResourceOverflow);
		}
		auto result = create(capacity);
		if (!result) {
			return std::unexpected(result.error());
		}
		for (auto const& value : source) {
			auto inserted = result->emplace_back(value);
			if (!inserted) {
				return std::unexpected(inserted.error());
			}
		}
		return result;
	}

	template <typename... Args>
	[[nodiscard]] auto emplace_back(Args&&... args)
			-> std::expected<void, Failure> {
		if (size_ == capacity_) {
			return std::unexpected(Failure::ResourceOverflow);
		}
		try {
			std::construct_at(data_ + size_, std::forward<Args>(args)...);
			++size_;
			return {};
		} catch (std::bad_array_new_length const&) {
			return std::unexpected(Failure::ResourceOverflow);
		} catch (std::bad_alloc const&) {
			return std::unexpected(Failure::AllocationFailure);
		}
	}

	auto pop_back() noexcept -> void {
		--size_;
		std::destroy_at(data_ + size_);
	}

	[[nodiscard]] auto data() noexcept -> T* { return data_; }
	[[nodiscard]] auto data() const noexcept -> T const* { return data_; }
	[[nodiscard]] auto begin() noexcept -> T* { return data_; }
	[[nodiscard]] auto begin() const noexcept -> T const* { return data_; }
	[[nodiscard]] auto end() noexcept -> T* {
		return data_ == nullptr ? nullptr : data_ + size_;
	}
	[[nodiscard]] auto end() const noexcept -> T const* {
		return data_ == nullptr ? nullptr : data_ + size_;
	}
	[[nodiscard]] auto size() const noexcept -> std::size_t { return size_; }
	[[nodiscard]] auto capacity() const noexcept -> std::size_t {
		return capacity_;
	}
	[[nodiscard]] auto empty() const noexcept -> bool { return size_ == 0; }
	[[nodiscard]] auto operator[](std::size_t index) noexcept -> T& {
		return data_[index];
	}
	[[nodiscard]] auto operator[](std::size_t index) const noexcept -> T const& {
		return data_[index];
	}
	[[nodiscard]] auto front() noexcept -> T& { return data_[0]; }
	[[nodiscard]] auto front() const noexcept -> T const& { return data_[0]; }
	[[nodiscard]] auto back() noexcept -> T& { return data_[size_ - 1]; }
	[[nodiscard]] auto back() const noexcept -> T const& {
		return data_[size_ - 1];
	}
	[[nodiscard]] auto span() noexcept -> std::span<T> { return {data_, size_}; }
	[[nodiscard]] auto span() const noexcept -> std::span<T const> {
		return {data_, size_};
	}

	auto swap(ExactBuffer& other) noexcept -> void {
		std::swap(data_, other.data_);
		std::swap(size_, other.size_);
		std::swap(capacity_, other.capacity_);
	}

 private:
	ExactBuffer(T* data, std::size_t capacity)
			: data_{data}, capacity_{capacity} {}

	auto reset() noexcept -> void {
		for (auto index = size_; index != 0; --index) {
			std::destroy_at(data_ + (index - 1));
		}
		if (data_ != nullptr) {
			std::allocator_traits<std::allocator<T>>::deallocate(allocator_, data_,
			                                                     capacity_);
		}
		data_ = nullptr;
		size_ = 0;
		capacity_ = 0;
	}

	[[no_unique_address]] std::allocator<T> allocator_{};
	T* data_{};
	std::size_t size_{};
	std::size_t capacity_{};
};

template <typename T>
[[nodiscard]] constexpr auto checked_add(T left, T right)
		-> std::expected<T, Failure> {
	if (right > std::numeric_limits<T>::max() - left) {
		return std::unexpected(Failure::ResourceOverflow);
	}
	return left + right;
}

template <typename T>
[[nodiscard]] constexpr auto checked_multiply(T left, T right)
		-> std::expected<T, Failure> {
	if (left != T{} && right > std::numeric_limits<T>::max() / left) {
		return std::unexpected(Failure::ResourceOverflow);
	}
	return left * right;
}

struct standard_rounding_control {
	[[nodiscard]] auto current() const noexcept -> int {
		return std::fegetround();
	}
	[[nodiscard]] auto set(int mode) const noexcept -> bool {
		return std::fesetround(mode) == 0;
	}
};

using boost::multiprecision::cpp_int;

struct BinaryRational {
	cpp_int significand{};
	int exponent{};
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto decompose_nonnegative(Real value)
		-> std::expected<BinaryRational, Failure> {
	static_assert(std::numeric_limits<Real>::radix == 2,
	              "The certifying spectral kernel requires binary endpoints");
	if (!std::isfinite(value) || value < Real{}) {
		return std::unexpected(Failure::OutwardArithmeticFailure);
	}
	if (value == Real{}) {
		return BinaryRational{};
	}
	auto exponent = 0;
	auto fraction = std::frexp(value, &exponent);
	auto significand = cpp_int{};
	for (auto bit = 0; bit < std::numeric_limits<Real>::digits; ++bit) {
		fraction = std::ldexp(fraction, 1);
		significand <<= 1U;
		if (fraction >= Real{1}) {
			++significand;
			fraction -= Real{1};
		}
	}
	if (fraction != Real{} || significand == 0) {
		return std::unexpected(Failure::OutwardArithmeticFailure);
	}
	exponent -= std::numeric_limits<Real>::digits;
	while ((significand & 1) == 0) {
		significand >>= 1U;
		++exponent;
	}
	return BinaryRational{std::move(significand), exponent};
}

[[nodiscard]] inline auto square(BinaryRational const& value)
		-> std::expected<BinaryRational, Failure> {
	if (value.significand == 0) {
		return BinaryRational{};
	}
	if (value.exponent < std::numeric_limits<int>::min() / 2 ||
	    value.exponent > std::numeric_limits<int>::max() / 2) {
		return std::unexpected(Failure::ResourceOverflow);
	}
	return BinaryRational{value.significand * value.significand,
	                      value.exponent * 2};
}

[[nodiscard]] inline auto less_equal(BinaryRational const& left,
                                     BinaryRational const& right)
		-> std::expected<bool, Failure> {
	if (left.significand == 0) {
		return true;
	}
	if (right.significand == 0) {
		return false;
	}
	auto const exponent = std::min(left.exponent, right.exponent);
	auto const left_shift = static_cast<std::int64_t>(left.exponent) - exponent;
	auto const right_shift = static_cast<std::int64_t>(right.exponent) - exponent;
	if (left_shift < 0 || right_shift < 0 ||
	    left_shift > std::numeric_limits<unsigned>::max() ||
	    right_shift > std::numeric_limits<unsigned>::max()) {
		return std::unexpected(Failure::ResourceOverflow);
	}
	return (left.significand << static_cast<unsigned>(left_shift)) <=
	       (right.significand << static_cast<unsigned>(right_shift));
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto square_less_equal(Real left, Real right)
		-> std::expected<bool, Failure> {
	auto left_binary = decompose_nonnegative(left);
	if (!left_binary) {
		return std::unexpected(left_binary.error());
	}
	auto left_square = square(*left_binary);
	if (!left_square) {
		return std::unexpected(left_square.error());
	}
	auto right_binary = decompose_nonnegative(right);
	if (!right_binary) {
		return std::unexpected(right_binary.error());
	}
	return less_equal(*left_square, *right_binary);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto verified_sqrt_endpoint(Real value, bool lower)
		-> std::expected<Real, Failure> {
	if (!std::isfinite(value) || value < Real{}) {
		return std::unexpected(Failure::OutwardArithmeticFailure);
	}
	if (value == Real{}) {
		return Real{};
	}
	auto candidate = std::sqrt(value);
	if (!std::isfinite(candidate) || candidate < Real{}) {
		return std::unexpected(Failure::OutwardArithmeticFailure);
	}
	// libm supplies only a seed. Exact dyadic-square comparisons move it to the
	// adjacent endpoint that proves the requested one-sided enclosure.
	for (auto step = 0; step < std::numeric_limits<Real>::digits + 8; ++step) {
		auto candidate_le_value = square_less_equal(candidate, value);
		if (!candidate_le_value) {
			return std::unexpected(candidate_le_value.error());
		}
		auto value_le_candidate = [&]() -> std::expected<bool, Failure> {
			auto value_binary = decompose_nonnegative(value);
			if (!value_binary) {
				return std::unexpected(value_binary.error());
			}
			auto candidate_binary = decompose_nonnegative(candidate);
			if (!candidate_binary) {
				return std::unexpected(candidate_binary.error());
			}
			auto candidate_square = square(*candidate_binary);
			if (!candidate_square) {
				return std::unexpected(candidate_square.error());
			}
			return less_equal(*value_binary, *candidate_square);
		}();
		if (!value_le_candidate) {
			return std::unexpected(value_le_candidate.error());
		}
		if (*candidate_le_value && *value_le_candidate) {
			return candidate;
		}
		if (lower) {
			if (*candidate_le_value) {
				auto const next =
						std::nextafter(candidate, std::numeric_limits<Real>::infinity());
				auto next_le_value = square_less_equal(next, value);
				if (!next_le_value) {
					return std::unexpected(next_le_value.error());
				}
				if (!*next_le_value) {
					return candidate;
				}
				candidate = next;
			} else {
				candidate = std::nextafter(candidate, Real{});
			}
		} else {
			if (*value_le_candidate) {
				auto const previous = std::nextafter(candidate, Real{});
				auto value_le_previous = [&]() -> std::expected<bool, Failure> {
					auto value_binary = decompose_nonnegative(value);
					if (!value_binary) {
						return std::unexpected(value_binary.error());
					}
					auto previous_binary = decompose_nonnegative(previous);
					if (!previous_binary) {
						return std::unexpected(previous_binary.error());
					}
					auto previous_square = square(*previous_binary);
					if (!previous_square) {
						return std::unexpected(previous_square.error());
					}
					return less_equal(*value_binary, *previous_square);
				}();
				if (!value_le_previous) {
					return std::unexpected(value_le_previous.error());
				}
				if (!*value_le_previous) {
					return candidate;
				}
				candidate = previous;
			} else {
				candidate =
						std::nextafter(candidate, std::numeric_limits<Real>::infinity());
			}
		}
	}
	return std::unexpected(Failure::OutwardArithmeticFailure);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto verified_sqrt(
		quest_qsvt::intervals::interval<Real> const& value)
		-> std::expected<quest_qsvt::intervals::interval<Real>, Failure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	if (value.is_empty() || value.upper_unchecked() < Real{}) {
		return std::unexpected(Failure::OutwardArithmeticFailure);
	}
	auto const lower_value = std::max(value.lower_unchecked(), Real{});
	auto lower = verified_sqrt_endpoint(lower_value, true);
	if (!lower) {
		return std::unexpected(lower.error());
	}
	auto upper = verified_sqrt_endpoint(value.upper_unchecked(), false);
	if (!upper) {
		return std::unexpected(upper.error());
	}
	return Interval{*lower, *upper};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
using Rectangle = ComplexRectangle<Real>;

template <quest_qsvt::intervals::production_interval_endpoint Real>
using Interval = quest_qsvt::intervals::interval<Real>;

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto rectangle_point(std::complex<Real> value)
		-> Rectangle<Real> {
	return {Interval<Real>::point(value.real()),
	        Interval<Real>::point(value.imag())};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto finite(Rectangle<Real> const& value) -> bool {
	auto const valid = [](Interval<Real> const& component) {
		return !component.is_empty() &&
		       std::isfinite(component.lower_unchecked()) &&
		       std::isfinite(component.upper_unchecked());
	};
	return valid(value.real()) && valid(value.imaginary());
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto add(Rectangle<Real> const& left,
                       Rectangle<Real> const& right) -> Rectangle<Real> {
	return {left.real() + right.real(), left.imaginary() + right.imaginary()};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto subtract(Rectangle<Real> const& left,
                            Rectangle<Real> const& right) -> Rectangle<Real> {
	return {left.real() - right.real(), left.imaginary() - right.imaginary()};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto multiply(Rectangle<Real> const& left,
                            Rectangle<Real> const& right) -> Rectangle<Real> {
	return {
			(left.real() * right.real()) - (left.imaginary() * right.imaginary()),
			(left.real() * right.imaginary()) + (left.imaginary() * right.real())};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto conjugate(Rectangle<Real> const& value) -> Rectangle<Real> {
	return {value.real(), Interval<Real>{-value.imaginary().upper_unchecked(),
	                                     -value.imaginary().lower_unchecked()}};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto half_angle(Rectangle<Real> const& primitive)
		-> std::expected<Rectangle<Real>, Failure> {
	auto const zero_one = Interval<Real>{Real{}, Real{1}};
	auto const cosine =
			quest_qsvt::intervals::intersection(primitive.real(), zero_one);
	auto const sine =
			quest_qsvt::intervals::intersection(primitive.imaginary(), zero_one);
	if (cosine.is_empty() || sine.is_empty()) {
		return std::unexpected(Failure::OutwardArithmeticFailure);
	}
	auto const one = Interval<Real>::point(Real{1});
	auto const two = Interval<Real>::point(Real{2});
	auto next_cosine = verified_sqrt((one + cosine) / two);
	if (!next_cosine || next_cosine->lower_unchecked() <= Real{}) {
		return std::unexpected(Failure::OutwardArithmeticFailure);
	}
	auto sine_from_difference = verified_sqrt((one - cosine) / two);
	if (!sine_from_difference) {
		return std::unexpected(sine_from_difference.error());
	}
	auto const sine_from_quotient = sine / (two * *next_cosine);
	auto const next_sine = quest_qsvt::intervals::intersection(
			*sine_from_difference, sine_from_quotient);
	if (next_sine.is_empty()) {
		return std::unexpected(Failure::OutwardArithmeticFailure);
	}
	auto result = Rectangle<Real>{*next_cosine, next_sine};
	if (!finite(result)) {
		return std::unexpected(Failure::OutwardArithmeticFailure);
	}
	return result;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto build_twiddle_prefix(std::span<Rectangle<Real>> twiddles)
		-> std::expected<void, Failure> {
	if (twiddles.empty()) {
		return {};
	}
	twiddles[0] = rectangle_point(std::complex<Real>{Real{1}, Real{}});
	if (twiddles.size() == 1) {
		return {};
	}
	twiddles[1] = rectangle_point(std::complex<Real>{Real{}, Real{1}});
	auto primitive = twiddles[1];
	// Each doubling walks backwards, so every source remains intact until both
	// children have been materialized in the already-admitted M/2 table.
	for (auto current = std::size_t{2}; current < twiddles.size(); current *= 2) {
		auto next_primitive = half_angle(primitive);
		if (!next_primitive) {
			return std::unexpected(next_primitive.error());
		}
		for (auto index = current; index-- > 0;) {
			auto const source = twiddles[index];
			twiddles[2 * index] = source;
			auto odd = multiply(source, *next_primitive);
			if (!finite(odd)) {
				return std::unexpected(Failure::OutwardArithmeticFailure);
			}
			twiddles[(2 * index) + 1] = std::move(odd);
		}
		primitive = std::move(*next_primitive);
	}
	return {};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto integer_interval(std::int64_t value) -> Interval<Real> {
	using Unsigned = std::uint64_t;
	auto const negative = value < 0;
	auto const magnitude = negative
	                           ? static_cast<Unsigned>(-(value + 1)) + Unsigned{1}
	                           : static_cast<Unsigned>(value);
	if (magnitude == 0) {
		return Interval<Real>::point(Real{});
	}
	auto const width = static_cast<unsigned>(std::bit_width(magnitude));
	auto const digits = static_cast<unsigned>(std::numeric_limits<Real>::digits);
	if (width <= digits) {
		auto const exact = static_cast<Real>(magnitude);
		return Interval<Real>::point(negative ? -exact : exact);
	}
	auto const shift = width - digits;
	auto const mask = (Unsigned{1} << shift) - Unsigned{1};
	auto const low_integer = magnitude & ~mask;
	if (low_integer == magnitude) {
		auto const exact = static_cast<Real>(magnitude);
		return Interval<Real>::point(negative ? -exact : exact);
	}
	auto const high_integer = low_integer + (Unsigned{1} << shift);
	auto const low = static_cast<Real>(low_integer);
	auto const high = static_cast<Real>(high_integer);
	return negative ? Interval<Real>{-high, -low} : Interval<Real>{low, high};
}

[[nodiscard]] constexpr auto signed_residue_u64(std::int64_t exponent,
                                                std::uint64_t modulus) noexcept
		-> std::uint64_t {
	if (modulus == 0) {
		return 0;
	}
	if (exponent >= 0) {
		return static_cast<std::uint64_t>(exponent) % modulus;
	}
	auto const magnitude =
			static_cast<std::uint64_t>(-(exponent + 1)) + std::uint64_t{1};
	auto const remainder = magnitude % modulus;
	return remainder == 0 ? 0 : modulus - remainder;
}

[[nodiscard]] inline auto signed_residue(std::int64_t exponent,
                                         std::size_t size) -> std::size_t {
	if (size == 0) {
		return 0;
	}
	return static_cast<std::size_t>(
			signed_residue_u64(exponent, static_cast<std::uint64_t>(size)));
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto positive_fft(std::span<Rectangle<Real>> lane,
                                std::span<Rectangle<Real> const> twiddles)
		-> std::expected<void, Failure> {
	auto const grid_size = lane.size();
	for (auto index = std::size_t{1}, reverse = std::size_t{}; index < grid_size;
	     ++index) {
		auto bit = grid_size >> 1;
		while ((reverse & bit) != 0) {
			reverse ^= bit;
			bit >>= 1;
		}
		reverse ^= bit;
		if (index < reverse) {
			std::swap(lane[index], lane[reverse]);
		}
	}
	for (auto length = std::size_t{2}; length <= grid_size; length *= 2) {
		auto const half = length / 2;
		auto const stride = grid_size / length;
		for (auto block = std::size_t{}; block < grid_size; block += length) {
			for (auto offset = std::size_t{}; offset < half; ++offset) {
				auto const even = lane[block + offset];
				auto odd =
						multiply(lane[block + offset + half], twiddles[offset * stride]);
				if (!finite(odd)) {
					return std::unexpected(Failure::OutwardArithmeticFailure);
				}
				auto sum = add(even, odd);
				auto difference = subtract(even, odd);
				if (!finite(sum) || !finite(difference)) {
					return std::unexpected(Failure::OutwardArithmeticFailure);
				}
				lane[block + offset] = std::move(sum);
				lane[block + offset + half] = std::move(difference);
			}
		}
		if (length == grid_size) {
			break;
		}
	}
	return {};
}

}  // namespace implementation

template <typename Control, typename Body>
[[nodiscard]] auto with_upward_rounding(Control control, Body&& body)
		-> std::invoke_result_t<Body&> {
	using Result = std::invoke_result_t<Body&>;
	auto const previous = control.current();
	if (previous < 0 || !control.set(FE_UPWARD)) {
		return Result{std::unexpected(Failure::DirectedRoundingFailure)};
	}
	try {
		auto result = std::invoke(body);
		if (!control.set(previous)) {
			return Result{std::unexpected(Failure::DirectedRoundingFailure)};
		}
		return result;
	} catch (std::bad_alloc const&) {
		if (!control.set(previous)) {
			return Result{std::unexpected(Failure::DirectedRoundingFailure)};
		}
		return Result{std::unexpected(Failure::AllocationFailure)};
	} catch (std::length_error const&) {
		if (!control.set(previous)) {
			return Result{std::unexpected(Failure::DirectedRoundingFailure)};
		}
		return Result{std::unexpected(Failure::ResourceOverflow)};
	} catch (...) {
		if (!control.set(previous)) {
			return Result{std::unexpected(Failure::DirectedRoundingFailure)};
		}
		return Result{std::unexpected(Failure::OutwardArithmeticFailure)};
	}
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto rigorous_pi()
		-> std::expected<quest_qsvt::intervals::interval<Real>, Failure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	return with_upward_rounding(implementation::standard_rounding_control{}, [] {
		auto atan_bound = [](Real denominator) -> Interval {
			auto const x = Interval::point(Real{1}) / Interval::point(denominator);
			auto const x_squared = x * x;
			auto term = x;
			auto sum = Interval::point(Real{});
			constexpr auto last_even =
					2 * ((std::numeric_limits<Real>::digits + 7) / 8);
			auto even_sum = sum;
			auto odd_sum = sum;
			for (auto index = 0; index <= last_even + 1; ++index) {
				auto const contribution =
						term / Interval::point(static_cast<Real>((2 * index) + 1));
				sum = (index % 2 == 0) ? sum + contribution : sum - contribution;
				if (index == last_even) {
					even_sum = sum;
				}
				if (index == last_even + 1) {
					odd_sum = sum;
				}
				term = term * x_squared;
			}
			return Interval{odd_sum.lower_unchecked(), even_sum.upper_unchecked()};
		};
		auto const atan_five = atan_bound(Real{5});
		auto const atan_239 = atan_bound(Real{239});
		auto const result = (Interval::point(Real{16}) * atan_five) -
		                    (Interval::point(Real{4}) * atan_239);
		if (result.is_empty() || !std::isfinite(result.lower_unchecked()) ||
		    !std::isfinite(result.upper_unchecked()) ||
		    !(Real{3} < result.lower_unchecked()) ||
		    !(result.upper_unchecked() < Real{4})) {
			return std::expected<Interval, Failure>{
					std::unexpected(Failure::OutwardArithmeticFailure)};
		}
		return std::expected<Interval, Failure>{result};
	});
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto dyadic_roots_of_unity(std::size_t size)
		-> std::expected<std::vector<ComplexRectangle<Real>>, Failure> {
	using Rectangle = ComplexRectangle<Real>;
	if (size == 0 || !std::has_single_bit(size)) {
		return std::unexpected(Failure::InvalidGridSize);
	}
	try {
		if (size > std::vector<Rectangle>{}.max_size()) {
			return std::unexpected(Failure::ResourceOverflow);
		}
		auto roots = std::vector<Rectangle>(
				size, implementation::rectangle_point(std::complex<Real>{}));
		return with_upward_rounding(
				implementation::standard_rounding_control{},
				[&]() -> std::expected<std::vector<Rectangle>, Failure> {
					if (size == 1) {
						roots[0] = implementation::rectangle_point(
								std::complex<Real>{Real{1}, Real{}});
						return std::move(roots);
					}
					auto prefix = std::span{roots}.first(size / 2);
					auto built = implementation::build_twiddle_prefix<Real>(prefix);
					if (!built) {
						return std::unexpected(built.error());
					}
					roots[size / 2] = implementation::rectangle_point(
							std::complex<Real>{Real{-1}, Real{}});
					for (auto index = std::size_t{1}; index < size / 2; ++index) {
						roots[size - index] = implementation::conjugate(roots[index]);
					}
					return std::move(roots);
				});
	} catch (std::bad_alloc const&) {
		return std::unexpected(Failure::AllocationFailure);
	} catch (std::length_error const&) {
		return std::unexpected(Failure::ResourceOverflow);
	}
}

template <quest_qsvt::intervals::production_interval_endpoint Real,
          std::size_t... Orders>
class SpectralBundle;

template <quest_qsvt::intervals::production_interval_endpoint Real>
class SpectralBundle<Real, 0, 1> {
 public:
	using rectangle_type = ComplexRectangle<Real>;
	using storage_type = implementation::ExactBuffer<rectangle_type>;

	SpectralBundle(storage_type storage, std::size_t grid_size)
			: storage_{std::move(storage)}, grid_size_{grid_size} {}

	template <std::size_t Order>
		requires(Order == 0 || Order == 1)
	[[nodiscard]] auto values() const noexcept
			-> std::span<rectangle_type const> {
		// The two compile-time lanes share one flat allocation. This keeps the
		// Phase 2 memory evidence literal and gives the later task scheduler two
		// disjoint contiguous blocks without adding runtime order dispatch.
		return storage_.span().subspan(Order * grid_size_, grid_size_);
	}

 private:
	storage_type storage_;
	std::size_t grid_size_{};
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
class PreparedSpectrum {
 public:
	using rectangle_type = ComplexRectangle<Real>;
	using storage_type = implementation::ExactBuffer<rectangle_type>;

	PreparedSpectrum(storage_type coefficients,
	                 SpectralBundle<Real, 0, 1> bundle,
	                 Accounting accounting)
			: coefficients_{std::move(coefficients)},
				bundle_{std::move(bundle)},
				accounting_{accounting} {}

	[[nodiscard]] auto bundle() const noexcept
			-> SpectralBundle<Real, 0, 1> const& {
		return bundle_;
	}
	[[nodiscard]] auto coefficients() const noexcept
			-> std::span<rectangle_type const> {
		return coefficients_.span();
	}
	[[nodiscard]] auto release_coefficients() && noexcept -> storage_type {
		return std::move(coefficients_);
	}
	[[nodiscard]] auto accounting() const noexcept -> Accounting const& {
		return accounting_;
	}

 private:
	storage_type coefficients_;
	SpectralBundle<Real, 0, 1> bundle_;
	Accounting accounting_;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto preflight_signed_spectrum(std::size_t coefficient_count,
                                             std::int64_t first_exponent,
                                             std::size_t grid_size,
                                             Limits limits)
		-> std::expected<Accounting, Failure> {
	if (grid_size == 0 || !std::has_single_bit(grid_size)) {
		return std::unexpected(Failure::InvalidGridSize);
	}
	if (coefficient_count == 0 || coefficient_count > grid_size ||
	    coefficient_count - 1 >
	        static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max())) {
		return std::unexpected(Failure::InvalidSupport);
	}
	auto const offset = static_cast<std::int64_t>(coefficient_count - 1);
	if (first_exponent > std::numeric_limits<std::int64_t>::max() - offset) {
		return std::unexpected(Failure::InvalidSupport);
	}
	auto const levels =
			static_cast<std::size_t>(std::bit_width(grid_size)) - std::size_t{1};
	auto butterflies = implementation::checked_multiply(grid_size, levels);
	if (!butterflies) {
		return std::unexpected(butterflies.error());
	}
	auto work = implementation::checked_add(coefficient_count, *butterflies);
	if (!work) {
		return std::unexpected(work.error());
	}
	auto const twiddles = grid_size / 2;
	work = implementation::checked_add(*work, twiddles);
	if (!work) {
		return std::unexpected(work.error());
	}
	auto prepared_bytes = implementation::checked_multiply(
			coefficient_count, sizeof(ComplexRectangle<Real>));
	if (!prepared_bytes) {
		return std::unexpected(prepared_bytes.error());
	}
	auto fft_slots = implementation::checked_multiply(grid_size, std::size_t{2});
	if (!fft_slots) {
		return std::unexpected(fft_slots.error());
	}
	auto fft_bytes = implementation::checked_multiply(
			*fft_slots, sizeof(ComplexRectangle<Real>));
	if (!fft_bytes) {
		return std::unexpected(fft_bytes.error());
	}
	auto twiddle_bytes = implementation::checked_multiply(
			twiddles, sizeof(ComplexRectangle<Real>));
	if (!twiddle_bytes) {
		return std::unexpected(twiddle_bytes.error());
	}
	auto peak = implementation::checked_add(*prepared_bytes, *fft_bytes);
	if (!peak) {
		return std::unexpected(peak.error());
	}
	peak = implementation::checked_add(*peak, *twiddle_bytes);
	if (!peak) {
		return std::unexpected(peak.error());
	}
	auto const rectangle_capacity =
			implementation::ExactBuffer<ComplexRectangle<Real>>::maximum_size();
	if (coefficient_count > rectangle_capacity ||
	    grid_size > rectangle_capacity / 2 || twiddles > rectangle_capacity) {
		return std::unexpected(Failure::ResourceOverflow);
	}
	auto accounting = Accounting{.coefficient_preparations = coefficient_count,
	                             .fft_twiddles = twiddles,
	                             .fft_butterflies = *butterflies,
	                             .total_work_units = *work,
	                             .prepared_coefficient_bytes = *prepared_bytes,
	                             .fft_buffer_bytes = *fft_bytes,
	                             .twiddle_table_bytes = *twiddle_bytes,
	                             .logical_workspace_peak_bytes = *peak};
	// Phase 2 owns all three allocations simultaneously: prepared coefficients,
	// the flat P/D1 FFT buffer, and the M/2 positive twiddle prefix.
	if (accounting.logical_workspace_peak_bytes >
	    limits.maximum_workspace_bytes) {
		return std::unexpected(Failure::MemoryLimit);
	}
	if (grid_size > limits.maximum_grid_size) {
		return std::unexpected(Failure::GridLimit);
	}
	if (accounting.total_work_units > limits.maximum_work_units) {
		return std::unexpected(Failure::WorkLimit);
	}
	return accounting;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto prepare_signed_spectrum(
		std::span<std::complex<Real> const> coefficients,
		std::int64_t first_exponent,
		std::size_t grid_size,
		Limits limits) -> std::expected<PreparedSpectrum<Real>, Failure> {
	auto accounting = preflight_signed_spectrum<Real>(
			coefficients.size(), first_exponent, grid_size, limits);
	if (!accounting) {
		// Malformed input outranks resource or structural rejection, but a failed
		// preflight must never allocate a preparation buffer merely to discover it.
		if (std::ranges::any_of(coefficients, [](auto const coefficient) {
					return !std::isfinite(coefficient.real()) ||
			           !std::isfinite(coefficient.imag());
				})) {
			return std::unexpected(Failure::NonFiniteCoefficient);
		}
		return std::unexpected(accounting.error());
	}
	using Rectangle = ComplexRectangle<Real>;
	try {
		auto const zero = implementation::rectangle_point(std::complex<Real>{});
		auto prepared =
				implementation::ExactBuffer<Rectangle>::create(coefficients.size());
		if (!prepared) {
			return std::unexpected(prepared.error());
		}
		for (auto const coefficient : coefficients) {
			if (!std::isfinite(coefficient.real()) ||
			    !std::isfinite(coefficient.imag())) {
				return std::unexpected(Failure::NonFiniteCoefficient);
			}
			auto inserted =
					prepared->emplace_back(implementation::rectangle_point(coefficient));
			if (!inserted) {
				return std::unexpected(inserted.error());
			}
		}
		auto buffer =
				implementation::ExactBuffer<Rectangle>::filled(2 * grid_size, zero);
		auto twiddles =
				implementation::ExactBuffer<Rectangle>::filled(grid_size / 2, zero);
		if (!buffer || !twiddles) {
			return std::unexpected(!buffer ? buffer.error() : twiddles.error());
		}
		return with_upward_rounding(
				implementation::standard_rounding_control{},
				[&]() -> std::expected<PreparedSpectrum<Real>, Failure> {
					auto built =
							implementation::build_twiddle_prefix<Real>(twiddles->span());
					if (!built) {
						return std::unexpected(built.error());
					}
					auto p = buffer->span().first(grid_size);
					auto d1 = buffer->span().subspan(grid_size, grid_size);
					for (auto index = std::size_t{}; index < prepared->size(); ++index) {
						auto const exponent =
								first_exponent + static_cast<std::int64_t>(index);
						auto const residue =
								implementation::signed_residue(exponent, grid_size);
						p[residue] = implementation::add(p[residue], (*prepared)[index]);
						auto const exponent_interval =
								implementation::integer_interval<Real>(exponent);
						auto derivative =
								Rectangle{-(exponent_interval * (*prepared)[index].imaginary()),
				                  exponent_interval * (*prepared)[index].real()};
						if (!implementation::finite(p[residue]) ||
				        !implementation::finite(derivative)) {
							return std::unexpected(Failure::OutwardArithmeticFailure);
						}
						d1[residue] = implementation::add(d1[residue], derivative);
						if (!implementation::finite(d1[residue])) {
							return std::unexpected(Failure::OutwardArithmeticFailure);
						}
					}
					auto p_transformed =
							implementation::positive_fft<Real>(p, twiddles->span());
					if (!p_transformed) {
						return std::unexpected(p_transformed.error());
					}
					auto d1_transformed =
							implementation::positive_fft<Real>(d1, twiddles->span());
					if (!d1_transformed) {
						return std::unexpected(d1_transformed.error());
					}
					return PreparedSpectrum<Real>{
							std::move(*prepared),
							SpectralBundle<Real, 0, 1>{std::move(*buffer), grid_size},
							*accounting};
				});
	} catch (std::bad_alloc const&) {
		return std::unexpected(Failure::AllocationFailure);
	} catch (std::length_error const&) {
		return std::unexpected(Failure::ResourceOverflow);
	}
}

/**
 * Prepare a spectrum while taking ownership of an already classified working
 * polynomial. The exact rectangle buffer becomes the persistent coefficient
 * owner returned in `PreparedSpectrum`; no duplicate preparation allocation is
 * introduced.
 */
template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto prepare_signed_spectrum(
		typename PreparedSpectrum<Real>::storage_type coefficients,
		std::int64_t first_exponent,
		std::size_t grid_size,
		Limits limits) -> std::expected<PreparedSpectrum<Real>, Failure> {
	auto accounting = preflight_signed_spectrum<Real>(
			coefficients.size(), first_exponent, grid_size, limits);
	if (!accounting) {
		if (std::ranges::any_of(coefficients.span(), [](auto const& coefficient) {
					return !implementation::finite(coefficient);
				})) {
			return std::unexpected(Failure::NonFiniteCoefficient);
		}
		return std::unexpected(accounting.error());
	}
	if (coefficients.size() != coefficients.capacity() ||
	    !std::ranges::all_of(coefficients.span(), [](auto const& coefficient) {
				return implementation::finite(coefficient);
			})) {
		return std::unexpected(Failure::NonFiniteCoefficient);
	}
	using Rectangle = ComplexRectangle<Real>;
	try {
		auto const zero = implementation::rectangle_point(std::complex<Real>{});
		auto buffer =
				implementation::ExactBuffer<Rectangle>::filled(2 * grid_size, zero);
		auto twiddles =
				implementation::ExactBuffer<Rectangle>::filled(grid_size / 2, zero);
		if (!buffer || !twiddles) {
			return std::unexpected(!buffer ? buffer.error() : twiddles.error());
		}
		return with_upward_rounding(
				implementation::standard_rounding_control{},
				[&]() -> std::expected<PreparedSpectrum<Real>, Failure> {
					auto built =
							implementation::build_twiddle_prefix<Real>(twiddles->span());
					if (!built) {
						return std::unexpected(built.error());
					}
					auto p = buffer->span().first(grid_size);
					auto d1 = buffer->span().subspan(grid_size, grid_size);
					for (auto index = std::size_t{}; index < coefficients.size();
			         ++index) {
						auto const exponent =
								first_exponent + static_cast<std::int64_t>(index);
						auto const residue =
								implementation::signed_residue(exponent, grid_size);
						p[residue] = implementation::add(p[residue], coefficients[index]);
						auto const exponent_interval =
								implementation::integer_interval<Real>(exponent);
						auto derivative = Rectangle{
								-(exponent_interval * coefficients[index].imaginary()),
								exponent_interval * coefficients[index].real()};
						if (!implementation::finite(p[residue]) ||
				        !implementation::finite(derivative)) {
							return std::unexpected(Failure::OutwardArithmeticFailure);
						}
						d1[residue] = implementation::add(d1[residue], derivative);
						if (!implementation::finite(d1[residue])) {
							return std::unexpected(Failure::OutwardArithmeticFailure);
						}
					}
					auto p_transformed =
							implementation::positive_fft<Real>(p, twiddles->span());
					if (!p_transformed) {
						return std::unexpected(p_transformed.error());
					}
					auto d1_transformed =
							implementation::positive_fft<Real>(d1, twiddles->span());
					if (!d1_transformed) {
						return std::unexpected(d1_transformed.error());
					}
					return PreparedSpectrum<Real>{
							std::move(coefficients),
							SpectralBundle<Real, 0, 1>{std::move(*buffer), grid_size},
							*accounting};
				});
	} catch (std::bad_alloc const&) {
		return std::unexpected(Failure::AllocationFailure);
	} catch (std::length_error const&) {
		return std::unexpected(Failure::ResourceOverflow);
	}
}

}  // namespace qsp_tools::polynomial::detail::spectral

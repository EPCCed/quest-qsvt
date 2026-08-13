#pragma once

#include <algorithm>
#include <cfenv>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <new>
#include <optional>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <utility>

#include <boost/multiprecision/cpp_int.hpp>

#include "disc_norm_adaptive.hpp"
#include "polynomial.hpp"

namespace qsp_tools::polynomial::detail::general_disc {

enum class Failure : std::uint8_t {
	InvalidInput,
	InvalidSupport,
	NonFiniteCoefficient,
	DirectedRoundingFailure,
	OutwardArithmeticFailure,
	NonPositiveDiscDistance,
	NeedsSubdivision,
	ResourceOverflow,
	AllocationFailure
};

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

namespace implementation {
template <quest_qsvt::intervals::production_interval_endpoint Real>
using Rectangle = ComplexRectangle<Real>;

template <quest_qsvt::intervals::production_interval_endpoint Real>
using Interval = quest_qsvt::intervals::interval<Real>;

template <quest_qsvt::intervals::production_interval_endpoint Real>
using Buffer = spectral::implementation::ExactBuffer<Rectangle<Real>>;

[[nodiscard]] inline auto map_failure(spectral::Failure failure) -> Failure {
	switch (failure) {
		case spectral::Failure::InvalidGridSize:
		case spectral::Failure::InvalidSupport:
			return Failure::InvalidSupport;
		case spectral::Failure::NonFiniteCoefficient:
			return Failure::NonFiniteCoefficient;
		case spectral::Failure::DirectedRoundingFailure:
			return Failure::DirectedRoundingFailure;
		case spectral::Failure::OutwardArithmeticFailure:
			return Failure::OutwardArithmeticFailure;
		case spectral::Failure::ResourceOverflow:
		case spectral::Failure::MemoryLimit:
		case spectral::Failure::GridLimit:
		case spectral::Failure::WorkLimit:
			return Failure::ResourceOverflow;
		case spectral::Failure::AllocationFailure:
			return Failure::AllocationFailure;
	}
	return Failure::OutwardArithmeticFailure;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto zero_rectangle() -> Rectangle<Real> {
	return spectral::implementation::rectangle_point(std::complex<Real>{});
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto finite(Rectangle<Real> const& value) -> bool {
	return spectral::implementation::finite(value);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto exact_zero(Rectangle<Real> const& value) -> bool {
	return value.real().lower_unchecked() == Real{} &&
	       value.real().upper_unchecked() == Real{} &&
	       value.imaginary().lower_unchecked() == Real{} &&
	       value.imaginary().upper_unchecked() == Real{};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto scale(Rectangle<Real> const& value,
                         Interval<Real> const& factor) -> Rectangle<Real> {
	return {value.real() * factor, value.imaginary() * factor};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto add(Rectangle<Real> const& left,
                       Rectangle<Real> const& right) -> Rectangle<Real> {
	return spectral::implementation::add(left, right);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto subtract(Rectangle<Real> const& left,
                            Rectangle<Real> const& right) -> Rectangle<Real> {
	return spectral::implementation::subtract(left, right);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto multiply(Rectangle<Real> const& left,
                            Rectangle<Real> const& right) -> Rectangle<Real> {
	return spectral::implementation::multiply(left, right);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
auto clear(std::span<Rectangle<Real>> values) -> void {
	auto const zero = zero_rectangle<Real>();
	std::ranges::fill(values, zero);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto interval_power(Interval<Real> base, std::uint64_t exponent)
		-> std::expected<Interval<Real>, Failure> {
	auto result = Interval<Real>::point(Real{1});
	while (exponent != 0) {
		if ((exponent & 1U) != 0U) {
			result = result * base;
		}
		exponent >>= 1U;
		if (exponent != 0) {
			base = base * base;
		}
		if (result.is_empty() || base.is_empty() ||
		    !std::isfinite(result.lower_unchecked()) ||
		    !std::isfinite(result.upper_unchecked()) ||
		    !std::isfinite(base.lower_unchecked()) ||
		    !std::isfinite(base.upper_unchecked())) {
			return std::unexpected(Failure::OutwardArithmeticFailure);
		}
	}
	return result;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto rectangle_power(Rectangle<Real> base, std::uint64_t exponent)
		-> std::expected<Rectangle<Real>, Failure> {
	auto result = spectral::implementation::rectangle_point(
			std::complex<Real>{Real{1}, Real{}});
	while (exponent != 0) {
		if ((exponent & 1U) != 0U) {
			result = multiply(result, base);
		}
		exponent >>= 1U;
		if (exponent != 0) {
			base = multiply(base, base);
		}
		if (!finite(result) || !finite(base)) {
			return std::unexpected(Failure::OutwardArithmeticFailure);
		}
	}
	return result;
}

[[nodiscard]] constexpr auto checked_dense_exponent(int first_exponent,
                                                    std::size_t index)
		-> std::expected<int, Failure> {
	auto const limit = static_cast<std::uint64_t>(
			static_cast<std::int64_t>(std::numeric_limits<int>::max()) -
			static_cast<std::int64_t>(first_exponent));
	if (index > limit) {
		return std::unexpected(Failure::InvalidSupport);
	}
	return static_cast<int>(static_cast<std::int64_t>(first_exponent) +
	                        static_cast<std::int64_t>(index));
}

[[nodiscard]] constexpr auto signed_magnitude(std::int64_t value)
		-> std::uint64_t {
	return value >= 0
	           ? static_cast<std::uint64_t>(value)
	           : static_cast<std::uint64_t>(-(value + 1)) + std::uint64_t{1};
}

[[nodiscard]] constexpr auto taylor_coefficient_interval_work(int exponent)
		-> std::expected<std::size_t, Failure> {
	if (exponent == 0) {
		return std::size_t{};
	}
	if (exponent == 1) {
		return std::size_t{2};
	}
	auto const power = adaptive::implementation::binary_power_multiplication_work(
			signed_magnitude(static_cast<std::int64_t>(exponent) - 2));
	auto const fixed = exponent < 0 ? std::size_t{7} : std::size_t{6};
	auto total = spectral::implementation::checked_add(power, fixed);
	if (!total) {
		return std::unexpected(map_failure(total.error()));
	}
	return *total;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto reciprocal(Rectangle<Real> const& value)
		-> std::expected<Rectangle<Real>, Failure> {
	auto const denominator = quest_qsvt::intervals::square(value.real()) +
	                         quest_qsvt::intervals::square(value.imaginary());
	if (denominator.is_empty() || !std::isfinite(denominator.lower_unchecked()) ||
	    !std::isfinite(denominator.upper_unchecked())) {
		return std::unexpected(Failure::OutwardArithmeticFailure);
	}
	if (denominator.lower_unchecked() <= Real{}) {
		return std::unexpected(Failure::NeedsSubdivision);
	}
	auto result = Rectangle<Real>{value.real() / denominator,
	                              -value.imaginary() / denominator};
	if (!finite(result)) {
		return std::unexpected(Failure::OutwardArithmeticFailure);
	}
	return result;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto reciprocal(Rectangle<Real> const& value,
                              Interval<Real> const& certified_positive_distance)
		-> std::expected<Rectangle<Real>, Failure> {
	if (certified_positive_distance.is_empty() ||
	    !std::isfinite(certified_positive_distance.lower_unchecked()) ||
	    !std::isfinite(certified_positive_distance.upper_unchecked()) ||
	    certified_positive_distance.lower_unchecked() <= Real{}) {
		return std::unexpected(Failure::NonPositiveDiscDistance);
	}
	auto const raw_denominator = quest_qsvt::intervals::square(value.real()) +
	                             quest_qsvt::intervals::square(value.imaginary());
	auto const distance_floor = quest_qsvt::intervals::square(
			Interval<Real>::point(certified_positive_distance.lower_unchecked()));
	if (raw_denominator.is_empty() || distance_floor.is_empty() ||
	    !std::isfinite(raw_denominator.lower_unchecked()) ||
	    !std::isfinite(raw_denominator.upper_unchecked()) ||
	    !std::isfinite(distance_floor.lower_unchecked()) ||
	    distance_floor.lower_unchecked() <= Real{}) {
		return std::unexpected(Failure::OutwardArithmeticFailure);
	}
	auto const denominator =
			Interval<Real>{std::max(raw_denominator.lower_unchecked(),
	                            distance_floor.lower_unchecked()),
	                   raw_denominator.upper_unchecked()};
	if (denominator.is_empty() || denominator.lower_unchecked() <= Real{}) {
		return std::unexpected(Failure::OutwardArithmeticFailure);
	}
	auto result = Rectangle<Real>{value.real() / denominator,
	                              -value.imaginary() / denominator};
	if (!finite(result)) {
		return std::unexpected(Failure::OutwardArithmeticFailure);
	}
	return result;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto active_support(std::span<Rectangle<Real> const> coefficients,
                                  int first_exponent)
		-> std::optional<CoefficientSupport> {
	auto count = std::size_t{};
	auto first = int{};
	auto last = int{};
	for (auto index = std::size_t{}; index < coefficients.size(); ++index) {
		if (exact_zero(coefficients[index])) {
			continue;
		}
		auto const exponent =
				static_cast<int>(static_cast<std::int64_t>(first_exponent) +
		                     static_cast<std::int64_t>(index));
		if (count == 0) {
			first = exponent;
		}
		last = exponent;
		++count;
	}
	return count == 0 ? std::optional<CoefficientSupport>{}
	                  : std::optional<CoefficientSupport>{
													CoefficientSupport{first, last, count}};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto magnitude_enclosure(Rectangle<Real> const& value)
		-> std::expected<Interval<Real>, Failure> {
	auto magnitude = adaptive::implementation::rectangle_magnitude(value);
	if (!magnitude || magnitude->is_empty() ||
	    !std::isfinite(magnitude->lower_unchecked()) ||
	    !std::isfinite(magnitude->upper_unchecked())) {
		return std::unexpected(Failure::OutwardArithmeticFailure);
	}
	return *magnitude;
}

using BinaryRational = spectral::implementation::BinaryRational;

[[nodiscard]] inline auto add_binary(BinaryRational const& left,
                                     BinaryRational const& right)
		-> std::expected<BinaryRational, Failure> {
	if (left.significand == 0) {
		return right;
	}
	if (right.significand == 0) {
		return left;
	}
	auto const exponent = std::min(left.exponent, right.exponent);
	auto const left_shift = static_cast<std::int64_t>(left.exponent) - exponent;
	auto const right_shift = static_cast<std::int64_t>(right.exponent) - exponent;
	if (left_shift < 0 || right_shift < 0 ||
	    left_shift > std::numeric_limits<unsigned>::max() ||
	    right_shift > std::numeric_limits<unsigned>::max()) {
		return std::unexpected(Failure::ResourceOverflow);
	}
	return BinaryRational{
			(left.significand << static_cast<unsigned>(left_shift)) +
					(right.significand << static_cast<unsigned>(right_shift)),
			exponent};
}

[[nodiscard]] inline auto subtract_positive_binary(BinaryRational const& left,
                                                   BinaryRational const& right)
		-> std::expected<BinaryRational, Failure> {
	if (left.significand == 0) {
		return std::unexpected(Failure::NonPositiveDiscDistance);
	}
	auto const exponent = std::min(left.exponent, right.exponent);
	auto const left_shift = static_cast<std::int64_t>(left.exponent) - exponent;
	auto const right_shift = static_cast<std::int64_t>(right.exponent) - exponent;
	if (left_shift < 0 || right_shift < 0 ||
	    left_shift > std::numeric_limits<unsigned>::max() ||
	    right_shift > std::numeric_limits<unsigned>::max()) {
		return std::unexpected(Failure::ResourceOverflow);
	}
	boost::multiprecision::cpp_int const left_aligned =
			left.significand << static_cast<unsigned>(left_shift);
	boost::multiprecision::cpp_int const right_aligned =
			right.significand << static_cast<unsigned>(right_shift);
	if (left_aligned <= right_aligned) {
		return std::unexpected(Failure::NonPositiveDiscDistance);
	}
	boost::multiprecision::cpp_int difference = left_aligned - right_aligned;
	auto normalized_exponent = exponent;
	while ((difference & 1) == 0) {
		difference >>= 1U;
		if (normalized_exponent == std::numeric_limits<int>::max()) {
			return std::unexpected(Failure::ResourceOverflow);
		}
		++normalized_exponent;
	}
	return BinaryRational{std::move(difference), normalized_exponent};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto positive_disc_distance_enclosure(
		std::complex<Real> center,
		Real radius,
		Interval<Real> const& center_magnitude)
		-> std::expected<Interval<Real>, Failure> {
	auto const coarse = center_magnitude - Interval<Real>::point(radius);
	if (coarse.is_empty() || !std::isfinite(coarse.upper_unchecked()) ||
	    coarse.upper_unchecked() <= Real{}) {
		return std::unexpected(Failure::NonPositiveDiscDistance);
	}
	auto decompose_square =
			[](Real value) -> std::expected<BinaryRational, Failure> {
		auto decomposed =
				spectral::implementation::decompose_nonnegative(std::fabs(value));
		if (!decomposed) {
			return std::unexpected(map_failure(decomposed.error()));
		}
		auto squared = spectral::implementation::square(*decomposed);
		if (!squared) {
			return std::unexpected(map_failure(squared.error()));
		}
		return *squared;
	};
	auto real_square = decompose_square(center.real());
	auto imaginary_square = decompose_square(center.imag());
	auto radius_square = decompose_square(radius);
	if (!real_square || !imaginary_square || !radius_square) {
		return std::unexpected(!real_square        ? real_square.error()
		                       : !imaginary_square ? imaginary_square.error()
		                                           : radius_square.error());
	}
	auto center_square = add_binary(*real_square, *imaginary_square);
	if (!center_square) {
		return std::unexpected(center_square.error());
	}
	auto gap = subtract_positive_binary(*center_square, *radius_square);
	if (!gap) {
		return std::unexpected(gap.error());
	}
	auto const denominator = center_magnitude + Interval<Real>::point(radius);
	if (denominator.is_empty() || !std::isfinite(denominator.upper_unchecked()) ||
	    denominator.upper_unchecked() <= Real{}) {
		return std::unexpected(Failure::OutwardArithmeticFailure);
	}
	auto const numerator_floor_exponent =
			static_cast<std::int64_t>(gap->exponent) +
			static_cast<std::int64_t>(boost::multiprecision::msb(gap->significand));
	auto denominator_ceiling_exponent = 0;
	(void)std::frexp(denominator.upper_unchecked(),
	                 &denominator_ceiling_exponent);
	auto const lower_exponent =
			numerator_floor_exponent -
			static_cast<std::int64_t>(denominator_ceiling_exponent);
	constexpr auto minimum_subnormal_exponent =
			static_cast<std::int64_t>(std::numeric_limits<Real>::min_exponent) -
			static_cast<std::int64_t>(std::numeric_limits<Real>::digits);
	if (lower_exponent < minimum_subnormal_exponent) {
		return std::unexpected(Failure::OutwardArithmeticFailure);
	}
	if (lower_exponent < std::numeric_limits<int>::min() ||
	    lower_exponent > std::numeric_limits<int>::max()) {
		return std::unexpected(Failure::ResourceOverflow);
	}
	auto const positive_lower =
			std::ldexp(Real{1}, static_cast<int>(lower_exponent));
	if (!std::isfinite(positive_lower) || positive_lower <= Real{} ||
	    positive_lower > coarse.upper_unchecked()) {
		return std::unexpected(Failure::OutwardArithmeticFailure);
	}
	auto exact_lower =
			spectral::implementation::decompose_nonnegative(positive_lower);
	if (!exact_lower || exact_lower->significand != 1 ||
	    static_cast<std::int64_t>(exact_lower->exponent) != lower_exponent) {
		return std::unexpected(Failure::OutwardArithmeticFailure);
	}
	return Interval<Real>{std::max(positive_lower, coarse.lower_unchecked()),
	                      coarse.upper_unchecked()};
}
}  // namespace implementation

template <quest_qsvt::intervals::production_interval_endpoint Real>
class TrimmedWorkingPolynomial;

template <quest_qsvt::intervals::production_interval_endpoint Real>
class ClassifiedWorkingPolynomial;

template <quest_qsvt::intervals::production_interval_endpoint Real>
class GeneralTaylorContext final {
 public:
	[[nodiscard]] auto second_derivative_bound() const noexcept
			-> quest_qsvt::intervals::interval<Real> const& {
		return second_derivative_bound_;
	}
	[[nodiscard]] auto positive_disc_distance() const noexcept
			-> std::optional<quest_qsvt::intervals::interval<Real>> const& {
		return positive_disc_distance_;
	}

 private:
	GeneralTaylorContext(
			quest_qsvt::intervals::interval<Real> second_derivative_bound,
			std::optional<quest_qsvt::intervals::interval<Real>>
					positive_disc_distance)
			: second_derivative_bound_{std::move(second_derivative_bound)},
				positive_disc_distance_{std::move(positive_disc_distance)} {}

	quest_qsvt::intervals::interval<Real> second_derivative_bound_;
	std::optional<quest_qsvt::intervals::interval<Real>> positive_disc_distance_;

	template <quest_qsvt::intervals::production_interval_endpoint R>
	friend auto execute_trim_working_coefficients(ClassifiedWorkingPolynomial<R>,
	                                              std::complex<R>,
	                                              R)
			-> std::expected<TrimmedWorkingPolynomial<R>, Failure>;
};

struct TrimClassificationPlan {
	std::size_t coefficient_scans{};
	std::size_t interval_operations{};
	std::size_t transition_index_bytes{};
};

struct TrimExecutionPlan {
	std::size_t coefficient_scans{};
	std::size_t interval_operations{};
	std::size_t exact_geometry_proofs{};
	std::size_t coefficient_peak_slots{};
	std::size_t transition_index_bytes{};
};

struct OutwardConversionPlan {
	std::size_t coefficient_scans{};
	std::size_t native_recurrence_steps{};
	std::size_t interval_operations{};
	std::size_t coefficient_peak_slots{};
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
class ConvertedWorkingPolynomial final {
 public:
	using rectangle_type = ComplexRectangle<Real>;
	using storage_type = implementation::Buffer<Real>;

	ConvertedWorkingPolynomial(ConvertedWorkingPolynomial const&) = delete;
	auto operator=(ConvertedWorkingPolynomial const&)
			-> ConvertedWorkingPolynomial& = delete;
	ConvertedWorkingPolynomial(ConvertedWorkingPolynomial&&) noexcept = default;
	auto operator=(ConvertedWorkingPolynomial&&) noexcept
			-> ConvertedWorkingPolynomial& = default;

	[[nodiscard]] constexpr auto working_basis() const noexcept -> Basis {
		return working_basis_;
	}
	[[nodiscard]] constexpr auto first_exponent() const noexcept -> int {
		return first_exponent_;
	}
	[[nodiscard]] auto coefficients() const noexcept
			-> std::span<rectangle_type const> {
		return coefficients_.span();
	}
	[[nodiscard]] auto active_support() const noexcept
			-> std::optional<CoefficientSupport> const& {
		return active_support_;
	}

 private:
	ConvertedWorkingPolynomial(Basis working_basis,
	                           int first_exponent,
	                           storage_type coefficients,
	                           std::optional<CoefficientSupport> active_support)
			: working_basis_{working_basis},
				first_exponent_{first_exponent},
				coefficients_{std::move(coefficients)},
				active_support_{active_support} {}

	Basis working_basis_{};
	int first_exponent_{};
	storage_type coefficients_;
	std::optional<CoefficientSupport> active_support_;

	template <quest_qsvt::intervals::production_interval_endpoint R, Basis B>
	friend auto outward_convert_to_working(Polynomial<std::complex<R>, B> const&)
			-> std::expected<ConvertedWorkingPolynomial<R>, Failure>;
	template <quest_qsvt::intervals::production_interval_endpoint R>
	friend auto classify_working_coefficients(ConvertedWorkingPolynomial<R>,
	                                          CoefficientTailPolicy,
	                                          R)
			-> std::expected<ClassifiedWorkingPolynomial<R>, Failure>;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
class ClassifiedWorkingPolynomial final {
 public:
	using rectangle_type = ComplexRectangle<Real>;
	using mask_type = spectral::implementation::ExactBuffer<std::uint8_t>;

	ClassifiedWorkingPolynomial(ClassifiedWorkingPolynomial const&) = delete;
	auto operator=(ClassifiedWorkingPolynomial const&)
			-> ClassifiedWorkingPolynomial& = delete;
	ClassifiedWorkingPolynomial(ClassifiedWorkingPolynomial&&) noexcept = default;
	auto operator=(ClassifiedWorkingPolynomial&&) noexcept
			-> ClassifiedWorkingPolynomial& = default;

	[[nodiscard]] constexpr auto working_basis() const noexcept -> Basis {
		return converted_.working_basis();
	}
	[[nodiscard]] constexpr auto first_exponent() const noexcept -> int {
		return converted_.first_exponent();
	}
	[[nodiscard]] auto coefficients() const noexcept
			-> std::span<rectangle_type const> {
		return converted_.coefficients();
	}
	[[nodiscard]] auto converted_support() const noexcept
			-> std::optional<CoefficientSupport> const& {
		return converted_.active_support();
	}
	[[nodiscard]] auto retained_support() const noexcept
			-> std::optional<CoefficientSupport> const& {
		return retained_support_;
	}
	[[nodiscard]] constexpr auto active_span() const noexcept -> std::size_t {
		return active_span_;
	}
	[[nodiscard]] constexpr auto discarded_coefficient_count() const noexcept
			-> std::size_t {
		return discarded_count_;
	}

 private:
	ClassifiedWorkingPolynomial(
			ConvertedWorkingPolynomial<Real> converted,
			mask_type discarded,
			std::optional<CoefficientSupport> retained_support,
			std::size_t active_span,
			std::size_t discarded_count,
			TrimExecutionPlan execution_plan)
			: converted_{std::move(converted)},
				discarded_{std::move(discarded)},
				retained_support_{retained_support},
				active_span_{active_span},
				discarded_count_{discarded_count},
				execution_plan_{execution_plan} {}

	ConvertedWorkingPolynomial<Real> converted_;
	mask_type discarded_;
	std::optional<CoefficientSupport> retained_support_;
	std::size_t active_span_{};
	std::size_t discarded_count_{};
	TrimExecutionPlan execution_plan_{};

	template <quest_qsvt::intervals::production_interval_endpoint R>
	friend auto classify_working_coefficients(ConvertedWorkingPolynomial<R>,
	                                          CoefficientTailPolicy,
	                                          R)
			-> std::expected<ClassifiedWorkingPolynomial<R>, Failure>;
	template <quest_qsvt::intervals::production_interval_endpoint R>
	friend auto trim_execution_plan(ClassifiedWorkingPolynomial<R> const&,
	                                std::complex<R>,
	                                R)
			-> std::expected<TrimExecutionPlan, Failure>;
	template <quest_qsvt::intervals::production_interval_endpoint R>
	friend auto execute_trim_working_coefficients(ClassifiedWorkingPolynomial<R>,
	                                              std::complex<R>,
	                                              R)
			-> std::expected<TrimmedWorkingPolynomial<R>, Failure>;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
class TrimmedWorkingPolynomial final {
 public:
	using rectangle_type = ComplexRectangle<Real>;
	using storage_type = implementation::Buffer<Real>;

	TrimmedWorkingPolynomial(TrimmedWorkingPolynomial const&) = delete;
	auto operator=(TrimmedWorkingPolynomial const&)
			-> TrimmedWorkingPolynomial& = delete;
	TrimmedWorkingPolynomial(TrimmedWorkingPolynomial&&) noexcept = default;
	auto operator=(TrimmedWorkingPolynomial&&) noexcept
			-> TrimmedWorkingPolynomial& = default;

	[[nodiscard]] constexpr auto working_basis() const noexcept -> Basis {
		return working_basis_;
	}
	[[nodiscard]] constexpr auto first_exponent() const noexcept -> int {
		return first_exponent_;
	}
	[[nodiscard]] auto coefficients() const noexcept
			-> std::span<rectangle_type const> {
		return coefficients_.span();
	}
	[[nodiscard]] auto converted_support() const noexcept
			-> std::optional<CoefficientSupport> const& {
		return converted_support_;
	}
	[[nodiscard]] auto retained_support() const noexcept
			-> std::optional<CoefficientSupport> const& {
		return retained_support_;
	}
	[[nodiscard]] constexpr auto discarded_coefficient_count() const noexcept
			-> std::size_t {
		return discarded_count_;
	}
	[[nodiscard]] constexpr auto discarded_l1_upper_bound() const noexcept
			-> Real {
		return discarded_l1_upper_;
	}
	[[nodiscard]] constexpr auto disc_weighted_upper_bound() const noexcept
			-> Real {
		return weighted_tail_upper_;
	}
	[[nodiscard]] auto taylor_context() const noexcept
			-> GeneralTaylorContext<Real> const& {
		return taylor_context_;
	}

 private:
	TrimmedWorkingPolynomial(Basis working_basis,
	                         int first_exponent,
	                         storage_type coefficients,
	                         std::optional<CoefficientSupport> converted_support,
	                         std::optional<CoefficientSupport> retained_support,
	                         std::size_t discarded_count,
	                         Real discarded_l1_upper,
	                         Real weighted_tail_upper,
	                         GeneralTaylorContext<Real> taylor_context)
			: working_basis_{working_basis},
				first_exponent_{first_exponent},
				coefficients_{std::move(coefficients)},
				converted_support_{converted_support},
				retained_support_{retained_support},
				discarded_count_{discarded_count},
				discarded_l1_upper_{discarded_l1_upper},
				weighted_tail_upper_{weighted_tail_upper},
				taylor_context_{std::move(taylor_context)} {}

	Basis working_basis_{};
	int first_exponent_{};
	storage_type coefficients_;
	std::optional<CoefficientSupport> converted_support_;
	std::optional<CoefficientSupport> retained_support_;
	std::size_t discarded_count_{};
	Real discarded_l1_upper_{};
	Real weighted_tail_upper_{};
	GeneralTaylorContext<Real> taylor_context_;

	template <quest_qsvt::intervals::production_interval_endpoint R>
	friend auto execute_trim_working_coefficients(ClassifiedWorkingPolynomial<R>,
	                                              std::complex<R>,
	                                              R)
			-> std::expected<TrimmedWorkingPolynomial<R>, Failure>;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto outward_conversion_plan(Basis source_basis,
                                           std::size_t coefficient_count,
                                           std::size_t active_basis_count)
		-> std::expected<OutwardConversionPlan, Failure> {
	if (source_basis != Basis::Monomial && source_basis != Basis::Laurent &&
	    source_basis != Basis::Chebyshev && source_basis != Basis::Hermite &&
	    source_basis != Basis::Laguerre && source_basis != Basis::Jacobi) {
		return std::unexpected(Failure::InvalidInput);
	}
	if (active_basis_count > coefficient_count) {
		return std::unexpected(Failure::InvalidSupport);
	}
	if (source_basis == Basis::Monomial || source_basis == Basis::Laurent) {
		return OutwardConversionPlan{.coefficient_scans = coefficient_count,
		                             .coefficient_peak_slots = coefficient_count};
	}
	auto validation_and_support_scans =
			spectral::implementation::checked_multiply(coefficient_count,
	                                               std::size_t{2});
	if (!validation_and_support_scans) {
		return std::unexpected(
				implementation::map_failure(validation_and_support_scans.error()));
	}
	auto scans = spectral::implementation::checked_add(
			*validation_and_support_scans, active_basis_count);
	auto peak = spectral::implementation::checked_multiply(coefficient_count,
	                                                       std::size_t{4});
	auto next_count =
			spectral::implementation::checked_add(active_basis_count, std::size_t{1});
	if (!scans || !peak || !next_count) {
		return std::unexpected(
				implementation::map_failure(!scans  ? scans.error()
		                                : !peak ? peak.error()
		                                        : next_count.error()));
	}
	auto accumulation = spectral::implementation::checked_multiply(
			active_basis_count, *next_count);
	if (!accumulation) {
		return std::unexpected(implementation::map_failure(accumulation.error()));
	}
	auto initialization =
			active_basis_count > 1 && source_basis == Basis::Laguerre ? std::size_t{2}
			: active_basis_count > 1 && source_basis == Basis::Jacobi ? std::size_t{7}
																																: std::size_t{};
	auto intervals =
			spectral::implementation::checked_add(*accumulation, initialization);
	if (!intervals) {
		return std::unexpected(implementation::map_failure(intervals.error()));
	}
	return OutwardConversionPlan{
			.coefficient_scans = *scans,
			.native_recurrence_steps =
					active_basis_count > 2 ? active_basis_count - 2 : std::size_t{},
			.interval_operations = *intervals,
			.coefficient_peak_slots = *peak};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto outward_conversion_plan(Basis source_basis,
                                           std::size_t coefficient_count)
		-> std::expected<OutwardConversionPlan, Failure> {
	return outward_conversion_plan<Real>(source_basis, coefficient_count,
	                                     coefficient_count);
}

template <quest_qsvt::intervals::production_interval_endpoint Real, Basis B>
[[nodiscard]] auto outward_convert_to_working(
		Polynomial<std::complex<Real>, B> const& source)
		-> std::expected<ConvertedWorkingPolynomial<Real>, Failure> {
	using Rectangle = ComplexRectangle<Real>;
	using Interval = quest_qsvt::intervals::interval<Real>;
	using Buffer = implementation::Buffer<Real>;
	auto const count = static_cast<std::size_t>(source.coeffs_dense().size());
	if (count > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
		return std::unexpected(Failure::InvalidSupport);
	}
	if (count != 0) {
		auto const last_exponent = static_cast<std::int64_t>(source.offset()) +
		                           static_cast<std::int64_t>(count) - 1;
		if (last_exponent < std::numeric_limits<int>::min() ||
		    last_exponent > std::numeric_limits<int>::max()) {
			return std::unexpected(Failure::InvalidSupport);
		}
	}
	return with_upward_rounding(
			spectral::implementation::standard_rounding_control{},
			[&]() -> std::expected<ConvertedWorkingPolynomial<Real>, Failure> {
				auto const zero = implementation::zero_rectangle<Real>();
				auto output = Buffer::filled(count, zero);
				if (!output) {
					return std::unexpected(implementation::map_failure(output.error()));
				}
				if constexpr (B == Basis::Monomial || B == Basis::Laurent) {
					auto support_count = std::size_t{};
					auto support_first = int{};
					auto support_last = int{};
					for (auto index = std::size_t{}; index < count; ++index) {
						auto const coefficient =
								source.coeffs_dense()[static_cast<Eigen::Index>(index)];
						if (!std::isfinite(coefficient.real()) ||
				        !std::isfinite(coefficient.imag())) {
							return std::unexpected(Failure::NonFiniteCoefficient);
						}
						(*output)[index] =
								spectral::implementation::rectangle_point(coefficient);
						if (coefficient == std::complex<Real>{}) {
							continue;
						}
						auto const exponent =
								static_cast<int>(static_cast<std::int64_t>(source.offset()) +
				                         static_cast<std::int64_t>(index));
						if (support_count == 0) {
							support_first = exponent;
						}
						support_last = exponent;
						++support_count;
					}
					auto const first = source.offset();
					auto support =
							support_count == 0
									? std::optional<CoefficientSupport>{}
									: std::optional<CoefficientSupport>{CoefficientSupport{
												support_first, support_last, support_count}};
					return ConvertedWorkingPolynomial<Real>{
							B == Basis::Laurent ? Basis::Laurent : Basis::Monomial, first,
							std::move(*output), support};
				}
				if (source.offset() != 0) {
					return std::unexpected(Failure::InvalidSupport);
				}
				auto active_basis_count = std::size_t{};
				for (auto index = std::size_t{}; index < count; ++index) {
					auto const coefficient =
							source.coeffs_dense()[static_cast<Eigen::Index>(index)];
					if (!std::isfinite(coefficient.real()) ||
			        !std::isfinite(coefficient.imag())) {
						return std::unexpected(Failure::NonFiniteCoefficient);
					}
					if (coefficient != std::complex<Real>{}) {
						active_basis_count = index + 1;
					}
				}
				if (count == 0) {
					return ConvertedWorkingPolynomial<Real>{
							Basis::Monomial, 0, std::move(*output), std::nullopt};
				}
				auto previous_previous = Buffer::filled(count, zero);
				auto previous = Buffer::filled(count, zero);
				auto current = Buffer::filled(count, zero);
				if (!previous_previous || !previous || !current) {
					auto const error = !previous_previous ? previous_previous.error()
			                       : !previous        ? previous.error()
			                                          : current.error();
					return std::unexpected(implementation::map_failure(error));
				}
				(*previous_previous)[0] = spectral::implementation::rectangle_point(
						std::complex<Real>{Real{1}, Real{}});
				auto accumulate = [&](std::size_t source_index,
		                          std::span<Rectangle const> basis) -> bool {
					auto const coefficient = spectral::implementation::rectangle_point(
							source.coeffs_dense()[static_cast<Eigen::Index>(source_index)]);
					for (auto degree = std::size_t{}; degree <= source_index; ++degree) {
						(*output)[degree] = implementation::add(
								(*output)[degree],
								implementation::multiply(coefficient, basis[degree]));
						if (!implementation::finite((*output)[degree])) {
							return false;
						}
					}
					return true;
				};
				if (active_basis_count != 0 &&
		        !accumulate(0, previous_previous->span())) {
					return std::unexpected(Failure::OutwardArithmeticFailure);
				}
				if (active_basis_count > 1) {
					if constexpr (B == Basis::Chebyshev) {
						(*previous)[1] = spectral::implementation::rectangle_point(
								std::complex<Real>{Real{1}, Real{}});
					} else if constexpr (B == Basis::Hermite) {
						auto const factor = source.params().hermite_convention() ==
				                                HermiteConvention::Physicists
				                            ? Real{2}
				                            : Real{1};
						(*previous)[1] = spectral::implementation::rectangle_point(
								std::complex<Real>{factor, Real{}});
					} else if constexpr (B == Basis::Laguerre) {
						(*previous)[0] = implementation::scale(
								(*previous_previous)[0],
								Interval::point(Real{1}) +
										Interval::point(source.params().laguerre_alpha()));
						(*previous)[1] = spectral::implementation::rectangle_point(
								std::complex<Real>{Real{-1}, Real{}});
					} else {
						auto const alpha = Interval::point(source.params().jacobi_alpha());
						auto const beta = Interval::point(source.params().jacobi_beta());
						auto const two = Interval::point(Real{2});
						(*previous)[0] = implementation::scale((*previous_previous)[0],
				                                           (alpha - beta) / two);
						(*previous)[1] = implementation::scale((*previous_previous)[0],
				                                           (alpha + beta + two) / two);
					}
					if (!accumulate(1, previous->span())) {
						return std::unexpected(Failure::OutwardArithmeticFailure);
					}
				}
				for (auto degree = std::size_t{2}; degree < active_basis_count;
		         ++degree) {
					implementation::clear<Real>(current->span());
					auto const n = spectral::implementation::integer_interval<Real>(
							static_cast<std::int64_t>(degree));
					auto const one = Interval::point(Real{1});
					auto const two = Interval::point(Real{2});
					auto const previous_degree = n - one;
					if constexpr (B == Basis::Chebyshev) {
						for (auto index = std::size_t{}; index <= degree; ++index) {
							auto value = implementation::scale((*previous_previous)[index],
					                                       Interval::point(Real{-1}));
							if (index != 0) {
								value = implementation::add(
										value, implementation::scale((*previous)[index - 1], two));
							}
							(*current)[index] = value;
						}
					} else if constexpr (B == Basis::Hermite) {
						auto const scale_value = source.params().hermite_convention() ==
				                                     HermiteConvention::Physicists
				                                 ? two
				                                 : one;
						for (auto index = std::size_t{}; index <= degree; ++index) {
							auto value =
									implementation::scale((*previous_previous)[index],
					                              -(scale_value * previous_degree));
							if (index != 0) {
								value = implementation::add(
										value,
										implementation::scale((*previous)[index - 1], scale_value));
							}
							(*current)[index] = value;
						}
					} else if constexpr (B == Basis::Laguerre) {
						auto const alpha =
								Interval::point(source.params().laguerre_alpha());
						auto const leading = (two * n) - one + alpha;
						auto const trailing = previous_degree + alpha;
						if (n.lower_unchecked() <= Real{}) {
							return std::unexpected(Failure::OutwardArithmeticFailure);
						}
						for (auto index = std::size_t{}; index <= degree; ++index) {
							auto value = implementation::subtract(
									implementation::scale((*previous)[index], leading),
									implementation::scale((*previous_previous)[index], trailing));
							if (index != 0) {
								value = implementation::subtract(value, (*previous)[index - 1]);
							}
							(*current)[index] = implementation::scale(value, one / n);
						}
					} else {
						auto const alpha = Interval::point(source.params().jacobi_alpha());
						auto const beta = Interval::point(source.params().jacobi_beta());
						auto const s = (two * n) + alpha + beta;
						auto const denominator = two * n * (n + alpha + beta) * (s - two);
						if (denominator.is_empty() ||
				        denominator.lower_unchecked() <= Real{}) {
							return std::unexpected(Failure::OutwardArithmeticFailure);
						}
						auto const x = ((s - one) * s * (s - two)) / denominator;
						auto const constant =
								((s - one) * ((alpha * alpha) - (beta * beta))) / denominator;
						auto const trailing =
								(two * (n + alpha - one) * (n + beta - one) * s) / denominator;
						for (auto index = std::size_t{}; index <= degree; ++index) {
							auto value = implementation::subtract(
									implementation::scale((*previous)[index], constant),
									implementation::scale((*previous_previous)[index], trailing));
							if (index != 0) {
								value = implementation::add(
										value, implementation::scale((*previous)[index - 1], x));
							}
							(*current)[index] = value;
						}
					}
					if (!std::ranges::all_of(current->span(),
			                             implementation::finite<Real>) ||
			        !accumulate(degree, current->span())) {
						return std::unexpected(Failure::OutwardArithmeticFailure);
					}
					std::swap(previous_previous, previous);
					std::swap(previous, current);
				}
				auto support = implementation::active_support<Real>(output->span(), 0);
				return ConvertedWorkingPolynomial<Real>{Basis::Monomial, 0,
		                                            std::move(*output), support};
			});
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] constexpr auto trim_classification_plan(std::size_t count)
		-> TrimClassificationPlan {
	return {.coefficient_scans = count,
	        .interval_operations = count,
	        .transition_index_bytes = count};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto classify_working_coefficients(
		ConvertedWorkingPolynomial<Real> converted,
		CoefficientTailPolicy policy,
		Real threshold)
		-> std::expected<ClassifiedWorkingPolynomial<Real>, Failure> {
	if ((policy != CoefficientTailPolicy::ExactZero &&
	     policy != CoefficientTailPolicy::Threshold) ||
	    !std::isfinite(threshold) || threshold < Real{}) {
		return std::unexpected(Failure::InvalidInput);
	}
	return with_upward_rounding(
			spectral::implementation::standard_rounding_control{},
			[&]() -> std::expected<ClassifiedWorkingPolynomial<Real>, Failure> {
				auto discarded = ClassifiedWorkingPolynomial<Real>::mask_type::create(
						converted.coefficients_.size());
				if (!discarded) {
					return std::unexpected(
							implementation::map_failure(discarded.error()));
				}
				auto retained_count = std::size_t{};
				auto discarded_count = std::size_t{};
				auto first_retained = int{};
				auto last_retained = int{};
				auto interval_operations = spectral::implementation::checked_multiply(
						converted.coefficients_.size(), std::size_t{3});
				if (!interval_operations) {
					return std::unexpected(
							implementation::map_failure(interval_operations.error()));
				}
				auto tail_needs_rho = false;
				auto tail_needs_delta = false;
				auto taylor_needs_center = false;
				auto taylor_needs_rho = false;
				auto taylor_needs_delta = false;
				for (auto index = std::size_t{}; index < converted.coefficients_.size();
		         ++index) {
					auto const& coefficient = converted.coefficients_[index];
					auto magnitude = implementation::magnitude_enclosure(coefficient);
					if (!magnitude) {
						return std::unexpected(magnitude.error());
					}
					auto const exact_zero = implementation::exact_zero(coefficient);
					auto const discard = policy == CoefficientTailPolicy::ExactZero
			                             ? exact_zero
			                             : magnitude->upper_unchecked() <= threshold;
					auto inserted = discarded->emplace_back(
							static_cast<std::uint8_t>(discard ? 1 : 0));
					if (!inserted) {
						return std::unexpected(
								implementation::map_failure(inserted.error()));
					}
					auto const exponent = implementation::checked_dense_exponent(
							converted.first_exponent_, index);
					if (!exponent) {
						return std::unexpected(exponent.error());
					}
					if (discard) {
						++discarded_count;
						if (!exact_zero) {
							if (*exponent != 0) {
								auto const exponent_magnitude =
										implementation::signed_magnitude(*exponent);
								auto extra =
										adaptive::implementation::binary_power_multiplication_work(
												exponent_magnitude);
								auto weighted_extra = spectral::implementation::checked_add(
										extra, *exponent > 0 ? std::size_t{1} : std::size_t{2});
								if (!weighted_extra) {
									return std::unexpected(
											implementation::map_failure(weighted_extra.error()));
								}
								auto next = spectral::implementation::checked_add(
										*interval_operations, *weighted_extra);
								if (!next) {
									return std::unexpected(
											implementation::map_failure(next.error()));
								}
								interval_operations = next;
								tail_needs_rho = tail_needs_rho || *exponent > 0;
								tail_needs_delta = tail_needs_delta || *exponent < 0;
							}
						}
						continue;
					}
					auto taylor_work =
							implementation::taylor_coefficient_interval_work(*exponent);
					if (!taylor_work) {
						return std::unexpected(taylor_work.error());
					}
					auto next = spectral::implementation::checked_add(
							*interval_operations, *taylor_work);
					if (!next) {
						return std::unexpected(implementation::map_failure(next.error()));
					}
					interval_operations = next;
					taylor_needs_center =
							taylor_needs_center || *exponent >= 2 || *exponent < 0;
					taylor_needs_rho = taylor_needs_rho || *exponent >= 3;
					taylor_needs_delta = taylor_needs_delta || *exponent < 0;
					if (retained_count == 0) {
						first_retained = *exponent;
					}
					last_retained = *exponent;
					++retained_count;
				}
				auto retained_support =
						retained_count == 0
								? std::optional<CoefficientSupport>{}
								: std::optional<CoefficientSupport>{CoefficientSupport{
											first_retained, last_retained, retained_count}};
				auto const active_span =
						retained_count == 0
								? std::size_t{}
								: static_cast<std::size_t>(
											static_cast<std::int64_t>(last_retained) -
											static_cast<std::int64_t>(first_retained) + 1);
				auto twice_count = spectral::implementation::checked_multiply(
						converted.coefficients_.size(), std::size_t{2});
				if (!twice_count) {
					return std::unexpected(
							implementation::map_failure(twice_count.error()));
				}
				auto coefficient_peak =
						spectral::implementation::checked_add(*twice_count, active_span);
				if (!coefficient_peak) {
					return std::unexpected(
							implementation::map_failure(coefficient_peak.error()));
				}
				auto const need_center =
						tail_needs_rho || tail_needs_delta || taylor_needs_center;
				auto const need_rho = tail_needs_rho || taylor_needs_rho;
				auto const need_delta = tail_needs_delta || taylor_needs_delta;
				auto geometry_operations = std::size_t{};
				if (need_center) {
					++geometry_operations;
				}
				if (need_rho) {
					++geometry_operations;
				}
				if (need_delta) {
					geometry_operations += 2;
				}
				auto total_operations = spectral::implementation::checked_add(
						*interval_operations, geometry_operations);
				if (!total_operations) {
					return std::unexpected(
							implementation::map_failure(total_operations.error()));
				}
				auto const execution_plan = TrimExecutionPlan{
						.coefficient_scans = converted.coefficients_.size(),
						.interval_operations = *total_operations,
						.exact_geometry_proofs =
								need_delta ? std::size_t{1} : std::size_t{},
						.coefficient_peak_slots = *coefficient_peak,
						.transition_index_bytes = converted.coefficients_.size()};
				return ClassifiedWorkingPolynomial<Real>{
						std::move(converted), std::move(*discarded), retained_support,
						active_span,          discarded_count,       execution_plan};
			});
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto trim_execution_plan(
		ClassifiedWorkingPolynomial<Real> const& classified,
		std::complex<Real> center,
		Real radius) -> std::expected<TrimExecutionPlan, Failure> {
	if (!std::isfinite(center.real()) || !std::isfinite(center.imag()) ||
	    !std::isfinite(radius) || radius < Real{}) {
		return std::unexpected(Failure::InvalidInput);
	}
	return classified.execution_plan_;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto execute_trim_working_coefficients(
		ClassifiedWorkingPolynomial<Real> classified,
		std::complex<Real> center,
		Real radius) -> std::expected<TrimmedWorkingPolynomial<Real>, Failure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	using Buffer = implementation::Buffer<Real>;
	if (!std::isfinite(center.real()) || !std::isfinite(center.imag()) ||
	    !std::isfinite(radius) || radius < Real{}) {
		return std::unexpected(Failure::InvalidInput);
	}
	return with_upward_rounding(
			spectral::implementation::standard_rounding_control{},
			[&]() -> std::expected<TrimmedWorkingPolynomial<Real>, Failure> {
				std::optional<Interval> center_magnitude;
				std::optional<Interval> rho;
				std::optional<Interval> delta;
				auto prepare_center_magnitude = [&]() -> std::expected<void, Failure> {
					if (center_magnitude) {
						return {};
					}
					auto magnitude = implementation::magnitude_enclosure(
							spectral::implementation::rectangle_point(center));
					if (!magnitude) {
						return std::unexpected(magnitude.error());
					}
					center_magnitude = *magnitude;
					return {};
				};
				auto prepare_rho = [&]() -> std::expected<void, Failure> {
					if (rho) {
						return {};
					}
					auto prepared = prepare_center_magnitude();
					if (!prepared) {
						return prepared;
					}
					auto radial_upper = *center_magnitude + Interval::point(radius);
					if (radial_upper.is_empty() ||
			        !std::isfinite(radial_upper.lower_unchecked()) ||
			        !std::isfinite(radial_upper.upper_unchecked())) {
						return std::unexpected(Failure::OutwardArithmeticFailure);
					}
					rho = radial_upper;
					return {};
				};
				auto prepare_delta = [&]() -> std::expected<void, Failure> {
					if (delta) {
						return {};
					}
					auto prepared = prepare_center_magnitude();
					if (!prepared) {
						return prepared;
					}
					auto radial_lower = implementation::positive_disc_distance_enclosure(
							center, radius, *center_magnitude);
					if (!radial_lower) {
						return std::unexpected(radial_lower.error());
					}
					delta = *radial_lower;
					return {};
				};

				auto retained_full =
						Buffer::filled(classified.coefficients().size(),
		                       implementation::zero_rectangle<Real>());
				if (!retained_full) {
					return std::unexpected(
							implementation::map_failure(retained_full.error()));
				}
				auto const zero = Interval::point(Real{});
				auto const radius_interval = Interval::point(radius);
				auto discarded_l1 = zero;
				auto weighted_tail = zero;
				auto second_derivative_bound = zero;
				for (auto index = std::size_t{};
		         index < classified.coefficients().size(); ++index) {
					auto const& coefficient = classified.coefficients()[index];
					auto magnitude = implementation::magnitude_enclosure(coefficient);
					if (!magnitude) {
						return std::unexpected(magnitude.error());
					}
					auto const discard = classified.discarded_[index] != 0;
					if (!discard) {
						(*retained_full)[index] = coefficient;
					}
					auto const exponent = implementation::checked_dense_exponent(
							classified.first_exponent(), index);
					if (!exponent) {
						return std::unexpected(exponent.error());
					}
					discarded_l1 = discarded_l1 + (discard ? *magnitude : zero);
					auto tail_contribution = zero;
					if (discard && !implementation::exact_zero(coefficient)) {
						if (*exponent == 0) {
							tail_contribution = *magnitude;
						} else {
							auto weight =
									std::expected<Interval, Failure>{Interval::point(Real{1})};
							if (*exponent > 0) {
								auto geometry = prepare_rho();
								if (!geometry) {
									return std::unexpected(geometry.error());
								}
								weight = implementation::interval_power(
										*rho, implementation::signed_magnitude(*exponent));
							} else {
								auto geometry = prepare_delta();
								if (!geometry) {
									return std::unexpected(geometry.error());
								}
								auto power = implementation::interval_power(
										*delta, implementation::signed_magnitude(*exponent));
								if (!power) {
									return std::unexpected(power.error());
								}
								weight = Interval::point(Real{1}) / *power;
							}
							if (!weight || weight->is_empty()) {
								return std::unexpected(weight
						                               ? Failure::OutwardArithmeticFailure
						                               : weight.error());
							}
							tail_contribution = *magnitude * *weight;
						}
					}
					weighted_tail = weighted_tail + tail_contribution;

					if (discard || *exponent == 0) {
						continue;
					}
					if (*exponent == 1) {
						second_derivative_bound =
								second_derivative_bound + (*magnitude * radius_interval);
						continue;
					}

					auto weight = Interval::point(Real{1});
					if (*exponent >= 3) {
						auto geometry = prepare_rho();
						if (!geometry) {
							return std::unexpected(geometry.error());
						}
						auto power = implementation::interval_power(
								*rho, static_cast<std::uint64_t>(*exponent - 2));
						if (!power) {
							return std::unexpected(power.error());
						}
						weight = *power;
					} else if (*exponent == 2) {
						auto geometry = prepare_center_magnitude();
						if (!geometry) {
							return std::unexpected(geometry.error());
						}
					} else {
						auto geometry = prepare_delta();
						if (!geometry) {
							return std::unexpected(geometry.error());
						}
						auto power = implementation::interval_power(
								*delta, implementation::signed_magnitude(
														static_cast<std::int64_t>(*exponent) - 2));
						if (!power) {
							return std::unexpected(power.error());
						}
						weight = Interval::point(Real{1}) / *power;
					}
					if (!center_magnitude || weight.is_empty() ||
			        !std::isfinite(weight.lower_unchecked()) ||
			        !std::isfinite(weight.upper_unchecked())) {
						return std::unexpected(Failure::OutwardArithmeticFailure);
					}
					auto const exponent_magnitude =
							spectral::implementation::integer_interval<Real>(
									static_cast<std::int64_t>(
											implementation::signed_magnitude(*exponent)));
					auto const kr = exponent_magnitude * radius_interval;
					auto const bracket = *center_magnitude + kr;
					auto const taylor_contribution =
							((*magnitude * kr) * weight) * bracket;
					second_derivative_bound =
							second_derivative_bound + taylor_contribution;
				}

				auto first_index = std::size_t{};
				if (classified.retained_support_) {
					first_index = static_cast<std::size_t>(
							static_cast<std::int64_t>(
									classified.retained_support_->first_exponent()) -
							static_cast<std::int64_t>(classified.first_exponent()));
				}
				auto retained = Buffer::copy_with_capacity(
						retained_full->span().subspan(first_index, classified.active_span_),
						classified.active_span_);
				if (!retained) {
					return std::unexpected(implementation::map_failure(retained.error()));
				}
				if (discarded_l1.is_empty() || weighted_tail.is_empty() ||
		        second_derivative_bound.is_empty() ||
		        !std::isfinite(discarded_l1.upper_unchecked()) ||
		        !std::isfinite(weighted_tail.upper_unchecked()) ||
		        !std::isfinite(second_derivative_bound.lower_unchecked()) ||
		        !std::isfinite(second_derivative_bound.upper_unchecked()) ||
		        second_derivative_bound.lower_unchecked() < Real{} ||
		        (delta &&
		         (delta->is_empty() || !std::isfinite(delta->lower_unchecked()) ||
		          !std::isfinite(delta->upper_unchecked()) ||
		          delta->lower_unchecked() <= Real{}))) {
					return std::unexpected(Failure::OutwardArithmeticFailure);
				}
				auto context_delta = std::optional<Interval>{};
				if (classified.retained_support_ &&
		        classified.retained_support_->first_exponent() < 0) {
					if (!delta) {
						return std::unexpected(Failure::NonPositiveDiscDistance);
					}
					context_delta = *delta;
				}
				return TrimmedWorkingPolynomial<Real>{
						classified.working_basis(),
						classified.retained_support_
								? classified.retained_support_->first_exponent()
								: 0,
						std::move(*retained),
						classified.converted_support(),
						classified.retained_support_,
						classified.discarded_count_,
						discarded_l1.upper_unchecked(),
						weighted_tail.upper_unchecked(),
						GeneralTaylorContext<Real>{second_derivative_bound,
		                                   std::move(context_delta)}};
			});
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto trim_working_coefficients(
		ConvertedWorkingPolynomial<Real> converted,
		CoefficientTailPolicy policy,
		Real threshold,
		std::complex<Real> center,
		Real radius) -> std::expected<TrimmedWorkingPolynomial<Real>, Failure> {
	auto classified =
			classify_working_coefficients(std::move(converted), policy, threshold);
	if (!classified) {
		return std::unexpected(classified.error());
	}
	return execute_trim_working_coefficients(std::move(*classified), center,
	                                         radius);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto evaluate_taylor_point(
		std::span<ComplexRectangle<Real> const> coefficients,
		int first_exponent,
		ComplexRectangle<Real> const& physical_point,
		ComplexRectangle<Real> const& unit_root,
		Real radius,
		GeneralTaylorContext<Real> const& context)
		-> std::expected<std::pair<ComplexRectangle<Real>, ComplexRectangle<Real>>,
                     Failure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	using Rectangle = ComplexRectangle<Real>;
	auto const& second_derivative_bound = context.second_derivative_bound();
	if (coefficients.empty() || !implementation::finite(physical_point) ||
	    !implementation::finite(unit_root) || !std::isfinite(radius) ||
	    radius < Real{} || second_derivative_bound.is_empty() ||
	    !std::isfinite(second_derivative_bound.lower_unchecked()) ||
	    !std::isfinite(second_derivative_bound.upper_unchecked()) ||
	    second_derivative_bound.lower_unchecked() < Real{} ||
	    !std::ranges::all_of(coefficients, implementation::finite<Real>)) {
		return std::unexpected(Failure::InvalidSupport);
	}
	if (!implementation::checked_dense_exponent(first_exponent,
	                                            coefficients.size() - 1)) {
		return std::unexpected(Failure::InvalidSupport);
	}
	auto const& positive_distance = context.positive_disc_distance();
	if (positive_distance &&
	    (positive_distance->is_empty() ||
	     !std::isfinite(positive_distance->lower_unchecked()) ||
	     !std::isfinite(positive_distance->upper_unchecked()) ||
	     positive_distance->lower_unchecked() <= Real{})) {
		return std::unexpected(Failure::InvalidSupport);
	}
	if (first_exponent < 0 && !positive_distance) {
		return std::unexpected(Failure::InvalidSupport);
	}

	return with_upward_rounding(
			spectral::implementation::standard_rounding_control{},
			[&]() -> std::expected<std::pair<Rectangle, Rectangle>, Failure> {
				auto value = coefficients.back();
				auto derivative = implementation::zero_rectangle<Real>();
				for (auto index = coefficients.size() - 1; index != 0; --index) {
					auto const previous_value = value;
					derivative = implementation::add(
							implementation::multiply(derivative, physical_point),
							previous_value);
					value = implementation::add(
							implementation::multiply(previous_value, physical_point),
							coefficients[index - 1]);
					if (!implementation::finite(value) ||
			        !implementation::finite(derivative)) {
						return std::unexpected(Failure::OutwardArithmeticFailure);
					}
				}

				auto polynomial_value = value;
				auto polynomial_derivative = derivative;
				if (first_exponent > 0) {
					auto factor = implementation::rectangle_power(
							physical_point, static_cast<std::uint64_t>(first_exponent - 1));
					if (!factor) {
						return std::unexpected(factor.error());
					}
					auto const exponent =
							spectral::implementation::integer_interval<Real>(first_exponent);
					auto const inner = implementation::add(
							implementation::multiply(physical_point, derivative),
							implementation::scale(value, exponent));
					polynomial_value = implementation::multiply(
							implementation::multiply(*factor, physical_point), value);
					polynomial_derivative = implementation::multiply(*factor, inner);
				} else if (first_exponent < 0) {
					auto inverse =
							implementation::reciprocal(physical_point, *positive_distance);
					if (!inverse) {
						return std::unexpected(inverse.error());
					}
					auto factor = implementation::rectangle_power(
							*inverse, implementation::signed_magnitude(first_exponent));
					if (!factor) {
						return std::unexpected(factor.error());
					}
					auto const exponent =
							spectral::implementation::integer_interval<Real>(first_exponent);
					auto const inner = implementation::add(
							derivative,
							implementation::multiply(*inverse,
			                                 implementation::scale(value, exponent)));
					polynomial_value = implementation::multiply(*factor, value);
					polynomial_derivative = implementation::multiply(*factor, inner);
				}

				auto const radial_root =
						implementation::scale(unit_root, Interval::point(radius));
				auto const scaled_derivative =
						implementation::multiply(radial_root, polynomial_derivative);
				auto angular_derivative =
						Rectangle{-scaled_derivative.imaginary(), scaled_derivative.real()};
				if (!implementation::finite(polynomial_value) ||
		        !implementation::finite(angular_derivative)) {
					return std::unexpected(Failure::OutwardArithmeticFailure);
				}
				return std::pair{std::move(polynomial_value),
		                     std::move(angular_derivative)};
			});
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
class BoundaryArcEnclosure final {
 public:
	BoundaryArcEnclosure(ComplexRectangle<Real> center_root,
	                     ComplexRectangle<Real> unit_arc,
	                     ComplexRectangle<Real> boundary_point,
	                     ComplexRectangle<Real> boundary_arc,
	                     quest_qsvt::intervals::interval<Real> half_width)
			: center_root_{std::move(center_root)},
				unit_arc_{std::move(unit_arc)},
				boundary_point_{std::move(boundary_point)},
				boundary_arc_{std::move(boundary_arc)},
				half_width_{std::move(half_width)} {}

	[[nodiscard]] auto center_root() const noexcept
			-> ComplexRectangle<Real> const& {
		return center_root_;
	}
	[[nodiscard]] auto unit_arc() const noexcept
			-> ComplexRectangle<Real> const& {
		return unit_arc_;
	}
	[[nodiscard]] auto boundary_point() const noexcept
			-> ComplexRectangle<Real> const& {
		return boundary_point_;
	}
	[[nodiscard]] auto boundary_arc() const noexcept
			-> ComplexRectangle<Real> const& {
		return boundary_arc_;
	}
	[[nodiscard]] auto half_width() const noexcept
			-> quest_qsvt::intervals::interval<Real> const& {
		return half_width_;
	}

 private:
	ComplexRectangle<Real> center_root_;
	ComplexRectangle<Real> unit_arc_;
	ComplexRectangle<Real> boundary_point_;
	ComplexRectangle<Real> boundary_arc_;
	quest_qsvt::intervals::interval<Real> half_width_;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto enclose_dyadic_boundary_arc(
		std::complex<Real> center,
		Real radius,
		std::int64_t center_numerator,
		std::uint32_t denominator_power,
		quest_qsvt::intervals::interval<Real> const& rigorous_pi)
		-> std::expected<BoundaryArcEnclosure<Real>, Failure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	if (!std::isfinite(center.real()) || !std::isfinite(center.imag()) ||
	    !std::isfinite(radius) || radius < Real{} || denominator_power >= 63 ||
	    rigorous_pi.is_empty() || !std::isfinite(rigorous_pi.lower_unchecked()) ||
	    !std::isfinite(rigorous_pi.upper_unchecked()) ||
	    rigorous_pi.lower_unchecked() <= Real{3} ||
	    rigorous_pi.upper_unchecked() >= Real{4}) {
		return std::unexpected(Failure::InvalidInput);
	}
	auto root =
			spectral::dyadic_root_of_unity<Real>(center_numerator, denominator_power);
	if (!root) {
		return std::unexpected(implementation::map_failure(root.error()));
	}
	return with_upward_rounding(
			spectral::implementation::standard_rounding_control{},
			[&]() -> std::expected<BoundaryArcEnclosure<Real>, Failure> {
				auto const denominator =
						spectral::implementation::integer_interval<Real>(
								static_cast<std::int64_t>(std::uint64_t{1}
		                                      << denominator_power));
				auto const h = (Interval::point(Real{2}) * rigorous_pi) / denominator;
				if (h.is_empty() || !std::isfinite(h.upper_unchecked())) {
					return std::unexpected(Failure::OutwardArithmeticFailure);
				}
				auto const hu = h.upper_unchecked();
				auto const signed_width = Interval{-hu, hu};
				auto const remainder_radius =
						(Interval::point(hu) * Interval::point(hu)) /
						Interval::point(Real{2});
				auto const remainder = Interval{-remainder_radius.upper_unchecked(),
		                                    remainder_radius.upper_unchecked()};
				auto const unit_bounds = Interval{Real{-1}, Real{1}};
				auto const real = quest_qsvt::intervals::intersection(
						root->real() + ((-root->imaginary()) * signed_width) + remainder,
						unit_bounds);
				auto const imaginary = quest_qsvt::intervals::intersection(
						root->imaginary() + (root->real() * signed_width) + remainder,
						unit_bounds);
				auto const unit_arc = ComplexRectangle<Real>{real, imaginary};
				auto const center_rectangle =
						spectral::implementation::rectangle_point(center);
				auto const radius_interval = Interval::point(radius);
				auto const boundary_point = implementation::add(
						center_rectangle, implementation::scale(*root, radius_interval));
				auto const boundary_arc = implementation::add(
						center_rectangle, implementation::scale(unit_arc, radius_interval));
				if (!implementation::finite(unit_arc) ||
		        !implementation::finite(boundary_point) ||
		        !implementation::finite(boundary_arc)) {
					return std::unexpected(Failure::OutwardArithmeticFailure);
				}
				return BoundaryArcEnclosure<Real>{std::move(*root), unit_arc,
		                                      boundary_point, boundary_arc, h};
			});
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto enclose_dyadic_boundary_arc(std::complex<Real> center,
                                               Real radius,
                                               std::int64_t center_numerator,
                                               std::uint32_t denominator_power)
		-> std::expected<BoundaryArcEnclosure<Real>, Failure> {
	auto pi = spectral::rigorous_pi<Real>();
	if (!pi) {
		return std::unexpected(implementation::map_failure(pi.error()));
	}
	return enclose_dyadic_boundary_arc(center, radius, center_numerator,
	                                   denominator_power, *pi);
}

enum class RangeStatus : std::uint8_t { Enclosed, NeedsSubdivision };

template <quest_qsvt::intervals::production_interval_endpoint Real>
class RectangularRange final {
 public:
	RectangularRange(RangeStatus status,
	                 std::optional<ComplexRectangle<Real>> enclosure)
			: status_{status}, enclosure_{std::move(enclosure)} {}
	[[nodiscard]] constexpr auto status() const noexcept -> RangeStatus {
		return status_;
	}
	[[nodiscard]] auto enclosure() const noexcept
			-> std::optional<ComplexRectangle<Real>> const& {
		return enclosure_;
	}

 private:
	RangeStatus status_{};
	std::optional<ComplexRectangle<Real>> enclosure_;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto enclose_rectangular_range(
		std::span<ComplexRectangle<Real> const> coefficients,
		int first_exponent,
		ComplexRectangle<Real> const& z)
		-> std::expected<RectangularRange<Real>, Failure> {
	if (coefficients.empty() || !implementation::finite(z)) {
		return std::unexpected(Failure::InvalidSupport);
	}
	return with_upward_rounding(
			spectral::implementation::standard_rounding_control{},
			[&]() -> std::expected<RectangularRange<Real>, Failure> {
				auto result = coefficients.back();
				for (auto index = coefficients.size() - 1; index != 0; --index) {
					result = implementation::add(implementation::multiply(result, z),
			                                 coefficients[index - 1]);
					if (!implementation::finite(result)) {
						return std::unexpected(Failure::OutwardArithmeticFailure);
					}
				}
				if (first_exponent != 0) {
					auto const magnitude =
							first_exponent > 0
									? static_cast<std::uint64_t>(first_exponent)
									: static_cast<std::uint64_t>(
												-(static_cast<std::int64_t>(first_exponent) + 1)) +
												1;
					auto factor_base = z;
					if (first_exponent < 0) {
						auto inverse = implementation::reciprocal(z);
						if (!inverse && inverse.error() == Failure::NeedsSubdivision) {
							return RectangularRange<Real>{RangeStatus::NeedsSubdivision,
					                                  std::nullopt};
						}
						if (!inverse) {
							return std::unexpected(inverse.error());
						}
						factor_base = *inverse;
					}
					auto factor = implementation::rectangle_power(factor_base, magnitude);
					if (!factor) {
						return std::unexpected(factor.error());
					}
					result = implementation::multiply(result, *factor);
				}
				if (!implementation::finite(result)) {
					return std::unexpected(Failure::OutwardArithmeticFailure);
				}
				return RectangularRange<Real>{RangeStatus::Enclosed, std::move(result)};
			});
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto magnitude_upper(ComplexRectangle<Real> const& value)
		-> std::expected<Real, Failure> {
	return with_upward_rounding(
			spectral::implementation::standard_rounding_control{},
			[&]() -> std::expected<Real, Failure> {
				auto magnitude = implementation::magnitude_enclosure(value);
				if (!magnitude) {
					return std::unexpected(magnitude.error());
				}
				return magnitude->upper_unchecked();
			});
}

}  // namespace qsp_tools::polynomial::detail::general_disc

#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cfenv>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <new>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

#include "disc_norm_spectral.hpp"

namespace qsp_tools::polynomial::detail::spectral {

/** Return one verified dyadic root without materialising a full root table. */
template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto dyadic_root_of_unity(std::int64_t numerator,
                                        std::uint32_t denominator_power)
		-> std::expected<ComplexRectangle<Real>, Failure> {
	using Rectangle = ComplexRectangle<Real>;
	using implementation::conjugate;
	using implementation::finite;
	using implementation::half_angle;
	using implementation::multiply;
	using implementation::rectangle_point;

	return with_upward_rounding(
			implementation::standard_rounding_control{},
			[&]() -> std::expected<Rectangle, Failure> {
				if (denominator_power == 0) {
					return rectangle_point(std::complex<Real>{Real{1}, Real{}});
				}

				auto residue = std::uint64_t{};
				auto conjugate_result = false;
				if (denominator_power < 64) {
					auto const period = std::uint64_t{1} << denominator_power;
					residue = implementation::signed_residue_u64(numerator, period);
					if (residue > period / 2) {
						residue = period - residue;
						conjugate_result = true;
					}
				} else if (numerator < 0) {
					residue = static_cast<std::uint64_t>(-(numerator + 1)) + 1;
					conjugate_result = true;
				} else {
					residue = static_cast<std::uint64_t>(numerator);
				}
				if (residue == 0) {
					return rectangle_point(std::complex<Real>{Real{1}, Real{}});
				}
				if (denominator_power <= 64 &&
		        residue == (std::uint64_t{1} << (denominator_power - 1))) {
					return rectangle_point(std::complex<Real>{Real{-1}, Real{}});
				}

				auto result = rectangle_point(std::complex<Real>{Real{1}, Real{}});
				auto primitive = rectangle_point(std::complex<Real>{Real{}, Real{1}});
				for (auto primitive_power = std::uint32_t{2};; ++primitive_power) {
					auto const bit_position = denominator_power - primitive_power;
					if (bit_position < 64 &&
			        (residue & (std::uint64_t{1} << bit_position)) != 0U) {
						result = multiply(result, primitive);
						if (!finite(result)) {
							return std::unexpected(Failure::OutwardArithmeticFailure);
						}
					}
					if (primitive_power == denominator_power) {
						break;
					}
					auto next = half_angle(primitive);
					if (!next) {
						return std::unexpected(next.error());
					}
					primitive = std::move(*next);
				}
				return conjugate_result ? conjugate(result) : result;
			});
}

}  // namespace qsp_tools::polynomial::detail::spectral

namespace qsp_tools::polynomial::detail::adaptive_engine {
class CoverCommitter;
}

namespace qsp_tools::polynomial::detail::adaptive {

enum class Failure : std::uint8_t {
	InvalidGridSize,
	InvalidSupport,
	DirectedRoundingFailure,
	OutwardArithmeticFailure,
	ResourceOverflow,
	AllocationFailure,
	PrecisionStall
};

namespace implementation {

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

[[nodiscard]] constexpr auto binary_power_multiplication_work(
		std::uint64_t exponent) -> std::size_t {
	return exponent == 0 ? std::size_t{}
	                     : static_cast<std::size_t>(std::popcount(exponent) +
	                                                std::bit_width(exponent) - 1);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
using Interval = quest_qsvt::intervals::interval<Real>;

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto finite(Interval<Real> const& value) -> bool {
	return !value.is_empty() && std::isfinite(value.lower_unchecked()) &&
	       std::isfinite(value.upper_unchecked());
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto rectangle_magnitude(ComplexRectangle<Real> const& value)
		-> std::expected<Interval<Real>, Failure> {
	auto component_magnitude = [](Interval<Real> const& component) {
		auto const lower = component.contains(Real{})
		                       ? Real{}
		                       : std::min(std::fabs(component.lower_unchecked()),
		                                  std::fabs(component.upper_unchecked()));
		auto const upper = std::max(std::fabs(component.lower_unchecked()),
		                            std::fabs(component.upper_unchecked()));
		return Interval<Real>{lower, upper};
	};
	auto const real = component_magnitude(value.real());
	auto const imaginary = component_magnitude(value.imaginary());
	auto result =
			quest_qsvt::intervals::sqrt((real * real) + (imaginary * imaginary));
	if (!finite(result)) {
		return std::unexpected(Failure::OutwardArithmeticFailure);
	}
	return result;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto coefficient_magnitude(std::complex<Real> value)
		-> std::expected<Interval<Real>, Failure> {
	if (!std::isfinite(value.real()) || !std::isfinite(value.imag())) {
		return std::unexpected(Failure::OutwardArithmeticFailure);
	}
	return rectangle_magnitude(
			ComplexRectangle<Real>{Interval<Real>::point(value.real()),
	                           Interval<Real>::point(value.imag())});
}

template <quest_qsvt::intervals::production_interval_endpoint Real,
          typename Body>
[[nodiscard]] auto with_upward_rounding(Body&& body)
		-> std::invoke_result_t<Body&> {
	using Result = std::invoke_result_t<Body&>;
	auto control = spectral::implementation::standard_rounding_control{};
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

[[nodiscard]] inline auto map_failure(spectral::Failure failure) -> Failure {
	switch (failure) {
		case spectral::Failure::InvalidGridSize:
			return Failure::InvalidGridSize;
		case spectral::Failure::InvalidSupport:
			return Failure::InvalidSupport;
		case spectral::Failure::DirectedRoundingFailure:
			return Failure::DirectedRoundingFailure;
		case spectral::Failure::ResourceOverflow:
			return Failure::ResourceOverflow;
		case spectral::Failure::AllocationFailure:
			return Failure::AllocationFailure;
		case spectral::Failure::NonFiniteCoefficient:
		case spectral::Failure::OutwardArithmeticFailure:
		case spectral::Failure::MemoryLimit:
		case spectral::Failure::GridLimit:
		case spectral::Failure::WorkLimit:
			return Failure::OutwardArithmeticFailure;
	}
	return Failure::OutwardArithmeticFailure;
}

}  // namespace implementation

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto second_derivative_bound(
		std::span<std::complex<Real> const> coefficients,
		std::int64_t first_exponent)
		-> std::expected<quest_qsvt::intervals::interval<Real>, Failure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	return implementation::with_upward_rounding<Real>(
			[&]() -> std::expected<Interval, Failure> {
				auto result = Interval::point(Real{});
				for (auto index = std::size_t{}; index < coefficients.size(); ++index) {
					if (index > static_cast<std::size_t>(
													std::numeric_limits<std::int64_t>::max()) ||
			        first_exponent > std::numeric_limits<std::int64_t>::max() -
			                             static_cast<std::int64_t>(index)) {
						return std::unexpected(Failure::InvalidSupport);
					}
					auto const exponent =
							first_exponent + static_cast<std::int64_t>(index);
					auto const coefficient = coefficients[index];
					if (exponent == 0 ||
			        (coefficient.real() == Real{} && coefficient.imag() == Real{})) {
						continue;
					}
					auto magnitude = implementation::coefficient_magnitude(coefficient);
					if (!magnitude) {
						return std::unexpected(magnitude.error());
					}
					auto const exponent_interval =
							spectral::implementation::integer_interval<Real>(exponent);
					auto contribution =
							quest_qsvt::intervals::square(exponent_interval) * *magnitude;
					if (!implementation::finite(contribution)) {
						return std::unexpected(Failure::OutwardArithmeticFailure);
					}
					result = result + contribution;
					if (!implementation::finite(result)) {
						return std::unexpected(Failure::OutwardArithmeticFailure);
					}
				}
				return result;
			});
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto second_derivative_bound(
		std::span<ComplexRectangle<Real> const> coefficients,
		std::int64_t first_exponent)
		-> std::expected<quest_qsvt::intervals::interval<Real>, Failure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	return implementation::with_upward_rounding<Real>(
			[&]() -> std::expected<Interval, Failure> {
				auto result = Interval::point(Real{});
				for (auto index = std::size_t{}; index < coefficients.size(); ++index) {
					if (index > static_cast<std::size_t>(
													std::numeric_limits<std::int64_t>::max()) ||
			        first_exponent > std::numeric_limits<std::int64_t>::max() -
			                             static_cast<std::int64_t>(index)) {
						return std::unexpected(Failure::InvalidSupport);
					}
					auto const exponent =
							first_exponent + static_cast<std::int64_t>(index);
					auto const& coefficient = coefficients[index];
					auto const exact_zero =
							coefficient.real().lower_unchecked() == Real{} &&
							coefficient.real().upper_unchecked() == Real{} &&
							coefficient.imaginary().lower_unchecked() == Real{} &&
							coefficient.imaginary().upper_unchecked() == Real{};
					if (exponent == 0 || exact_zero) {
						continue;
					}
					auto magnitude = implementation::rectangle_magnitude(coefficient);
					if (!magnitude) {
						return std::unexpected(magnitude.error());
					}
					auto const exponent_interval =
							spectral::implementation::integer_interval<Real>(exponent);
					auto contribution =
							quest_qsvt::intervals::square(exponent_interval) * *magnitude;
					if (!implementation::finite(contribution)) {
						return std::unexpected(Failure::OutwardArithmeticFailure);
					}
					result = result + contribution;
					if (!implementation::finite(result)) {
						return std::unexpected(Failure::OutwardArithmeticFailure);
					}
				}
				return result;
			});
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto taylor_arc_upper(
		ComplexRectangle<Real> const& value,
		ComplexRectangle<Real> const& derivative,
		quest_qsvt::intervals::interval<Real> const& second_derivative_bound,
		quest_qsvt::intervals::interval<Real> const& half_width)
		-> std::expected<quest_qsvt::intervals::interval<Real>, Failure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	return implementation::with_upward_rounding<Real>(
			[&]() -> std::expected<Interval, Failure> {
				if (!implementation::finite(second_derivative_bound) ||
		        !implementation::finite(half_width) ||
		        second_derivative_bound.lower_unchecked() < Real{} ||
		        half_width.lower_unchecked() < Real{}) {
					return std::unexpected(Failure::OutwardArithmeticFailure);
				}
				auto const h = Interval::point(half_width.upper_unchecked());
				auto const scaled = ComplexRectangle<Real>{derivative.real() * h,
		                                               derivative.imaginary() * h};
				auto const left =
						ComplexRectangle<Real>{value.real() - scaled.real(),
		                               value.imaginary() - scaled.imaginary()};
				auto const right =
						ComplexRectangle<Real>{value.real() + scaled.real(),
		                               value.imaginary() + scaled.imaginary()};
				auto left_magnitude = implementation::rectangle_magnitude(left);
				auto right_magnitude = implementation::rectangle_magnitude(right);
				if (!left_magnitude || !right_magnitude) {
					return std::unexpected(Failure::OutwardArithmeticFailure);
				}
				auto linear = Interval{std::max(left_magnitude->lower_unchecked(),
		                                    right_magnitude->lower_unchecked()),
		                           std::max(left_magnitude->upper_unchecked(),
		                                    right_magnitude->upper_unchecked())};
				auto const remainder =
						Interval::point(Real{0.5}) * second_derivative_bound * h * h;
				auto result = linear + remainder;
				if (!implementation::finite(result)) {
					return std::unexpected(Failure::OutwardArithmeticFailure);
				}
				return result;
			});
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto bernstein_global_upper(
		quest_qsvt::intervals::interval<Real> const& sample_upper,
		std::int64_t first_exponent,
		std::int64_t last_exponent,
		std::size_t grid_size,
		quest_qsvt::intervals::interval<Real> const& pi)
		-> std::expected<std::optional<quest_qsvt::intervals::interval<Real>>,
                     Failure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	return implementation::with_upward_rounding<Real>(
			[&]() -> std::expected<std::optional<Interval>, Failure> {
				if (last_exponent < first_exponent || grid_size == 0 ||
		        !implementation::finite(sample_upper) ||
		        !implementation::finite(pi) ||
		        sample_upper.lower_unchecked() < Real{}) {
					return std::unexpected(Failure::InvalidSupport);
				}
				auto const span = static_cast<std::uint64_t>(last_exponent) -
		                      static_cast<std::uint64_t>(first_exponent);
				if (span > static_cast<std::uint64_t>(
											 std::numeric_limits<std::int64_t>::max()) ||
		        grid_size > static_cast<std::size_t>(
														std::numeric_limits<std::int64_t>::max())) {
					return std::unexpected(Failure::ResourceOverflow);
				}
				auto const degree = spectral::implementation::integer_interval<Real>(
						static_cast<std::int64_t>(span));
				auto const grid = spectral::implementation::integer_interval<Real>(
						static_cast<std::int64_t>(grid_size));
				auto denominator = Interval::point(Real{1}) - ((degree * pi) / grid);
				if (!implementation::finite(denominator)) {
					return std::unexpected(Failure::OutwardArithmeticFailure);
				}
				if (denominator.lower_unchecked() <= Real{}) {
					return std::optional<Interval>{};
				}
				auto result = sample_upper / denominator;
				if (!implementation::finite(result)) {
					return std::unexpected(Failure::OutwardArithmeticFailure);
				}
				return std::optional<Interval>{result};
			});
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto tail_corrected_sample_lower(
		quest_qsvt::intervals::interval<Real> const& retained_sample,
		Real tail_upper) -> std::expected<Real, Failure> {
	using Interval = quest_qsvt::intervals::interval<Real>;
	return implementation::with_upward_rounding<Real>(
			[&]() -> std::expected<Real, Failure> {
				if (!implementation::finite(retained_sample) ||
		        !std::isfinite(tail_upper) || tail_upper < Real{}) {
					return std::unexpected(Failure::OutwardArithmeticFailure);
				}
				auto const corrected = retained_sample - Interval::point(tail_upper);
				return std::max(Real{}, corrected.lower_unchecked());
			});
}

enum class TransitionKind : std::uint8_t { DirectSplit, UniformRebuild };
enum class UpperEvidenceSource : std::uint8_t {
	Taylor,
	Bernstein,
	TaylorBernsteinTie
};

class TransitionDecision {
 public:
	TransitionDecision(TransitionKind kind,
	                   std::size_t direct_work_units,
	                   std::size_t rebuild_work_units)
			: kind_{kind},
				direct_work_units_{direct_work_units},
				rebuild_work_units_{rebuild_work_units} {}

	[[nodiscard]] constexpr auto kind() const noexcept -> TransitionKind {
		return kind_;
	}
	[[nodiscard]] constexpr auto direct_work_units() const noexcept
			-> std::size_t {
		return direct_work_units_;
	}
	[[nodiscard]] constexpr auto rebuild_work_units() const noexcept
			-> std::size_t {
		return rebuild_work_units_;
	}

 private:
	TransitionKind kind_{};
	std::size_t direct_work_units_{};
	std::size_t rebuild_work_units_{};
};

[[nodiscard]] inline auto select_transition(
		std::size_t retained_coefficient_count,
		std::size_t current_grid_size,
		std::size_t competitive_parent_count,
		UpperEvidenceSource upper_source = UpperEvidenceSource::Taylor,
		std::int64_t first_exponent = 0)
		-> std::expected<TransitionDecision, Failure> {
	auto four_coefficients = implementation::checked_multiply(
			retained_coefficient_count, std::size_t{4});
	if (!four_coefficients) {
		return std::unexpected(four_coefficients.error());
	}
	auto direct = implementation::checked_multiply(competitive_parent_count,
	                                               *four_coefficients);
	if (!direct) {
		return std::unexpected(direct.error());
	}
	auto const exponent_magnitude =
			first_exponent >= 0 ? static_cast<std::uint64_t>(first_exponent)
													: static_cast<std::uint64_t>(-(first_exponent + 1)) +
																std::uint64_t{1};
	auto const power_work =
			implementation::binary_power_multiplication_work(exponent_magnitude);
	auto origin_per_parent =
			implementation::checked_multiply(power_work, std::size_t{2});
	auto origin_work = origin_per_parent
	                       ? implementation::checked_multiply(
															 competitive_parent_count, *origin_per_parent)
	                       : std::expected<std::size_t, Failure>{
															 std::unexpected(Failure::ResourceOverflow)};
	if (!origin_per_parent || !origin_work) {
		return std::unexpected(Failure::ResourceOverflow);
	}
	direct = implementation::checked_add(*direct, *origin_work);
	if (!direct) {
		return std::unexpected(direct.error());
	}
	auto next_grid =
			implementation::checked_multiply(current_grid_size, std::size_t{2});
	if (!next_grid || *next_grid == 0 || !std::has_single_bit(*next_grid)) {
		return std::unexpected(Failure::ResourceOverflow);
	}
	auto const levels = static_cast<std::size_t>(std::bit_width(*next_grid)) - 1;
	auto butterflies = implementation::checked_multiply(*next_grid, levels);
	if (!butterflies) {
		return std::unexpected(butterflies.error());
	}
	auto rebuild =
			implementation::checked_add(retained_coefficient_count, *butterflies);
	if (!rebuild) {
		return std::unexpected(rebuild.error());
	}
	rebuild = implementation::checked_add(*rebuild, *next_grid / 2);
	if (!rebuild) {
		return std::unexpected(rebuild.error());
	}
	rebuild = implementation::checked_add(*rebuild, *next_grid);
	if (!rebuild) {
		return std::unexpected(rebuild.error());
	}
	auto const direct_allowed = upper_source == UpperEvidenceSource::Taylor;
	auto const kind = direct_allowed && *direct < *rebuild
	                      ? TransitionKind::DirectSplit
	                      : TransitionKind::UniformRebuild;
	return TransitionDecision{kind, *direct, *rebuild};
}

class DyadicCoordinate {
 public:
	constexpr DyadicCoordinate(std::int64_t numerator,
	                           std::uint32_t denominator_power)
			: numerator_{numerator}, denominator_power_{denominator_power} {}

	[[nodiscard]] constexpr auto numerator() const noexcept -> std::int64_t {
		return numerator_;
	}
	[[nodiscard]] constexpr auto denominator_power() const noexcept
			-> std::uint32_t {
		return denominator_power_;
	}

	friend constexpr auto operator==(DyadicCoordinate left,
	                                 DyadicCoordinate right) noexcept -> bool {
		while (left.denominator_power_ > 0 && (left.numerator_ % 2) == 0) {
			left.numerator_ /= 2;
			--left.denominator_power_;
		}
		while (right.denominator_power_ > 0 && (right.numerator_ % 2) == 0) {
			right.numerator_ /= 2;
			--right.denominator_power_;
		}
		return left.numerator_ == right.numerator_ &&
		       left.denominator_power_ == right.denominator_power_;
	}

 private:
	std::int64_t numerator_{};
	std::uint32_t denominator_power_{};
};

class DyadicCell {
 public:
	constexpr DyadicCell(std::int64_t center_numerator,
	                     std::uint32_t denominator_power,
	                     std::uint64_t lineage)
			: center_numerator_{center_numerator},
				denominator_power_{denominator_power},
				lineage_{lineage} {}

	[[nodiscard]] constexpr auto center_numerator() const noexcept
			-> std::int64_t {
		return center_numerator_;
	}
	[[nodiscard]] constexpr auto denominator_power() const noexcept
			-> std::uint32_t {
		return denominator_power_;
	}
	[[nodiscard]] constexpr auto lineage() const noexcept -> std::uint64_t {
		return lineage_;
	}
	[[nodiscard]] constexpr auto left() const noexcept -> DyadicCoordinate {
		return {center_numerator_ - 1, denominator_power_};
	}
	[[nodiscard]] constexpr auto right() const noexcept -> DyadicCoordinate {
		return {center_numerator_ + 1, denominator_power_};
	}

	friend constexpr auto operator==(DyadicCell const&, DyadicCell const&)
			-> bool = default;

 private:
	std::int64_t center_numerator_{};
	std::uint32_t denominator_power_{};
	std::uint64_t lineage_{};
};

struct InitialDyadicCellTransform {
	std::uint32_t denominator_power{};

	[[nodiscard]] constexpr auto operator()(std::size_t index) const noexcept
			-> DyadicCell {
		return {2 * static_cast<std::int64_t>(index), denominator_power,
		        static_cast<std::uint64_t>(index)};
	}
};

using InitialDyadicCellIndices =
		std::ranges::iota_view<std::size_t, std::size_t>;
using InitialDyadicCells =
		std::ranges::transform_view<InitialDyadicCellIndices,
                                InitialDyadicCellTransform>;

[[nodiscard]] inline auto initial_dyadic_cells(std::size_t grid_size)
		-> std::expected<InitialDyadicCells, Failure> {
	if (grid_size == 0 || !std::has_single_bit(grid_size)) {
		return std::unexpected(Failure::InvalidGridSize);
	}
	auto const final_index = grid_size - 1;
	if (!std::in_range<std::int64_t>(final_index) ||
	    static_cast<std::int64_t>(final_index) >
	        std::numeric_limits<std::int64_t>::max() / 2 ||
	    !std::in_range<std::uint64_t>(final_index)) {
		return std::unexpected(Failure::InvalidGridSize);
	}
	auto const width = std::bit_width(grid_size);
	if (!std::in_range<std::uint32_t>(width)) {
		return std::unexpected(Failure::InvalidGridSize);
	}
	return InitialDyadicCells{
			InitialDyadicCellIndices{std::size_t{}, grid_size},
			InitialDyadicCellTransform{static_cast<std::uint32_t>(width)}};
}

[[nodiscard]] inline auto split_dyadic_cell(
		DyadicCell const& parent,
		std::array<std::uint64_t, 2> child_lineages)
		-> std::expected<std::array<DyadicCell, 2>, Failure> {
	if (parent.denominator_power() >= 62 ||
	    parent.center_numerator() <
	        (std::numeric_limits<std::int64_t>::min() + 1) / 2 ||
	    parent.center_numerator() >
	        (std::numeric_limits<std::int64_t>::max() - 1) / 2) {
		return std::unexpected(Failure::PrecisionStall);
	}
	auto const doubled = parent.center_numerator() * 2;
	auto const power = parent.denominator_power() + 1;
	return std::array{DyadicCell{doubled - 1, power, child_lineages[0]},
	                  DyadicCell{doubled + 1, power, child_lineages[1]}};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
struct Arc {
	DyadicCell cell{0, 0, 0};
	ComplexRectangle<Real> value{
			quest_qsvt::intervals::interval<Real>::point(Real{}),
			quest_qsvt::intervals::interval<Real>::point(Real{})};
	ComplexRectangle<Real> derivative{
			quest_qsvt::intervals::interval<Real>::point(Real{}),
			quest_qsvt::intervals::interval<Real>::point(Real{})};
	quest_qsvt::intervals::interval<Real> upper{
			quest_qsvt::intervals::interval<Real>::point(Real{})};
	Real sample_lower{};
	Real sample_upper{};
	UpperEvidenceSource upper_source{UpperEvidenceSource::Taylor};
	std::size_t heap_position{};
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
struct PendingChild {
	Arc<Real> arc{};
	std::size_t parent_id{};
	std::size_t ordinal{};
};

/** Exact caller-owned completion slot for one centered direct task. */
template <quest_qsvt::intervals::production_interval_endpoint Real>
using DirectTaskResult = std::expected<PendingChild<Real>, SupNormFailure>;

struct AdaptiveLedgerSnapshot {
	SupNormWorkCounters work{};
	SupNormMemoryCounters memory{};
	std::size_t retained_coefficient_count{};
	std::size_t current_live_arcs{};
	std::size_t historical_peak_bytes{};
	std::size_t arc_pool_capacity{};
	std::size_t heap_capacity{};

	friend constexpr auto operator==(AdaptiveLedgerSnapshot const& left,
	                                 AdaptiveLedgerSnapshot const& right)
			-> bool {
		auto const& a = left.work;
		auto const& b = right.work;
		auto const work_equal =
				a.total_work_units == b.total_work_units &&
				a.adaptive_work_units == b.adaptive_work_units &&
				a.coefficient_scans == b.coefficient_scans &&
				a.adaptive_coefficient_scans == b.adaptive_coefficient_scans &&
				a.native_recurrence_steps == b.native_recurrence_steps &&
				a.adaptive_native_recurrence_steps ==
						b.adaptive_native_recurrence_steps &&
				a.point_evaluations == b.point_evaluations &&
				a.adaptive_point_evaluations == b.adaptive_point_evaluations &&
				a.interval_operations == b.interval_operations &&
				a.adaptive_interval_operations == b.adaptive_interval_operations &&
				a.exact_geometry_proofs == b.exact_geometry_proofs &&
				a.fft_twiddles == b.fft_twiddles &&
				a.fft_butterflies == b.fft_butterflies &&
				a.arcs_constructed == b.arcs_constructed &&
				a.arcs_evaluated == b.arcs_evaluated &&
				a.arc_refinements == b.arc_refinements &&
				a.uniform_rebuilds == b.uniform_rebuilds &&
				a.initial_grid_size == b.initial_grid_size &&
				a.final_grid_size == b.final_grid_size &&
				a.largest_grid_size == b.largest_grid_size &&
				a.current_live_arcs == b.current_live_arcs &&
				a.peak_live_arcs == b.peak_live_arcs;
		auto const& c = left.memory;
		auto const& d = right.memory;
		auto const memory_equal =
				c.source_coefficient_payload_bytes ==
						d.source_coefficient_payload_bytes &&
				c.logical_workspace_peak_bytes == d.logical_workspace_peak_bytes &&
				c.prepared_coefficient_bytes == d.prepared_coefficient_bytes &&
				c.fft_buffer_bytes == d.fft_buffer_bytes &&
				c.fft_scratch_bytes == d.fft_scratch_bytes &&
				c.twiddle_table_bytes == d.twiddle_table_bytes &&
				c.arc_pool_bytes == d.arc_pool_bytes &&
				c.heap_id_bytes == d.heap_id_bytes &&
				c.pending_child_bytes == d.pending_child_bytes &&
				c.transition_index_bytes == d.transition_index_bytes;
		return work_equal && memory_equal &&
		       left.retained_coefficient_count ==
		           right.retained_coefficient_count &&
		       left.current_live_arcs == right.current_live_arcs &&
		       left.historical_peak_bytes == right.historical_peak_bytes &&
		       left.arc_pool_capacity == right.arc_pool_capacity &&
		       left.heap_capacity == right.heap_capacity;
	}
};

enum class AdaptiveTransitionAction : std::uint8_t {
	InitialBuild,
	DirectBatch,
	UniformRebuild
};

class AdaptiveEvidenceCertificate {
 public:
	[[nodiscard]] static constexpr auto initial(AdaptiveLedgerSnapshot snapshot)
			-> AdaptiveEvidenceCertificate {
		return AdaptiveEvidenceCertificate{AdaptiveTransitionAction::InitialBuild,
		                                   snapshot,
		                                   std::nullopt,
		                                   std::nullopt,
		                                   snapshot,
		                                   snapshot};
	}

	[[nodiscard]] static constexpr auto rejected_transition(
			AdaptiveTransitionAction action,
			AdaptiveLedgerSnapshot report_base,
			AdaptiveLedgerSnapshot retained,
			AdaptiveLedgerSnapshot prospective) -> AdaptiveEvidenceCertificate {
		return AdaptiveEvidenceCertificate{action,      retained,     retained,
		                                   prospective, std::nullopt, report_base};
	}

	[[nodiscard]] constexpr auto with_reported_snapshot(
			AdaptiveLedgerSnapshot reported) const -> AdaptiveEvidenceCertificate {
		auto result = *this;
		result.snapshot_ = reported;
		return result;
	}

	[[nodiscard]] constexpr auto snapshot() const noexcept
			-> AdaptiveLedgerSnapshot const& {
		return snapshot_;
	}
	[[nodiscard]] constexpr auto prospective_snapshot() const noexcept
			-> std::optional<AdaptiveLedgerSnapshot> const& {
		return prospective_snapshot_;
	}
	[[nodiscard]] constexpr auto retained_snapshot() const noexcept
			-> std::optional<AdaptiveLedgerSnapshot> const& {
		return retained_snapshot_;
	}
	[[nodiscard]] constexpr auto committed_snapshot() const noexcept
			-> std::optional<AdaptiveLedgerSnapshot> const& {
		return committed_snapshot_;
	}
	[[nodiscard]] constexpr auto report_base_snapshot() const noexcept
			-> AdaptiveLedgerSnapshot const& {
		return report_base_snapshot_;
	}
	[[nodiscard]] constexpr auto action() const noexcept
			-> AdaptiveTransitionAction {
		return action_;
	}

 private:
	[[nodiscard]] static constexpr auto committed_transition(
			AdaptiveTransitionAction action,
			AdaptiveLedgerSnapshot retained,
			AdaptiveLedgerSnapshot committed) -> AdaptiveEvidenceCertificate {
		return AdaptiveEvidenceCertificate{action,       committed, retained,
		                                   std::nullopt, committed, committed};
	}

	constexpr AdaptiveEvidenceCertificate(
			AdaptiveTransitionAction action,
			AdaptiveLedgerSnapshot snapshot,
			std::optional<AdaptiveLedgerSnapshot> retained_snapshot,
			std::optional<AdaptiveLedgerSnapshot> prospective_snapshot,
			std::optional<AdaptiveLedgerSnapshot> committed_snapshot,
			AdaptiveLedgerSnapshot report_base_snapshot)
			: action_{action},
				snapshot_{snapshot},
				retained_snapshot_{retained_snapshot},
				prospective_snapshot_{prospective_snapshot},
				committed_snapshot_{committed_snapshot},
				report_base_snapshot_{report_base_snapshot} {}

	AdaptiveTransitionAction action_{AdaptiveTransitionAction::InitialBuild};
	AdaptiveLedgerSnapshot snapshot_{};
	std::optional<AdaptiveLedgerSnapshot> retained_snapshot_;
	std::optional<AdaptiveLedgerSnapshot> prospective_snapshot_;
	std::optional<AdaptiveLedgerSnapshot> committed_snapshot_;
	AdaptiveLedgerSnapshot report_base_snapshot_{};

	friend class qsp_tools::polynomial::detail::adaptive_engine::CoverCommitter;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
class MemoryTimeline {
 public:
	constexpr MemoryTimeline(std::size_t retained_coefficient_count,
	                         std::size_t current_live_arcs,
	                         std::size_t historical_peak_bytes)
			: retained_coefficient_count_{retained_coefficient_count},
				current_live_arcs_{current_live_arcs},
				historical_peak_bytes_{historical_peak_bytes},
				arc_pool_capacity_{current_live_arcs},
				heap_capacity_{current_live_arcs} {}

	constexpr MemoryTimeline(std::size_t retained_coefficient_count,
	                         std::size_t current_live_arcs,
	                         std::size_t historical_peak_bytes,
	                         std::size_t arc_pool_capacity,
	                         std::size_t heap_capacity)
			: retained_coefficient_count_{retained_coefficient_count},
				current_live_arcs_{current_live_arcs},
				historical_peak_bytes_{historical_peak_bytes},
				arc_pool_capacity_{arc_pool_capacity},
				heap_capacity_{heap_capacity} {}

	[[nodiscard]] constexpr auto retained_coefficient_count() const noexcept
			-> std::size_t {
		return retained_coefficient_count_;
	}
	[[nodiscard]] constexpr auto current_live_arcs() const noexcept
			-> std::size_t {
		return current_live_arcs_;
	}
	[[nodiscard]] constexpr auto historical_peak_bytes() const noexcept
			-> std::size_t {
		return historical_peak_bytes_;
	}
	[[nodiscard]] constexpr auto arc_pool_capacity() const noexcept
			-> std::size_t {
		return arc_pool_capacity_;
	}
	[[nodiscard]] constexpr auto heap_capacity() const noexcept -> std::size_t {
		return heap_capacity_;
	}

 private:
	std::size_t retained_coefficient_count_{};
	std::size_t current_live_arcs_{};
	std::size_t historical_peak_bytes_{};
	std::size_t arc_pool_capacity_{};
	std::size_t heap_capacity_{};
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
class DirectMemoryProjection {
 public:
	constexpr DirectMemoryProjection(std::size_t staged_live_arcs,
	                                 std::size_t committed_live_arcs,
	                                 std::size_t pool_capacity,
	                                 std::size_t heap_capacity,
	                                 std::size_t pool_bytes,
	                                 std::size_t heap_bytes,
	                                 std::size_t pending_child_bytes,
	                                 std::size_t transition_index_bytes,
	                                 bool grows_storage,
	                                 std::size_t required_peak_bytes)
			: staged_live_arcs_{staged_live_arcs},
				committed_live_arcs_{committed_live_arcs},
				pool_capacity_{pool_capacity},
				heap_capacity_{heap_capacity},
				pool_bytes_{pool_bytes},
				heap_bytes_{heap_bytes},
				pending_child_bytes_{pending_child_bytes},
				transition_index_bytes_{transition_index_bytes},
				grows_storage_{grows_storage},
				required_peak_bytes_{required_peak_bytes} {}

	[[nodiscard]] constexpr auto staged_live_arcs() const noexcept
			-> std::size_t {
		return staged_live_arcs_;
	}
	[[nodiscard]] constexpr auto committed_live_arcs() const noexcept
			-> std::size_t {
		return committed_live_arcs_;
	}
	[[nodiscard]] constexpr auto pool_bytes() const noexcept -> std::size_t {
		return pool_bytes_;
	}
	[[nodiscard]] constexpr auto pool_capacity() const noexcept -> std::size_t {
		return pool_capacity_;
	}
	[[nodiscard]] constexpr auto heap_capacity() const noexcept -> std::size_t {
		return heap_capacity_;
	}
	[[nodiscard]] constexpr auto heap_bytes() const noexcept -> std::size_t {
		return heap_bytes_;
	}
	[[nodiscard]] constexpr auto pending_child_bytes() const noexcept
			-> std::size_t {
		return pending_child_bytes_;
	}
	[[nodiscard]] constexpr auto transition_index_bytes() const noexcept
			-> std::size_t {
		return transition_index_bytes_;
	}
	[[nodiscard]] constexpr auto grows_storage() const noexcept -> bool {
		return grows_storage_;
	}
	[[nodiscard]] constexpr auto required_peak_bytes() const noexcept
			-> std::size_t {
		return required_peak_bytes_;
	}
	[[nodiscard]] constexpr auto admitted_by(std::size_t cap) const noexcept
			-> bool {
		return required_peak_bytes_ <= cap;
	}

 private:
	std::size_t staged_live_arcs_{};
	std::size_t committed_live_arcs_{};
	std::size_t pool_capacity_{};
	std::size_t heap_capacity_{};
	std::size_t pool_bytes_{};
	std::size_t heap_bytes_{};
	std::size_t pending_child_bytes_{};
	std::size_t transition_index_bytes_{};
	bool grows_storage_{};
	std::size_t required_peak_bytes_{};
};

[[nodiscard]] inline auto grown_capacity(std::size_t current,
                                         std::size_t required)
		-> std::expected<std::size_t, Failure> {
	if (required <= current) {
		return current;
	}
	auto const increment = std::max(std::size_t{1}, current / 2);
	auto candidate = implementation::checked_add(current, increment);
	if (!candidate) {
		// Near the endpoint, exact required capacity remains preferable to a
		// spurious overflow from the amortized-growth preference.
		return required;
	}
	return std::max(required, *candidate);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
class RebuildMemoryProjection {
 public:
	constexpr RebuildMemoryProjection(std::size_t staged_live_arcs,
	                                  std::size_t committed_live_arcs,
	                                  std::size_t pool_capacity,
	                                  std::size_t heap_capacity,
	                                  std::size_t required_peak_bytes)
			: staged_live_arcs_{staged_live_arcs},
				committed_live_arcs_{committed_live_arcs},
				pool_capacity_{pool_capacity},
				heap_capacity_{heap_capacity},
				required_peak_bytes_{required_peak_bytes} {}

	[[nodiscard]] constexpr auto staged_live_arcs() const noexcept
			-> std::size_t {
		return staged_live_arcs_;
	}
	[[nodiscard]] constexpr auto committed_live_arcs() const noexcept
			-> std::size_t {
		return committed_live_arcs_;
	}
	[[nodiscard]] constexpr auto pool_capacity() const noexcept -> std::size_t {
		return pool_capacity_;
	}
	[[nodiscard]] constexpr auto heap_capacity() const noexcept -> std::size_t {
		return heap_capacity_;
	}
	[[nodiscard]] constexpr auto required_peak_bytes() const noexcept
			-> std::size_t {
		return required_peak_bytes_;
	}
	[[nodiscard]] constexpr auto admitted_by(std::size_t cap) const noexcept
			-> bool {
		return required_peak_bytes_ <= cap;
	}

 private:
	std::size_t staged_live_arcs_{};
	std::size_t committed_live_arcs_{};
	std::size_t pool_capacity_{};
	std::size_t heap_capacity_{};
	std::size_t required_peak_bytes_{};
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto initial_memory_timeline(std::size_t retained_count,
                                           std::size_t grid_size)
		-> std::expected<MemoryTimeline<Real>, Failure> {
	if (retained_count == 0 || grid_size == 0 ||
	    !std::has_single_bit(grid_size)) {
		return std::unexpected(Failure::InvalidGridSize);
	}
	auto prepared = implementation::checked_multiply(
			retained_count, sizeof(ComplexRectangle<Real>));
	auto fft = implementation::checked_multiply(
			grid_size, 2 * sizeof(ComplexRectangle<Real>));
	auto twiddles = implementation::checked_multiply(
			grid_size / 2, sizeof(ComplexRectangle<Real>));
	auto cover = implementation::checked_multiply(
			grid_size, sizeof(Arc<Real>) + sizeof(std::size_t));
	if (!prepared || !fft || !twiddles || !cover) {
		return std::unexpected(Failure::ResourceOverflow);
	}
	auto fft_phase = implementation::checked_add(*prepared, *fft);
	auto cover_phase = implementation::checked_add(*prepared, *fft);
	if (!fft_phase || !cover_phase) {
		return std::unexpected(Failure::ResourceOverflow);
	}
	fft_phase = implementation::checked_add(*fft_phase, *twiddles);
	cover_phase = implementation::checked_add(*cover_phase, *cover);
	if (!fft_phase || !cover_phase) {
		return std::unexpected(Failure::ResourceOverflow);
	}
	return MemoryTimeline<Real>{retained_count, grid_size,
	                            std::max(*fft_phase, *cover_phase)};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto project_direct_memory(MemoryTimeline<Real> const& current,
                                         std::size_t parent_count)
		-> std::expected<DirectMemoryProjection<Real>, Failure> {
	if (parent_count == 0 || parent_count > current.current_live_arcs() ||
	    current.arc_pool_capacity() < current.current_live_arcs() ||
	    current.heap_capacity() < current.current_live_arcs() ||
	    current.arc_pool_capacity() != current.heap_capacity()) {
		return std::unexpected(Failure::InvalidSupport);
	}
	auto twice = implementation::checked_multiply(parent_count, std::size_t{2});
	if (!twice) {
		return std::unexpected(twice.error());
	}
	auto staged =
			implementation::checked_add(current.current_live_arcs(), *twice);
	auto committed =
			implementation::checked_add(current.current_live_arcs(), parent_count);
	if (!staged || !committed) {
		return std::unexpected(Failure::ResourceOverflow);
	}
	auto pool = implementation::checked_multiply(*committed, sizeof(Arc<Real>));
	auto next_pool_capacity =
			grown_capacity(current.arc_pool_capacity(), *committed);
	auto next_heap_capacity = grown_capacity(current.heap_capacity(), *committed);
	if (!next_pool_capacity || !next_heap_capacity) {
		return std::unexpected(Failure::ResourceOverflow);
	}
	pool =
			implementation::checked_multiply(*next_pool_capacity, sizeof(Arc<Real>));
	auto heap = implementation::checked_multiply(*next_heap_capacity,
	                                             sizeof(std::size_t));
	auto pending =
			implementation::checked_multiply(*twice, sizeof(DirectTaskResult<Real>));
	auto transition_indices =
			implementation::checked_multiply(parent_count, sizeof(std::size_t));
	auto prepared = implementation::checked_multiply(
			current.retained_coefficient_count(), sizeof(ComplexRectangle<Real>));
	if (!pool || !heap || !pending || !transition_indices || !prepared) {
		return std::unexpected(Failure::ResourceOverflow);
	}
	auto const grows = *next_pool_capacity != current.arc_pool_capacity() ||
	                   *next_heap_capacity != current.heap_capacity();
	auto phase = implementation::checked_add(*prepared, *pool);
	if (!phase) {
		return std::unexpected(phase.error());
	}
	phase = implementation::checked_add(*phase, *heap);
	if (phase && grows) {
		auto old_pool = implementation::checked_multiply(
				current.arc_pool_capacity(), sizeof(Arc<Real>));
		auto old_heap = implementation::checked_multiply(current.heap_capacity(),
		                                                 sizeof(std::size_t));
		if (!old_pool || !old_heap) {
			return std::unexpected(Failure::ResourceOverflow);
		}
		phase = implementation::checked_add(*phase, *old_pool);
		if (phase) {
			phase = implementation::checked_add(*phase, *old_heap);
		}
	}
	if (!phase) {
		return std::unexpected(phase.error());
	}
	phase = implementation::checked_add(*phase, *pending);
	if (phase) {
		phase = implementation::checked_add(*phase, *transition_indices);
	}
	if (!phase) {
		return std::unexpected(phase.error());
	}
	return DirectMemoryProjection<Real>{
			*staged,
			*committed,
			*next_pool_capacity,
			*next_heap_capacity,
			*pool,
			*heap,
			*pending,
			*transition_indices,
			grows,
			std::max(current.historical_peak_bytes(), *phase)};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto commit_direct_memory(
		MemoryTimeline<Real> const& current,
		DirectMemoryProjection<Real> const& projection)
		-> std::expected<MemoryTimeline<Real>, Failure> {
	if (projection.committed_live_arcs() < current.current_live_arcs()) {
		return std::unexpected(Failure::ResourceOverflow);
	}
	return MemoryTimeline<Real>{
			current.retained_coefficient_count(), projection.committed_live_arcs(),
			projection.required_peak_bytes(), projection.pool_capacity(),
			projection.heap_capacity()};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto project_uniform_rebuild_memory(
		MemoryTimeline<Real> const& current,
		std::size_t next_grid_size)
		-> std::expected<RebuildMemoryProjection<Real>, Failure> {
	if (next_grid_size == 0 || !std::has_single_bit(next_grid_size)) {
		return std::unexpected(Failure::InvalidGridSize);
	}
	if (current.arc_pool_capacity() < current.current_live_arcs() ||
	    current.heap_capacity() < current.current_live_arcs() ||
	    current.arc_pool_capacity() != current.heap_capacity()) {
		return std::unexpected(Failure::InvalidSupport);
	}
	auto staged =
			implementation::checked_add(current.current_live_arcs(), next_grid_size);
	auto prepared = implementation::checked_multiply(
			current.retained_coefficient_count(), sizeof(ComplexRectangle<Real>));
	auto retained_pool = implementation::checked_multiply(
			current.arc_pool_capacity(), sizeof(Arc<Real>));
	auto retained_heap = implementation::checked_multiply(current.heap_capacity(),
	                                                      sizeof(std::size_t));
	auto fft = implementation::checked_multiply(
			next_grid_size, 2 * sizeof(ComplexRectangle<Real>));
	auto twiddles = implementation::checked_multiply(
			next_grid_size / 2, sizeof(ComplexRectangle<Real>));
	auto new_cover = implementation::checked_multiply(
			next_grid_size, sizeof(Arc<Real>) + sizeof(std::size_t));
	if (!staged || !prepared || !retained_pool || !retained_heap || !fft ||
	    !twiddles || !new_cover) {
		return std::unexpected(Failure::ResourceOverflow);
	}
	// `build_cover` prepares the replacement coefficients while the committed
	// cover still owns its prepared copy. Both exact S-element buffers are live
	// until the replacement commits.
	auto common = implementation::checked_add(*prepared, *prepared);
	if (common) {
		common = implementation::checked_add(*common, *retained_pool);
	}
	if (common) {
		common = implementation::checked_add(*common, *retained_heap);
	}
	if (!common) {
		return std::unexpected(common.error());
	}
	common = implementation::checked_add(*common, *fft);
	if (!common) {
		return std::unexpected(common.error());
	}
	auto fft_phase = implementation::checked_add(*common, *twiddles);
	auto cover_phase = implementation::checked_add(*common, *new_cover);
	if (!fft_phase || !cover_phase) {
		return std::unexpected(Failure::ResourceOverflow);
	}
	return RebuildMemoryProjection<Real>{
			*staged, next_grid_size, next_grid_size, next_grid_size,
			std::max({current.historical_peak_bytes(), *fft_phase, *cover_phase})};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto commit_uniform_rebuild_memory(
		MemoryTimeline<Real> const& current,
		RebuildMemoryProjection<Real> const& projection)
		-> std::expected<MemoryTimeline<Real>, Failure> {
	return MemoryTimeline<Real>{
			current.retained_coefficient_count(), projection.committed_live_arcs(),
			projection.required_peak_bytes(), projection.pool_capacity(),
			projection.heap_capacity()};
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
class InitialEvidence {
 public:
	InitialEvidence(SupNormWork work,
	                SupNormMemoryEvidence memory,
	                AdaptiveLedgerSnapshot snapshot)
			: work_{work},
				memory_{memory},
				snapshot_{snapshot},
				certificate_{AdaptiveEvidenceCertificate::initial(snapshot)} {}

	[[nodiscard]] auto work() const noexcept -> SupNormWork const& {
		return work_;
	}
	[[nodiscard]] auto memory() const noexcept -> SupNormMemoryEvidence const& {
		return memory_;
	}
	[[nodiscard]] auto ledger_snapshot() const noexcept
			-> AdaptiveLedgerSnapshot const& {
		return snapshot_;
	}
	[[nodiscard]] auto certificate() const noexcept
			-> AdaptiveEvidenceCertificate const& {
		return certificate_;
	}

 private:
	SupNormWork work_;
	SupNormMemoryEvidence memory_;
	AdaptiveLedgerSnapshot snapshot_{};
	AdaptiveEvidenceCertificate certificate_;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
class RejectedDirectEvidence {
 public:
	RejectedDirectEvidence(SupNormWork retained_work,
	                       SupNormMemoryEvidence retained_memory,
	                       SupNormWork prospective_committed_work,
	                       SupNormMemoryEvidence prospective_committed_memory,
	                       SupNormResourceEvidence resource_evidence,
	                       AdaptiveEvidenceCertificate certificate)
			: retained_work_{retained_work},
				retained_memory_{retained_memory},
				prospective_committed_work_{prospective_committed_work},
				prospective_committed_memory_{prospective_committed_memory},
				resource_evidence_{std::move(resource_evidence)},
				certificate_{std::move(certificate)} {}

	[[nodiscard]] auto retained_work() const noexcept -> SupNormWork const& {
		return retained_work_;
	}
	[[nodiscard]] auto retained_memory() const noexcept
			-> SupNormMemoryEvidence const& {
		return retained_memory_;
	}
	[[nodiscard]] auto prospective_committed_work() const noexcept
			-> SupNormWork const& {
		return prospective_committed_work_;
	}
	[[nodiscard]] auto prospective_committed_memory() const noexcept
			-> SupNormMemoryEvidence const& {
		return prospective_committed_memory_;
	}
	[[nodiscard]] auto resource_evidence() const noexcept
			-> SupNormResourceEvidence const& {
		return resource_evidence_;
	}
	[[nodiscard]] auto certificate() const noexcept
			-> AdaptiveEvidenceCertificate const& {
		return certificate_;
	}

 private:
	SupNormWork retained_work_;
	SupNormMemoryEvidence retained_memory_;
	SupNormWork prospective_committed_work_;
	SupNormMemoryEvidence prospective_committed_memory_;
	SupNormResourceEvidence resource_evidence_;
	AdaptiveEvidenceCertificate certificate_;
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto seal_rejected_direct_transition(
		InitialEvidence<Real> const& initial,
		std::size_t parent_count,
		SupNormConfig<Real> const& config)
		-> std::expected<RejectedDirectEvidence<Real>, SupNormFailure>;

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto make_initial_evidence(std::size_t retained_count,
                                         std::size_t grid_size,
                                         std::size_t source_payload_bytes)
		-> std::expected<InitialEvidence<Real>, Failure> {
	auto timeline = initial_memory_timeline<Real>(retained_count, grid_size);
	if (!timeline) {
		return std::unexpected(timeline.error());
	}
	auto const levels = static_cast<std::size_t>(std::bit_width(grid_size)) - 1;
	auto twice_coefficients =
			implementation::checked_multiply(retained_count, std::size_t{2});
	auto butterflies = implementation::checked_multiply(grid_size, levels);
	auto three_grids =
			implementation::checked_multiply(grid_size, std::size_t{3});
	if (!twice_coefficients || !butterflies || !three_grids) {
		return std::unexpected(Failure::ResourceOverflow);
	}
	auto total = implementation::checked_add(*twice_coefficients, *butterflies);
	if (!total) {
		return std::unexpected(total.error());
	}
	total = implementation::checked_add(*total, grid_size / 2);
	if (!total) {
		return std::unexpected(total.error());
	}
	total = implementation::checked_add(*total, *three_grids);
	if (!total) {
		return std::unexpected(total.error());
	}
	auto prepared = implementation::checked_multiply(
			retained_count, sizeof(ComplexRectangle<Real>));
	auto fft = implementation::checked_multiply(
			grid_size, 2 * sizeof(ComplexRectangle<Real>));
	auto twiddles = implementation::checked_multiply(
			grid_size / 2, sizeof(ComplexRectangle<Real>));
	auto pool = implementation::checked_multiply(grid_size, sizeof(Arc<Real>));
	auto heap = implementation::checked_multiply(grid_size, sizeof(std::size_t));
	if (!prepared || !fft || !twiddles || !pool || !heap) {
		return std::unexpected(Failure::ResourceOverflow);
	}
	auto counters =
			SupNormWorkCounters{.total_work_units = *total,
	                        .adaptive_work_units = *total,
	                        .coefficient_scans = *twice_coefficients,
	                        .adaptive_coefficient_scans = *twice_coefficients,
	                        .point_evaluations = grid_size,
	                        .adaptive_point_evaluations = grid_size,
	                        .fft_twiddles = grid_size / 2,
	                        .fft_butterflies = *butterflies,
	                        .arcs_constructed = grid_size,
	                        .arcs_evaluated = grid_size,
	                        .initial_grid_size = grid_size,
	                        .final_grid_size = grid_size,
	                        .largest_grid_size = grid_size,
	                        .current_live_arcs = grid_size,
	                        .peak_live_arcs = grid_size};
	auto memory = SupNormMemoryCounters{
			.source_coefficient_payload_bytes = source_payload_bytes,
			.logical_workspace_peak_bytes = timeline->historical_peak_bytes(),
			.prepared_coefficient_bytes = *prepared,
			.fft_buffer_bytes = *fft,
			.twiddle_table_bytes = *twiddles,
			.arc_pool_bytes = *pool,
			.heap_id_bytes = *heap};
	auto snapshot = AdaptiveLedgerSnapshot{
			.work = counters,
			.memory = memory,
			.retained_coefficient_count = retained_count,
			.current_live_arcs = grid_size,
			.historical_peak_bytes = timeline->historical_peak_bytes(),
			.arc_pool_capacity = grid_size,
			.heap_capacity = grid_size};
	return InitialEvidence<Real>{SupNormWork{counters},
	                             SupNormMemoryEvidence{memory}, snapshot};
}

template <typename Value>
class PendingTransition;

template <typename Value>
class CommittedCover {
 public:
	CommittedCover(CommittedCover const&) = delete;
	auto operator=(CommittedCover const&) -> CommittedCover& = delete;
	CommittedCover(CommittedCover&&) noexcept = default;
	auto operator=(CommittedCover&&) noexcept -> CommittedCover& = default;

	[[nodiscard]] static auto create(std::vector<Value> cover,
	                                 std::vector<std::size_t> heap_order,
	                                 std::optional<std::size_t> witness_index,
	                                 AdaptiveLedgerSnapshot snapshot)
			-> std::expected<CommittedCover, Failure> {
		try {
			if (cover.empty() || cover.capacity() != cover.size() ||
			    heap_order.size() != cover.size() ||
			    heap_order.capacity() != heap_order.size() ||
			    snapshot.current_live_arcs != cover.size() ||
			    (witness_index && *witness_index >= cover.size())) {
				return std::unexpected(Failure::InvalidSupport);
			}
			auto seen = std::vector<bool>(cover.size(), false);
			for (auto index : heap_order) {
				if (index >= cover.size() || seen[index]) {
					return std::unexpected(Failure::InvalidSupport);
				}
				seen[index] = true;
			}
			return CommittedCover{std::move(cover), std::move(heap_order),
			                      witness_index, snapshot};
		} catch (std::bad_alloc const&) {
			return std::unexpected(Failure::AllocationFailure);
		} catch (std::length_error const&) {
			return std::unexpected(Failure::ResourceOverflow);
		}
	}

	[[nodiscard]] auto cover() const noexcept -> std::span<Value const> {
		return cover_;
	}
	[[nodiscard]] auto heap_order() const noexcept
			-> std::span<std::size_t const> {
		return heap_order_;
	}
	[[nodiscard]] auto witness_index() const noexcept
			-> std::optional<std::size_t> {
		return witness_index_;
	}
	[[nodiscard]] auto ledger_snapshot() const noexcept
			-> AdaptiveLedgerSnapshot const& {
		return snapshot_;
	}

 private:
	CommittedCover(std::vector<Value> cover,
	               std::vector<std::size_t> heap_order,
	               std::optional<std::size_t> witness_index,
	               AdaptiveLedgerSnapshot snapshot)
			: cover_{std::move(cover)},
				heap_order_{std::move(heap_order)},
				witness_index_{witness_index},
				snapshot_{snapshot} {}

	std::vector<Value> cover_;
	std::vector<std::size_t> heap_order_;
	std::optional<std::size_t> witness_index_;
	AdaptiveLedgerSnapshot snapshot_{};

	friend class PendingTransition<Value>;
	template <typename V>
	friend auto commit_transition(CommittedCover<V>&,
	                              PendingTransition<V>&&) noexcept -> void;
};

template <typename Value>
class PendingTransition {
 public:
	PendingTransition(PendingTransition const&) = delete;
	auto operator=(PendingTransition const&) -> PendingTransition& = delete;
	PendingTransition(PendingTransition&&) noexcept = default;
	auto operator=(PendingTransition&&) noexcept -> PendingTransition& = default;

 private:
	PendingTransition(std::vector<Value> cover,
	                  std::vector<std::size_t> heap_order,
	                  std::optional<std::size_t> witness_index,
	                  AdaptiveLedgerSnapshot snapshot)
			: cover_{std::move(cover)},
				heap_order_{std::move(heap_order)},
				witness_index_{witness_index},
				snapshot_{snapshot} {}

	std::vector<Value> cover_;
	std::vector<std::size_t> heap_order_;
	std::optional<std::size_t> witness_index_;
	AdaptiveLedgerSnapshot snapshot_{};

	template <typename V, typename Evaluator>
	friend auto stage_uniform_rebuild(CommittedCover<V> const&,
	                                  std::size_t,
	                                  Evaluator&&)
			-> std::expected<PendingTransition<V>, Failure>;
	template <typename V, typename Evaluator>
	friend auto stage_children(CommittedCover<V> const&,
	                           DyadicCell const&,
	                           std::array<std::uint64_t, 2>,
	                           Evaluator&&)
			-> std::expected<PendingTransition<V>, Failure>;
	template <typename V>
	friend auto commit_transition(CommittedCover<V>&,
	                              PendingTransition<V>&&) noexcept -> void;
};

template <typename Value, typename Evaluator>
[[nodiscard]] auto stage_uniform_rebuild(CommittedCover<Value> const& current,
                                         std::size_t size,
                                         Evaluator&& evaluator)
		-> std::expected<PendingTransition<Value>, Failure> {
	try {
		auto replacement = std::vector<Value>{};
		replacement.reserve(size);
		for (auto index = std::size_t{}; index < size; ++index) {
			auto value = std::invoke(evaluator, index);
			if (!value) {
				return std::unexpected(value.error());
			}
			replacement.emplace_back(std::move(*value));
		}
		auto heap = std::vector<std::size_t>(size);
		std::iota(heap.begin(), heap.end(), std::size_t{});
		auto snapshot = current.ledger_snapshot();
		snapshot.current_live_arcs = size;
		snapshot.work.current_live_arcs = size;
		return PendingTransition<Value>{std::move(replacement), std::move(heap),
		                                std::nullopt, snapshot};
	} catch (std::bad_alloc const&) {
		return std::unexpected(Failure::AllocationFailure);
	} catch (std::length_error const&) {
		return std::unexpected(Failure::ResourceOverflow);
	}
}

template <typename Value, typename Evaluator>
[[nodiscard]] auto stage_children(CommittedCover<Value> const& current,
                                  DyadicCell const& parent,
                                  std::array<std::uint64_t, 2> child_lineages,
                                  Evaluator&& evaluator)
		-> std::expected<PendingTransition<Value>, Failure> {
	auto children = split_dyadic_cell(parent, child_lineages);
	if (!children) {
		return std::unexpected(children.error());
	}
	try {
		auto parent_index = std::optional<std::size_t>{};
		for (auto index = std::size_t{}; index < current.cover().size(); ++index) {
			auto matches = false;
			if constexpr (std::is_same_v<std::remove_cv_t<Value>, DyadicCell>) {
				matches = current.cover()[index] == parent;
			} else if constexpr (requires(Value const& value) {
														 value.cell == parent;
														 value.cell.lineage();
													 }) {
				auto const& candidate = current.cover()[index].cell;
				if (candidate.lineage() == parent.lineage() && candidate != parent) {
					return std::unexpected(Failure::InvalidSupport);
				}
				matches = candidate == parent;
			}
			if (matches) {
				if (parent_index) {
					return std::unexpected(Failure::InvalidSupport);
				}
				parent_index = index;
			}
		}
		if (!parent_index) {
			return std::unexpected(Failure::InvalidSupport);
		}

		auto left = std::invoke(evaluator, (*children)[0], std::size_t{0});
		if (!left) {
			return std::unexpected(left.error());
		}
		auto right = std::invoke(evaluator, (*children)[1], std::size_t{1});
		if (!right) {
			return std::unexpected(right.error());
		}
		if constexpr (!std::is_copy_constructible_v<Value>) {
			return std::unexpected(Failure::InvalidSupport);
		}

		auto replacement = std::vector<Value>{};
		replacement.reserve(current.cover().size() + 1);
		for (auto index = std::size_t{}; index < current.cover().size(); ++index) {
			if (index == *parent_index) {
				replacement.emplace_back(std::move(*left));
			} else {
				replacement.emplace_back(current.cover()[index]);
			}
		}
		replacement.emplace_back(std::move(*right));

		auto heap = std::vector<std::size_t>{};
		heap.reserve(current.heap_order().size() + 1);
		for (auto index : current.heap_order()) {
			heap.emplace_back(index);
			if (index == *parent_index) {
				heap.emplace_back(current.cover().size());
			}
		}

		auto snapshot = current.ledger_snapshot();
		snapshot.current_live_arcs = replacement.size();
		snapshot.work.current_live_arcs = replacement.size();
		snapshot.work.peak_live_arcs =
				std::max(snapshot.work.peak_live_arcs, replacement.size());
		return PendingTransition<Value>{std::move(replacement), std::move(heap),
		                                current.witness_index(), snapshot};
	} catch (std::bad_alloc const&) {
		return std::unexpected(Failure::AllocationFailure);
	} catch (std::length_error const&) {
		return std::unexpected(Failure::ResourceOverflow);
	}
}

template <typename Value>
auto commit_transition(CommittedCover<Value>& committed,
                       PendingTransition<Value>&& pending) noexcept -> void {
	committed.cover_.swap(pending.cover_);
	committed.heap_order_.swap(pending.heap_order_);
	committed.witness_index_ = pending.witness_index_;
	committed.snapshot_ = pending.snapshot_;
}

}  // namespace qsp_tools::polynomial::detail::adaptive

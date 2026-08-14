//
// Created by erich on 30/08/2025.
//
#pragma once

#include "config/eigen.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <new>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

#include <spdlog/spdlog.h>
#include <Eigen/Eigen>
#include <intervals.hpp>
#include <unsupported/Eigen/FFT>

#include "detail/task_runtime.hpp"
#include "formatter.hpp"
#include "polynomial.hpp"

namespace qsp_tools::weiss {

/** @brief Typed failures reported by Weiss interpolation and completion. */
enum class Error : std::uint8_t {
	InvalidConfiguration,
	InvalidInterpolationInput,
	NonFiniteInput,
	NonAnalyticPolynomial,
	InvalidPolynomial,
	SupNormFailure,
	InsufficientContractivityMargin,
	DirectedRoundingFailure,
	OutwardArithmeticFailure,
	GridLimit,
	WorkspaceLimit,
	WorkLimit,
	ResourceOverflow,
	AllocationFailure,
	NumericalInstability,
	NotConverged,
};

namespace details {
/** Preserve the resource and rounding category of certified norm failures. */
[[nodiscard]] constexpr auto map_sup_norm_failure(
		polynomial::SupNormFailure failure) noexcept -> Error {
	switch (failure) {
		case polynomial::SupNormFailure::DirectedRoundingFailure:
			return Error::DirectedRoundingFailure;
		case polynomial::SupNormFailure::OutwardArithmeticFailure:
			return Error::OutwardArithmeticFailure;
		case polynomial::SupNormFailure::ResourceOverflow:
		case polynomial::SupNormFailure::AccountingOverflow:
			return Error::ResourceOverflow;
		case polynomial::SupNormFailure::AllocationFailure:
			return Error::AllocationFailure;
		case polynomial::SupNormFailure::InvalidConfiguration:
		case polynomial::SupNormFailure::InvalidInput:
		case polynomial::SupNormFailure::NonFiniteCoefficient:
		case polynomial::SupNormFailure::NonFiniteCenter:
		case polynomial::SupNormFailure::InvalidRadius:
		case polynomial::SupNormFailure::InvalidBasisParameters:
		case polynomial::SupNormFailure::InvalidSupport:
		case polynomial::SupNormFailure::InvalidEnclosure:
		case polynomial::SupNormFailure::UnsupportedCertifiedBasis:
			return Error::SupNormFailure;
	}
	return Error::SupNormFailure;
}

/** Map a resource-limited undecided norm enclosure to the Weiss budget. */
[[nodiscard]] constexpr auto map_sup_norm_resource(
		polynomial::SupNormResourceKind kind) noexcept -> Error {
	switch (kind) {
		case polynomial::SupNormResourceKind::WorkspacePeakBytes:
		case polynomial::SupNormResourceKind::LiveArcs:
			return Error::WorkspaceLimit;
		case polynomial::SupNormResourceKind::GridSize:
			return Error::GridLimit;
		case polynomial::SupNormResourceKind::RefinementCount:
		case polynomial::SupNormResourceKind::AdaptiveWork:
			return Error::WorkLimit;
	}
	return Error::SupNormFailure;
}

/** Preserve allocation and representability categories from polynomial work. */
[[nodiscard]] constexpr auto map_polynomial_failure(
		polynomial::PolynomialError failure) noexcept -> Error {
	switch (failure) {
		case polynomial::PolynomialError::AllocationFailure:
			return Error::AllocationFailure;
		case polynomial::PolynomialError::ExponentRangeOverflow:
		case polynomial::PolynomialError::ResourceOverflow:
			return Error::ResourceOverflow;
		case polynomial::PolynomialError::SizeMismatch:
		case polynomial::PolynomialError::UnsupportedBasisConversion:
		case polynomial::PolynomialError::NotLaurent:
		case polynomial::PolynomialError::InvalidArgument:
		case polynomial::PolynomialError::InvalidBasisParameters:
		case polynomial::PolynomialError::IncompatibleBasisParameters:
			return Error::NumericalInstability;
	}
	return Error::NumericalInstability;
}

/** Translate allocation exceptions at an expected-returning public boundary. */
template <typename Operation>
[[nodiscard]] auto translate_resource_exceptions(Operation&& operation)
		-> decltype(std::forward<Operation>(operation)()) {
	using result_type = decltype(std::forward<Operation>(operation)());
	static_assert(std::is_same_v<typename result_type::error_type, Error>);
	try {
		return std::forward<Operation>(operation)();
	} catch (std::bad_alloc const&) {
		return std::unexpected(Error::AllocationFailure);
	} catch (std::length_error const&) {
		return std::unexpected(Error::ResourceOverflow);
	}
}
}  // namespace details

/**
 * @file weiss.hpp
 * @brief Weiss (autocompletion) procedure for
 * constructing \f$A(z)\f$ from \f$B(z)\f$.
 *
 * Provides utilities to:
 * - Interpolate a
 * Laurent polynomial from values sampled on a circle via FFT
 *   demodulation
 * (`interpolate_laurent`).
 * - Compute the Weiss completion: given a Laurent
 * polynomial \f$B(z)\f$ with
 *   sufficiently small supremum norm on the unit disc,
 * find \f$A(z)\f$ such that
 *   \f$\left|A(z)\right|^2 + \left|B(z)\right|^2 \approx 1\f$ by iteratively
 * refining an analytic factor.
 *
 * The completion routine is used in NLFT-style
 * constructions to ensure the
 * pair (A, B) satisfies the unitarity constraint
 * on the unit circle.
 */

namespace details {
inline constexpr auto pointwise_task_cutoff = std::size_t{16'384};
inline constexpr auto residual_pair_task_cutoff = std::size_t{65'536};
inline constexpr auto pointwise_block_grain = pointwise_task_cutoff / 4;
static_assert(pointwise_task_cutoff == std::size_t{16'384});
static_assert(residual_pair_task_cutoff == std::size_t{65'536});

inline constexpr auto interpolation_validation_stage = std::size_t{1};
inline constexpr auto interpolation_demodulation_stage = std::size_t{2};
inline constexpr auto logarithm_stage = std::size_t{3};
inline constexpr auto exponential_stage = std::size_t{4};
inline constexpr auto residual_coefficient_stage = std::size_t{5};

using indexed_task_status = std::expected<void, Error>;

struct task_execution_policy {
	[[nodiscard]] static constexpr auto pointwise_route_is_tasked(
			std::size_t count) noexcept -> bool {
		return count >= pointwise_task_cutoff;
	}

	[[nodiscard]] static constexpr auto residual_route_is_tasked(
			std::size_t pair_operations) noexcept -> bool {
		return pair_operations >= residual_pair_task_cutoff;
	}

	template <std::size_t, typename Result, typename Operation>
	static auto capture(Result& slot, std::size_t, Operation&& operation) noexcept
			-> void {
		try {
			slot = std::invoke(std::forward<Operation>(operation));
		} catch (std::bad_alloc const&) {
			slot = std::unexpected(Error::AllocationFailure);
		} catch (std::length_error const&) {
			slot = std::unexpected(Error::ResourceOverflow);
		}
	}

	template <std::size_t>
	static auto interval_guard_ready(std::size_t) noexcept -> void {}
};

template <typename ExecutionPolicy,
          std::size_t Stage,
          typename Slots,
          typename Operation>
auto run_pointwise(std::size_t count,
                   Slots& slots,
                   Operation& operation) noexcept -> void {
	auto blocks = [&](std::size_t begin, std::size_t end) noexcept {
		for (auto index = begin; index < end; ++index) {
			ExecutionPolicy::template capture<Stage>(
					slots[index], index, [&]() { return operation(index); });
		}
	};
	if (ExecutionPolicy::pointwise_route_is_tasked(count)) {
		qsp_tools::detail::task_runtime::for_each_block(
				count, pointwise_block_grain, blocks);
	} else {
		blocks(0, count);
	}
}

template <typename Slots>
[[nodiscard]] auto first_indexed_failure(Slots const& slots)
		-> std::optional<Error> {
	for (auto const& slot : slots) {
		if (!slot) {
			return slot.error();
		}
	}
	return std::nullopt;
}

/**
 * @brief Map a contiguous C++ range to an Eigen vector (internal helper).

 */
template <typename Rng>
	requires(std::ranges::contiguous_range<Rng> &&
           (complex_number<std::ranges::range_value_t<Rng>> ||
            floating_point<std::ranges::range_value_t<Rng>>))
auto convert_to_eigen(Rng const& rng)
		-> Eigen::VectorX<std::ranges::range_value_t<Rng>> {
	using value_type = std::ranges::range_value_t<Rng>;
	using Vec = Eigen::VectorX<value_type>;
	Vec result = Eigen::Map<Vec>(std::to_address(std::ranges::begin(rng)),
	                             std::ranges::size(rng));
	return result;
}

}  // namespace details

namespace details {

template <complex_number Scalar,
          typename ExecutionPolicy = task_execution_policy>
auto interpolate_laurent_impl(Eigen::VectorX<Scalar> const& points,
                              real_t<Scalar> const& rho,
                              real_t<Scalar> const& theta0)
		-> std::expected<polynomial::Laurent<Scalar>, Error> {
	using real_type = real_t<Scalar>;
	using Vec = Eigen::VectorX<Scalar>;
	using Status = indexed_task_status;

	Eigen::Index const N = points.rows();
	if (N <= 0 || N > std::numeric_limits<int>::max() || !std::isfinite(rho) ||
	    rho <= real_type{} || !std::isfinite(theta0)) {
		return std::unexpected(Error::InvalidInterpolationInput);
	}
	auto const count = static_cast<std::size_t>(N);
	{
		auto validation = std::vector<Status>(count);
		auto validate = [&](std::size_t index) -> Status {
			auto const point = points[static_cast<Eigen::Index>(index)];
			if (!std::isfinite(point.real()) || !std::isfinite(point.imag())) {
				return std::unexpected(Error::NonFiniteInput);
			}
			return {};
		};
		run_pointwise<ExecutionPolicy, interpolation_validation_stage>(
				count, validation, validate);
		if (auto failure = first_indexed_failure(validation)) {
			return std::unexpected(*failure);
		}
	}

	Vec Y(N);
	Eigen::FFT<real_type> fft;
	fft.SetFlag(Eigen::FFT<real_type>::Unscaled);
	fft.fwd(Y, points);
	real_type const invN = real_type(1) / real_type(N);
	Y *= invN;

	auto const integer_power = [](real_type base, unsigned exponent) {
		auto result = real_type{1};
		while (exponent != 0U) {
			if ((exponent & 1U) != 0U) {
				result *= base;
			}
			exponent >>= 1U;
			if (exponent != 0U) {
				base *= base;
			}
		}
		return result;
	};

	auto const half_N = static_cast<int>(N) / 2;
	auto const first_exponent = -half_N;
	Vec demodulated_coeffs(N);
	{
		auto demodulation = std::vector<Status>(count);
		auto demodulate = [&](std::size_t index) -> Status {
			auto const eigen_index = static_cast<Eigen::Index>(index);
			auto const exponent = first_exponent + static_cast<int>(index);
			auto const fft_index =
					exponent < 0 ? exponent + static_cast<int>(N) : exponent;
			auto radial_factor = integer_power(
					rho, static_cast<unsigned>(exponent < 0 ? -exponent : exponent));
			if (exponent < 0) {
				radial_factor = real_type{1} / radial_factor;
			}
			auto const phase =
					std::exp(Scalar{real_type{}, real_type(exponent) * theta0});
			auto const coefficient = Y[fft_index] / (radial_factor * phase);
			if (!std::isfinite(coefficient.real()) ||
			    !std::isfinite(coefficient.imag())) {
				return std::unexpected(Error::NonFiniteInput);
			}
			demodulated_coeffs[eigen_index] = coefficient;
			return {};
		};
		run_pointwise<ExecutionPolicy, interpolation_demodulation_stage>(
				count, demodulation, demodulate);
		if (auto failure = first_indexed_failure(demodulation)) {
			return std::unexpected(*failure);
		}
	}

	return polynomial::Laurent<Scalar>{std::move(demodulated_coeffs),
	                                   first_exponent};
}

}  // namespace details

template <complex_number Scalar>
/**
 * @brief Recover a Laurent polynomial from samples on \f$\rho·e^{i(\theta_{0} +
 * \frac{2\pi k}{N})}\f$.
 *
 * Interprets `points` as samples \f$y_k = f(\rho·e^{i(\theta_{0} + \frac{2\pi
 * k}{N})})\f$ of a Laurent polynomial f, performs an FFT to obtain Fourier
 * coefficients, rotates them so zero frequency is centered, and demodulates by
 * \f$\rho^k e^{ik\theta_{0}}\f$ to recover Laurent coefficients.
 *
 * @tparam Scalar Complex scalar type.
 * @param points  Vector of N complex samples ordered by increasing k.
 * @param rho     Radius ρ of the sampling circle (default 1).
 * @param theta0  Phase offset θ0 added to each angular sample (default 0).
 * @return Laurent polynomial f with offset −⌊N/2⌋ and N coefficients,
 * or a typed failure for invalid or non-finite sampling data.
 */
auto interpolate_laurent(Eigen::VectorX<Scalar> const& points,
                         real_t<Scalar> const& rho = 1.0,
                         real_t<Scalar> const& theta0 = 0.0)
		-> std::expected<polynomial::Laurent<Scalar>, Error> {
	using Result = std::expected<polynomial::Laurent<Scalar>, Error>;
	auto result = std::optional<Result>{};
	auto session = [&]() noexcept {
		result.emplace(details::translate_resource_exceptions([&]() -> Result {
			return details::interpolate_laurent_impl<Scalar>(points, rho, theta0);
		}));
	};
	qsp_tools::detail::task_runtime::run_session(session);
	return std::move(*result);
}

/** @brief Why a successful Weiss completion stopped. */
enum class Termination : std::uint8_t {
	ExactConstant,
	CertifiedResidual,
};

/**
 * @brief Deterministic resource limits for norm admission and factorization.
 *
 * Grid, workspace, and work are independent per-stage caps: certified norm
 * admission and Weiss spectral factorization each receive the full configured
 * limit. They are not aggregate budgets shared across the two stages.
 */
struct Options {
	/** Maximum number of Weiss spectral-factorization attempts. */
	std::size_t max_iterations = 10;
	/** Emit progress logs through spdlog when true. */
	bool verbose = false;
	std::size_t max_grid_size = std::size_t{1} << 20U;
	/**
	 * Maximum deterministic explicit-buffer workspace. The model excludes
	 * allocator metadata and backend-private FFT scratch and is not an RSS cap.
	 */
	std::size_t max_workspace_bytes = std::size_t{1} << 30U;
	/** Maximum per-stage deterministic logical arithmetic work. */
	std::size_t max_work = std::size_t{1} << 33U;
};

namespace details {
/** @cond INTERNAL */
class CompletionReportFactory;
/** @endcond */
}  // namespace details

/** @brief Immutable completed factor together with its admission evidence. */
template <complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
class CompletionReport final {
 public:
	using scalar_type = Scalar;
	using real_type = real_t<Scalar>;
	using polynomial_type = polynomial::Laurent<Scalar>;

	class Admission final {
		friend class CompletionReport;

		Admission(polynomial::SupNormEnclosure<real_type> norm_enclosure,
		          real_type gap_lower_bound)
				: norm_enclosure_{std::move(norm_enclosure)},
					gap_lower_bound_{gap_lower_bound} {}

	 public:
		Admission(Admission const&) = default;
		Admission(Admission&&) noexcept = default;
		auto operator=(Admission const&) -> Admission& = delete;
		auto operator=(Admission&&) noexcept -> Admission& = delete;

		[[nodiscard]] auto norm_enclosure() const noexcept
				-> polynomial::SupNormEnclosure<real_type> const& {
			return norm_enclosure_;
		}
		[[nodiscard]] auto gap_lower_bound() const noexcept -> real_type {
			return gap_lower_bound_;
		}

	 private:
		polynomial::SupNormEnclosure<real_type> norm_enclosure_;
		real_type gap_lower_bound_{};
	};

	class Residual final {
		friend class CompletionReport;

		explicit Residual(real_type upper_bound) : upper_bound_{upper_bound} {}

	 public:
		Residual(Residual const&) = default;
		Residual(Residual&&) noexcept = default;
		auto operator=(Residual const&) -> Residual& = delete;
		auto operator=(Residual&&) noexcept -> Residual& = delete;

		[[nodiscard]] auto upper_bound() const noexcept -> real_type {
			return upper_bound_;
		}

	 private:
		real_type upper_bound_{};
	};

	class Resources final {
		friend class CompletionReport;

		Resources(std::size_t iterations,
		          std::size_t final_grid_size,
		          std::size_t peak_grid_size,
		          std::size_t final_workspace_bytes,
		          std::size_t peak_workspace_bytes,
		          std::size_t work)
				: iterations_{iterations},
					final_grid_size_{final_grid_size},
					peak_grid_size_{peak_grid_size},
					final_workspace_bytes_{final_workspace_bytes},
					peak_workspace_bytes_{peak_workspace_bytes},
					work_{work} {}

	 public:
		Resources(Resources const&) = default;
		Resources(Resources&&) noexcept = default;
		auto operator=(Resources const&) -> Resources& = delete;
		auto operator=(Resources&&) noexcept -> Resources& = delete;

		[[nodiscard]] auto iterations() const noexcept -> std::size_t {
			return iterations_;
		}
		[[nodiscard]] auto final_grid_size() const noexcept -> std::size_t {
			return final_grid_size_;
		}
		[[nodiscard]] auto peak_grid_size() const noexcept -> std::size_t {
			return peak_grid_size_;
		}
		[[nodiscard]] auto final_workspace_bytes() const noexcept -> std::size_t {
			return final_workspace_bytes_;
		}
		[[nodiscard]] auto peak_workspace_bytes() const noexcept -> std::size_t {
			return peak_workspace_bytes_;
		}
		[[nodiscard]] auto work() const noexcept -> std::size_t { return work_; }

	 private:
		std::size_t iterations_{};
		std::size_t final_grid_size_{};
		std::size_t peak_grid_size_{};
		std::size_t final_workspace_bytes_{};
		std::size_t peak_workspace_bytes_{};
		std::size_t work_{};
	};

	CompletionReport(CompletionReport const&) = default;
	CompletionReport(CompletionReport&&) noexcept = default;
	auto operator=(CompletionReport const&) -> CompletionReport& = delete;
	auto operator=(CompletionReport&&) noexcept -> CompletionReport& = delete;
	~CompletionReport() = default;

	[[nodiscard]] auto factor() const noexcept -> polynomial_type const& {
		return factor_;
	}
	[[nodiscard]] auto admission() const noexcept -> Admission const& {
		return admission_;
	}
	[[nodiscard]] auto residual() const noexcept -> Residual const& {
		return residual_;
	}
	[[nodiscard]] auto resources() const noexcept -> Resources const& {
		return resources_;
	}
	[[nodiscard]] auto termination() const noexcept -> Termination {
		return termination_;
	}

 private:
	/** @cond INTERNAL */
	friend class details::CompletionReportFactory;
	/** @endcond */

	CompletionReport(polynomial_type factor,
	                 polynomial::SupNormEnclosure<real_type> norm_enclosure,
	                 real_type gap_lower_bound,
	                 real_type residual_upper_bound,
	                 Termination termination,
	                 std::size_t iterations,
	                 std::size_t final_grid_size,
	                 std::size_t peak_grid_size,
	                 std::size_t final_workspace_bytes,
	                 std::size_t peak_workspace_bytes,
	                 std::size_t work)
			: factor_{std::move(factor)},
				admission_{std::move(norm_enclosure), gap_lower_bound},
				residual_{residual_upper_bound},
				resources_{iterations,           final_grid_size,
	                 peak_grid_size,       final_workspace_bytes,
	                 peak_workspace_bytes, work},
				termination_{termination} {}

	polynomial_type factor_;
	Admission admission_;
	Residual residual_;
	Resources resources_;
	Termination termination_{};
};

template <complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
using CompletionResult = std::expected<CompletionReport<Scalar>, Error>;

namespace details {

[[nodiscard]] constexpr auto checked_add(std::size_t left, std::size_t right)
		-> std::optional<std::size_t> {
	if (right > std::numeric_limits<std::size_t>::max() - left) {
		return std::nullopt;
	}
	return left + right;
}

[[nodiscard]] constexpr auto checked_multiply(std::size_t left,
                                              std::size_t right)
		-> std::optional<std::size_t> {
	if (left != 0 && right > std::numeric_limits<std::size_t>::max() / left) {
		return std::nullopt;
	}
	return left * right;
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
struct ComplexInterval {
	using interval_type = quest_qsvt::intervals::interval<Real>;
	interval_type real = interval_type::point(Real{});
	interval_type imaginary = interval_type::point(Real{});
};

template <quest_qsvt::intervals::production_interval_endpoint Real>
using residual_coefficient_result = std::expected<ComplexInterval<Real>, Error>;

/**
 * Deterministic work charged by the allocation-free exact-constant path:
 * ordinary magnitude/radicand/factor construction plus outward squares,
 * additions, subtraction, absolute value, and validation. Phase-4 norm work
 * and memory remain separately available in the retained norm enclosure.
 */
inline constexpr auto exact_constant_work = std::size_t{16};

template <complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] auto exact_constant_residual_upper_bound(Scalar a, Scalar b)
		-> std::expected<real_t<Scalar>, Error> {
	using real_type = real_t<Scalar>;
	using interval_type = quest_qsvt::intervals::interval<real_type>;

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(Error::DirectedRoundingFailure);
	}
	auto const squared_magnitude = [](Scalar value) {
		auto const real = interval_type::point(value.real());
		auto const imaginary = interval_type::point(value.imag());
		return quest_qsvt::intervals::square(real) +
		       quest_qsvt::intervals::square(imaginary);
	};
	auto const residual = squared_magnitude(a) + squared_magnitude(b) -
	                      interval_type::point(real_type{1});
	auto const magnitude = quest_qsvt::intervals::abs(residual);
	if (magnitude.is_empty() || !std::isfinite(magnitude.upper_unchecked()) ||
	    magnitude.upper_unchecked() < real_type{}) {
		return std::unexpected(Error::OutwardArithmeticFailure);
	}
	return magnitude.upper_unchecked();
}

template <complex_number Scalar,
          typename ExecutionPolicy = task_execution_policy>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] auto coefficient_l1_residual_upper_bound_impl(
		polynomial::Laurent<Scalar> const& a,
		polynomial::Laurent<Scalar> const& b)
		-> std::expected<real_t<Scalar>, Error> {
	using real_type = real_t<Scalar>;
	using interval_type = quest_qsvt::intervals::interval<real_type>;
	using complex_interval = ComplexInterval<real_type>;
	using coefficient_result = residual_coefficient_result<real_type>;

	auto const a_span =
			a.size() == 0 ? std::size_t{} : static_cast<std::size_t>(a.size() - 1);
	auto const b_span =
			b.size() == 0 ? std::size_t{} : static_cast<std::size_t>(b.size() - 1);
	auto const radius = std::max(a_span, b_span);
	auto const doubled_radius = checked_multiply(radius, std::size_t{2});
	if (!doubled_radius) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto const coefficient_count = checked_add(*doubled_radius, std::size_t{1});
	if (!coefficient_count) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto const a_size = static_cast<std::size_t>(a.size());
	auto const b_size = static_cast<std::size_t>(b.size());
	auto const a_pairs = checked_multiply(a_size, a_size);
	auto const b_pairs = checked_multiply(b_size, b_size);
	if (!a_pairs || !b_pairs) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto const pair_operations = checked_add(*a_pairs, *b_pairs);
	if (!pair_operations) {
		return std::unexpected(Error::ResourceOverflow);
	}

	auto residual = std::vector<coefficient_result>(*coefficient_count);
	auto coefficient_at = [&](std::size_t index) -> coefficient_result {
		auto rounding = quest_qsvt::intervals::scoped_rounding::create();
		if (!rounding) {
			return std::unexpected(Error::DirectedRoundingFailure);
		}
		ExecutionPolicy::template interval_guard_ready<residual_coefficient_stage>(
				index);

		auto coefficient = complex_interval{};
		auto const lag =
				static_cast<std::int64_t>(index) - static_cast<std::int64_t>(radius);
		auto const accumulate = [&](polynomial::Laurent<Scalar> const& series) {
			auto const size = static_cast<std::int64_t>(series.size());
			auto const first_left = std::max(std::int64_t{}, lag);
			auto const last_left = std::min(size, size + lag);
			for (auto left_index = first_left; left_index < last_left; ++left_index) {
				auto const right_index = left_index - lag;
				auto const left = series.coeffs_dense()[left_index];
				auto const right = series.coeffs_dense()[right_index];
				auto const left_real = interval_type::point(left.real());
				auto const left_imaginary = interval_type::point(left.imag());
				auto const right_real = interval_type::point(right.real());
				auto const right_imaginary = interval_type::point(right.imag());
				coefficient.real +=
						(left_real * right_real) + (left_imaginary * right_imaginary);
				coefficient.imaginary +=
						(left_imaginary * right_real) - (left_real * right_imaginary);
			}
		};
		accumulate(a);
		accumulate(b);
		if (index == radius) {
			coefficient.real -= interval_type::point(real_type{1});
		}
		return coefficient;
	};
	auto blocks = [&](std::size_t begin, std::size_t end) noexcept {
		for (auto index = begin; index < end; ++index) {
			ExecutionPolicy::template capture<residual_coefficient_stage>(
					residual[index], index, [&]() { return coefficient_at(index); });
		}
	};
	if (ExecutionPolicy::residual_route_is_tasked(*pair_operations)) {
		qsp_tools::detail::task_runtime::for_each_block(*coefficient_count,
		                                                std::size_t{1}, blocks);
	} else {
		blocks(0, *coefficient_count);
	}
	if (auto failure = first_indexed_failure(residual)) {
		return std::unexpected(*failure);
	}

	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(Error::DirectedRoundingFailure);
	}
	auto sum = interval_type::point(real_type{});
	for (auto const& coefficient_result : residual) {
		auto const& coefficient = *coefficient_result;
		auto const magnitude = quest_qsvt::intervals::sqrt(
				quest_qsvt::intervals::square(coefficient.real) +
				quest_qsvt::intervals::square(coefficient.imaginary));
		if (magnitude.is_empty() || !std::isfinite(magnitude.upper_unchecked())) {
			return std::unexpected(Error::OutwardArithmeticFailure);
		}
		sum += magnitude;
	}
	if (sum.is_empty() || !std::isfinite(sum.upper_unchecked()) ||
	    sum.upper_unchecked() < real_type{}) {
		return std::unexpected(Error::OutwardArithmeticFailure);
	}
	return sum.upper_unchecked();
}

template <complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] auto coefficient_l1_residual_upper_bound(
		polynomial::Laurent<Scalar> const& a,
		polynomial::Laurent<Scalar> const& b)
		-> std::expected<real_t<Scalar>, Error> {
	return coefficient_l1_residual_upper_bound_impl<Scalar>(a, b);
}

template <quest_qsvt::intervals::production_interval_endpoint Real>
[[nodiscard]] auto contractivity_gap_lower_bound(
		polynomial::SupNormEnclosure<Real> const& enclosure)
		-> std::expected<Real, Error> {
	using interval_type = quest_qsvt::intervals::interval<Real>;
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(Error::DirectedRoundingFailure);
	}
	auto const gap = interval_type::point(Real{1}) -
	                 interval_type::point(enclosure.upper_bound());
	if (gap.is_empty() || !std::isfinite(gap.lower_unchecked())) {
		return std::unexpected(Error::OutwardArithmeticFailure);
	}
	return gap.lower_unchecked();
}

template <complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] auto modeled_workspace_bytes(std::size_t grid,
                                           std::size_t degree,
                                           std::size_t b_size)
		-> std::expected<std::size_t, Error> {
	using real_type = real_t<Scalar>;
	auto scalar_slots = checked_multiply(grid, std::size_t{16});
	if (!scalar_slots) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto scalar_bytes = checked_multiply(*scalar_slots, sizeof(Scalar));
	if (!scalar_bytes) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto const residual_radius = std::max(degree, b_size - 1);
	auto residual_count = checked_multiply(residual_radius, std::size_t{2});
	if (!residual_count) {
		return std::unexpected(Error::ResourceOverflow);
	}
	residual_count = checked_add(*residual_count, std::size_t{1});
	if (!residual_count) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto residual_bytes = checked_multiply(
			*residual_count, sizeof(residual_coefficient_result<real_type>));
	if (!residual_bytes) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto status_bytes = checked_multiply(grid, sizeof(indexed_task_status));
	if (!status_bytes) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto total =
			checked_add(*scalar_bytes, std::max(*status_bytes, *residual_bytes));
	if (!total) {
		return std::unexpected(Error::ResourceOverflow);
	}
	return *total;
}

template <complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] auto modeled_iteration_work(std::size_t grid,
                                          std::size_t degree,
                                          std::size_t b_size)
		-> std::expected<std::size_t, Error> {
	auto const log_grid = static_cast<std::size_t>(std::bit_width(grid) - 1);
	// Four FFT-based grid passes, their coefficient/grid evaluation work, and
	// pointwise logarithm/exponential/demodulation are covered conservatively.
	auto fft_factor = checked_multiply(log_grid, std::size_t{8});
	if (!fft_factor) {
		return std::unexpected(Error::ResourceOverflow);
	}
	fft_factor = checked_add(*fft_factor, std::size_t{32});
	if (!fft_factor) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto grid_work = checked_multiply(grid, *fft_factor);
	auto a_size = checked_add(degree, std::size_t{1});
	if (!grid_work || !a_size) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto a_pairs = checked_multiply(*a_size, *a_size);
	auto b_pairs = checked_multiply(b_size, b_size);
	if (!a_pairs || !b_pairs) {
		return std::unexpected(Error::ResourceOverflow);
	}
	// Each complex interval autocorrelation pair requires multiple directed
	// products and sums; charge sixteen logical operations per pair.
	auto residual_pairs = checked_add(*a_pairs, *b_pairs);
	if (!residual_pairs) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto residual_work = checked_multiply(*residual_pairs, std::size_t{16});
	if (!residual_work) {
		return std::unexpected(Error::ResourceOverflow);
	}
	auto total = checked_add(*grid_work, *residual_work);
	if (!total) {
		return std::unexpected(Error::ResourceOverflow);
	}
	return *total;
}

/** @cond INTERNAL */
class CompletionReportFactory final {
 private:
	inline static constexpr auto create =
			[]<complex_number Scalar>(
					polynomial::Laurent<Scalar> a,
					polynomial::SupNormEnclosure<real_t<Scalar>> sup_norm_enclosure,
					real_t<Scalar> contractivity_gap_lower_bound,
					real_t<Scalar> unit_circle_residual_upper_bound,
					Termination termination,
					std::size_t iterations,
					std::size_t final_grid_size,
					std::size_t peak_grid_size,
					std::size_t final_workspace_bytes,
					std::size_t peak_workspace_bytes,
					std::size_t work) -> CompletionReport<Scalar>
		requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
	{
		return CompletionReport<Scalar>{std::move(a),
		                                std::move(sup_norm_enclosure),
		                                contractivity_gap_lower_bound,
		                                unit_circle_residual_upper_bound,
		                                termination,
		                                iterations,
		                                final_grid_size,
		                                peak_grid_size,
		                                final_workspace_bytes,
		                                peak_workspace_bytes,
		                                work};
	};

	inline static constexpr auto complete_checked =
			[]<complex_number Scalar>(
					polynomial::Laurent<Scalar> const& poly_b,
					real_t<Scalar> tol,
					Options const& config) -> CompletionResult<Scalar>
		requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
	{
		using real_type = real_t<Scalar>;
		using Vec = Eigen::VectorX<Scalar>;
		using Status = indexed_task_status;

		if (!std::isfinite(tol) || tol <= real_type{} || tol >= real_type{1} ||
		    config.max_iterations == 0 || config.max_grid_size == 0 ||
		    config.max_workspace_bytes == 0 || config.max_work == 0) {
			return std::unexpected(Error::InvalidConfiguration);
		}
		if (poly_b.size() == 0) {
			return std::unexpected(Error::InvalidPolynomial);
		}

		auto first_nonzero = std::optional<int>{};
		auto last_nonzero = std::optional<int>{};
		for (int index = 0; index < poly_b.size(); ++index) {
			auto const exponent_wide = static_cast<std::int64_t>(poly_b.offset()) +
			                           static_cast<std::int64_t>(index);
			if (exponent_wide < std::numeric_limits<int>::min() ||
			    exponent_wide > std::numeric_limits<int>::max()) {
				return std::unexpected(Error::ResourceOverflow);
			}
			auto const coefficient = poly_b.coeffs_dense()[index];
			if (!std::isfinite(coefficient.real()) ||
			    !std::isfinite(coefficient.imag())) {
				return std::unexpected(Error::NonFiniteInput);
			}
			if (coefficient != Scalar{}) {
				auto const exponent = static_cast<int>(exponent_wide);
				if (!first_nonzero) {
					first_nonzero = exponent;
				}
				last_nonzero = exponent;
			}
		}
		if (first_nonzero && *first_nonzero < 0) {
			return std::unexpected(Error::NonAnalyticPolynomial);
		}

		auto certified_input = polynomial::make_certified_disc_norm_input(
				poly_b, Scalar{}, real_type{1});
		if (!certified_input) {
			return std::unexpected(
					details::map_sup_norm_failure(certified_input.error()));
		}
		auto norm_options = polynomial::SupNormOptions<real_type>{};
		norm_options.tail_policy = polynomial::CoefficientTailPolicy::ExactZero;
		norm_options.coefficient_threshold = real_type{};
		norm_options.maximum_grid_size = config.max_grid_size;
		norm_options.maximum_workspace_bytes = config.max_workspace_bytes;
		norm_options.maximum_adaptive_work = config.max_work;
		auto norm_config =
				polynomial::SupNormConfig<real_type>::create(std::move(norm_options));
		if (!norm_config) {
			return std::unexpected(
					details::map_sup_norm_failure(norm_config.error()));
		}
		auto enclosure = polynomial::certify_sup_norm_on_disc(
				std::move(*certified_input), *norm_config);
		if (!enclosure) {
			return std::unexpected(details::map_sup_norm_failure(enclosure.error()));
		}
		if (!std::isfinite(enclosure->lower_bound()) ||
		    !std::isfinite(enclosure->upper_bound())) {
			return std::unexpected(Error::SupNormFailure);
		}
		if (enclosure->lower_bound() >= real_type{1}) {
			return std::unexpected(Error::InvalidPolynomial);
		}
		auto gap = contractivity_gap_lower_bound(*enclosure);
		if (!gap) {
			return std::unexpected(gap.error());
		}
		if (*gap <= tol) {
			if (enclosure->resource_evidence()) {
				return std::unexpected(details::map_sup_norm_resource(
						enclosure->resource_evidence()->kind()));
			}
			return std::unexpected(Error::InsufficientContractivityMargin);
		}

		auto working_b = poly_b.trimmed(real_type{});
		if (!first_nonzero) {
			working_b = polynomial::Laurent<Scalar>({Scalar{}}, 0);
		}
		if (!first_nonzero || (*first_nonzero == 0 && *last_nonzero == 0)) {
			auto coefficient = first_nonzero ? working_b.at(0) : Scalar{};
			auto const radicand = real_type{1} - std::norm(coefficient);
			if (!std::isfinite(radicand) || radicand < real_type{}) {
				return std::unexpected(Error::NumericalInstability);
			}
			polynomial::Laurent<Scalar> a({Scalar{std::sqrt(radicand), real_type{}}},
			                              0);
			if (exact_constant_work > config.max_work) {
				return std::unexpected(Error::WorkLimit);
			}
			auto residual =
					exact_constant_residual_upper_bound(a.at(0), working_b.at(0));
			if (!residual) {
				return std::unexpected(residual.error());
			}
			if (!std::isfinite(*residual) || *residual > tol) {
				return std::unexpected(Error::NotConverged);
			}
			return CompletionReportFactory::create(
					std::move(a), std::move(*enclosure), *gap, *residual,
					Termination::ExactConstant, 0, 0, 0, 0, 0, exact_constant_work);
		}

		auto const degree = static_cast<std::size_t>(*last_nonzero);
		auto const requested_long_double =
				std::ceil(static_cast<long double>(degree) /
		              static_cast<long double>(*gap)) +
				1.0L;
		if (!std::isfinite(requested_long_double) || requested_long_double < 0.0L ||
		    requested_long_double > static_cast<long double>(std::bit_floor(
																		std::numeric_limits<std::size_t>::max()))) {
			return std::unexpected(Error::ResourceOverflow);
		}
		auto const requested = std::max(
				std::size_t{2}, static_cast<std::size_t>(requested_long_double));
		if (requested > std::bit_floor(std::numeric_limits<std::size_t>::max())) {
			return std::unexpected(Error::ResourceOverflow);
		}
		auto grid = std::bit_ceil(requested);
		if (grid > config.max_grid_size) {
			return std::unexpected(Error::GridLimit);
		}
		if (grid > static_cast<std::size_t>(std::numeric_limits<int>::max()) ||
		    grid > static_cast<std::size_t>(
									 std::numeric_limits<Eigen::Index>::max())) {
			return std::unexpected(Error::ResourceOverflow);
		}

		auto total_work = std::size_t{};
		auto peak_grid = std::size_t{};
		auto peak_workspace = std::size_t{};
		for (std::size_t iteration = 0; iteration < config.max_iterations;
		     ++iteration) {
			auto workspace = modeled_workspace_bytes<Scalar>(
					grid, degree, static_cast<std::size_t>(working_b.size()));
			if (!workspace) {
				return std::unexpected(workspace.error());
			}
			if (*workspace > config.max_workspace_bytes) {
				return std::unexpected(Error::WorkspaceLimit);
			}
			auto iteration_work = modeled_iteration_work<Scalar>(
					grid, degree, static_cast<std::size_t>(working_b.size()));
			if (!iteration_work) {
				return std::unexpected(iteration_work.error());
			}
			auto prospective_work = checked_add(total_work, *iteration_work);
			if (!prospective_work) {
				return std::unexpected(Error::ResourceOverflow);
			}
			if (*prospective_work > config.max_work) {
				return std::unexpected(Error::WorkLimit);
			}
			total_work = *prospective_work;
			peak_grid = std::max(peak_grid, grid);
			peak_workspace = std::max(peak_workspace, *workspace);

			auto const b_unity = working_b.try_evaluate_at_roots_of_unity(grid);
			if (!b_unity) {
				return std::unexpected(map_polynomial_failure(b_unity.error()));
			}
			if (b_unity->size() != grid) {
				return std::unexpected(Error::NumericalInstability);
			}
			Vec logarithm(static_cast<Eigen::Index>(grid));
			{
				auto logarithm_status = std::vector<Status>(grid);
				auto logarithm_at = [&](std::size_t index) -> Status {
					auto const point = (*b_unity)[index];
					auto const remainder = real_type{1} - std::norm(point);
					if (!std::isfinite(remainder) || remainder <= real_type{}) {
						return std::unexpected(Error::NumericalInstability);
					}
					auto const value = real_type{0.5} * std::log(remainder);
					if (!std::isfinite(value)) {
						return std::unexpected(Error::NumericalInstability);
					}
					logarithm[static_cast<Eigen::Index>(index)] =
							Scalar{value, real_type{}};
					return {};
				};
				run_pointwise<task_execution_policy, logarithm_stage>(
						grid, logarithm_status, logarithm_at);
				if (auto failure = first_indexed_failure(logarithm_status)) {
					return std::unexpected(*failure);
				}
			}

			auto interpolated_log =
					interpolate_laurent_impl<Scalar>(logarithm, 1.0, 0.0);
			if (!interpolated_log) {
				return std::unexpected(interpolated_log.error());
			}
			auto analytic_log = interpolated_log->schwarz_transform();
			auto const analytic_values =
					analytic_log.try_evaluate_at_roots_of_unity(grid);
			if (!analytic_values) {
				return std::unexpected(map_polynomial_failure(analytic_values.error()));
			}
			if (analytic_values->size() != grid) {
				return std::unexpected(Error::NumericalInstability);
			}
			Vec factor_values(static_cast<Eigen::Index>(grid));
			{
				auto exponential_status = std::vector<Status>(grid);
				auto exponential_at = [&](std::size_t index) -> Status {
					auto const value = std::exp((*analytic_values)[index]);
					if (!std::isfinite(value.real()) || !std::isfinite(value.imag())) {
						return std::unexpected(Error::NumericalInstability);
					}
					factor_values[static_cast<Eigen::Index>(index)] = value;
					return {};
				};
				run_pointwise<task_execution_policy, exponential_stage>(
						grid, exponential_status, exponential_at);
				if (auto failure = first_indexed_failure(exponential_status)) {
					return std::unexpected(*failure);
				}
			}
			auto interpolated_a =
					interpolate_laurent_impl<Scalar>(factor_values, 1.0, 0.0);
			if (!interpolated_a) {
				return std::unexpected(interpolated_a.error());
			}
			auto a = interpolated_a->truncate(-static_cast<int>(degree), 0);
			for (int index = 0; index < a.size(); ++index) {
				auto const coefficient = a.coeffs_dense()[index];
				if (!std::isfinite(coefficient.real()) ||
				    !std::isfinite(coefficient.imag())) {
					return std::unexpected(Error::NumericalInstability);
				}
			}
			auto residual =
					coefficient_l1_residual_upper_bound_impl<Scalar>(a, working_b);
			if (!residual) {
				return std::unexpected(residual.error());
			}
			if (config.verbose) {
				spdlog::info("Weiss: grid = {}, certified residual upper = {}", grid,
				             *residual);
			}
			if (std::isfinite(*residual) && *residual <= tol) {
				return CompletionReportFactory::create(
						std::move(a), std::move(*enclosure), *gap, *residual,
						Termination::CertifiedResidual, iteration + 1, grid, peak_grid,
						*workspace, peak_workspace, total_work);
			}
			if (iteration + 1 == config.max_iterations) {
				return std::unexpected(Error::NotConverged);
			}
			if (grid > std::numeric_limits<std::size_t>::max() / 2) {
				return std::unexpected(Error::ResourceOverflow);
			}
			grid *= 2;
			if (grid > config.max_grid_size) {
				return std::unexpected(Error::GridLimit);
			}
			if (grid > static_cast<std::size_t>(std::numeric_limits<int>::max()) ||
			    grid > static_cast<std::size_t>(
										 std::numeric_limits<Eigen::Index>::max())) {
				return std::unexpected(Error::ResourceOverflow);
			}
		}
		return std::unexpected(Error::NotConverged);
	};

 public:
	/** Checked, non-specializable entrypoint that alone mints reports. */
	inline static constexpr auto complete =
			[]<complex_number Scalar>(
					polynomial::Laurent<Scalar> const& poly_b,
					real_t<Scalar> tol,
					Options const& config) -> CompletionResult<Scalar>
		requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
	{
		using Result = CompletionResult<Scalar>;
		auto result = std::optional<Result>{};
		auto session = [&]() noexcept {
			result.emplace(translate_resource_exceptions([&]() -> Result {
				return complete_checked.template operator()<Scalar>(poly_b, tol,
				                                                    config);
			}));
		};
		qsp_tools::detail::task_runtime::run_session(session);
		return std::move(*result);
	};

 private:
	CompletionReportFactory() = delete;
};
/** @endcond */

}  // namespace details

/**
 * @brief Certify and construct the Weiss factor \f$A\f$ for analytic \f$B\f$.
 *
 * Admission requires a certified upper bound strictly below `1 - tol`.
 * Success retains that enclosure and an outward-rounded coefficient-l1 upper
 * bound on \f$|A|^2 + |B|^2 - 1\f$ over the unit circle. Norm admission uses
 * exact-zero tail semantics. A resource-limited enclosure may still admit the
 * target when its conservative upper bound proves the strict margin; otherwise
 * its resource dimension is returned as a typed Weiss limit.
 */
template <complex_number Scalar>
	requires quest_qsvt::intervals::production_interval_endpoint<real_t<Scalar>>
[[nodiscard]] auto complete(
		polynomial::Laurent<Scalar> const& poly_b,
		real_t<Scalar> tol = polynomial::machine_threshold<Scalar>(),
		Options const& config = {}) -> CompletionResult<Scalar> {
	return details::CompletionReportFactory::complete(poly_b, tol, config);
}

}  // namespace qsp_tools::weiss

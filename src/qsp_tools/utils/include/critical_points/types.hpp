//
// Critical point location using Interval Newton and interval arithmetic.
//
#pragma once

#include <algorithm>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <queue>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

#include <fmt/format.h>
#include <spdlog/spdlog.h>
#include <range/v3/range/conversion.hpp>
#include <range/v3/view/drop.hpp>
#include <range/v3/view/transform.hpp>

#include "function_info.hpp"
#include "interval_derivative.hpp"

namespace qsp_tools::critical_point {

/**
 * @file critical_points.hpp
 * @brief Interval-Newton based critical point finding utilities for QSP/QSVT.
 *
 * This header provides:
 * - A robust Interval Newton solver for root isolation with interval
 *   arithmetic and automatic bisection.
 * - A critical point finder that locates and classifies extrema by finding
 *   roots of \f$f'(x)\f$ and using interval second-derivative tests.
 * - Configuration knobs for tolerance, contraction, iteration/bisection caps,
 *   and uniqueness verification.
 *
 * The implementation leverages quest_qsvt interval arithmetic and autodiff dual
 * numbers (via interval-aware duals) to compute interval derivatives. It is
 * designed for numerical robustness in the presence of rounding and model
 * uncertainties, commonly encountered when fitting QSP/QSVT polynomials.
 */

/**
 * @brief Concept for functions mapping an interval to an interval.
 *
 * A type `F` models `interval_function<R>` if `f(interval_t<R>)` is defined
 * and returns an `interval_t<R>`. This is used for both the function and its
 * derivatives in the Interval Newton solver.
 */
template <typename F, typename R>
concept interval_function = requires(F f, interval_t<R> x) {
	{ std::invoke(f, x) } -> std::convertible_to<interval_t<R>>;
};

/**
 * @brief Error codes signaled by critical point routines.
 */
enum struct CriticalPointError : std::uint8_t {
	InvalidDomain,
	NumericalInstability,
	MaxIterationsExceeded,
	DerivativeUndefined,
	NoRootsFound,
	IntervalArithmeticFailure,
	EmptyInterval
};

/**
 * @brief Classification of a critical point using interval second derivative.
 */
enum struct CriticalPointType : std::uint8_t {
	LocalMinimum,
	LocalMaximum,
	InflectionPoint,
	Undetermined
};

/**
 * @brief Status of a single Interval-Newton refinement step.
 */
enum struct NewtonResult : std::uint8_t {
	Converged,
	Progress,
	NoProgress,
	EmptyIntersection
};

/**
 * @brief Result of a single Newton refinement on an interval.
 *
 * @tparam T Real floating-point type.
 * Members:
 * - `refined_interval`: intersection of the Newton image with the input.
 * - `result`: outcome classification.
 * - `contraction_ratio`: `new_width / old_width` for progress heuristics.
 */
template <interval_real T>
struct NewtonStep {
	interval_t<T> refined_interval;
	NewtonResult result;
	T contraction_ratio;
};

/**
 * @brief A finalized isolated solution interval produced by the solver.
 *
 * @tparam T Real floating-point type.
 * Members:
 * - `interval`: the isolated interval believed to contain a unique root.
 * - `width`: cached width of the interval.
 * - `iterations`: iteration count used to isolate this interval.
 */
template <interval_real T>
struct Solution {
	interval_t<T> interval;
	T width;
	std::size_t iterations;
};

template <interval_real T>
using SolutionResult =
		std::expected<std::vector<Solution<T>>, CriticalPointError>;

namespace details {
constexpr std::size_t MAX_ITERARIONS = 1000;
constexpr std::size_t MAX_DIVISIONS = 50;
constexpr std::size_t MAX_WORK_ITEMS = 8192;
constexpr std::size_t MAX_QUEUE_SIZE = 8192;
}  // namespace details

/**
 * @brief Configuration options for the Interval Newton algorithm.
 *
 * - tolerance: Target interval width for convergence checks.
 * - min_contraction: Minimum acceptable width reduction to consider a step
 *   as progress; otherwise the interval is bisected.
 * - max_iterations: Upper bound on total Newton iterations per branch.
 * - max_bisections: Upper bound on bisection depth.
 * - max_work_items: Upper bound on total queued intervals processed.
 * - max_queue_size: Upper bound on pending intervals in the work queue.
 * - verify_uniqueness: If true, require df(x) to exclude zero on the final
 *   interval, ensuring uniqueness of the root.
 * - verbose_output: If true, emits debug logging via spdlog.
 */
template <interval_real T>
struct NewtonConfig {
	T tolerance = T{1e-10};
	T min_contraction = T{0.9};
	std::size_t max_iterations = details::MAX_ITERARIONS;
	std::size_t max_bisections = details::MAX_DIVISIONS;
	std::size_t max_work_items = details::MAX_WORK_ITEMS;
	std::size_t max_queue_size = details::MAX_QUEUE_SIZE;
	bool verify_uniqueness = true;
	bool verbose_output = false;
};
}  // namespace qsp_tools::critical_point

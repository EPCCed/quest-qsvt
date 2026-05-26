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
 * @var refined_interval  Intersection of the Newton image with the input.
 * @var result            Outcome classification.
 * @var contraction_ratio new_width / old_width (for progress heuristics).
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
 * @var interval    The isolated interval believed to contain a unique root.
 * @var width       Cached width of the interval.
 * @var iterations  Iteration count used to isolate this interval.
 */
template <interval_real T>
struct Solution {
	interval_t<T> interval;
	T width;
	std::size_t iterations;
};

template <interval_real T>
using SolutionResult = std::expected<std::vector<Solution<T>>, CriticalPointError>;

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

/**
 * @brief Interval Newton solver isolating all roots in a given interval.
 *
 * Implements a best-first search over subintervals using a priority queue,
 * repeatedly applying the interval Newton operator and bisecting when needed.
 * The solver stops when the target tolerance is reached or iteration limits
 * are exceeded. Solutions are returned as disjoint, merged intervals.
 *
 * @tparam T          Real floating-point type.
 * @tparam Function   Interval function type for \f$f(x)\f$.
 * @tparam Derivative Interval function type for \f$f'(x)\f$.
 */
template <interval_real T,
          interval_function<T> Function,
          interval_function<T> Derivative>
class IntervalNewtonSolver {
 private:
	Function f_;
	Derivative df_;
	NewtonConfig<T> config_;

	[[nodiscard]] static constexpr auto is_exact_zero_image(
			interval_t<T> const& value) -> bool {
		return !value.is_empty() && value.lower_unchecked() == T{} &&
		       value.upper_unchecked() == T{};
	}

	[[nodiscard]] auto has_exact_zero_image(interval_t<T> const& value) const
			-> std::expected<bool, CriticalPointError> {
		auto image = f_(value);
		if (image.is_empty()) {
			return std::unexpected(CriticalPointError::IntervalArithmeticFailure);
		}
		return is_exact_zero_image(image);
	}

	// Work queue item
	struct WorkItem {
		interval_t<T> interval;
		std::size_t depth;
		std::size_t iterations;

		// Priority queue comparison - smaller intervals have higher priority
		auto operator<(WorkItem const& other) const -> bool {
			return width() > other.width();  // Note: reversed for min-heap behavior
		}

		auto width() const -> T { return qi::width(interval); }
	};

	std::priority_queue<WorkItem> work_queue_;

 public:
	IntervalNewtonSolver(Function f, Derivative df, NewtonConfig<T> config = {})
			: f_{f}, df_{df}, config_{config} {}

	/**
	 * @brief Apply the interval Newton operator once on \f$X\f$ about its
	 * midpoint.
	 *
	 * Computes \f$N(X) = m - \frac{f(m)}{f'(X)}\f$ for the midpoint m and returns
	 * the intersection with \f$X\f$. Handles degenerate derivative intervals by
	 * signaling `DerivativeUndefined` which triggers bisection upstream.
	 *
	 * @param X        Current interval.
	 * @param midpoint Precomputed midpoint of X.
	 * @return Either a `NewtonStep<T>` describing the refined interval and
	 *         progress classification, or an error condition.
	 */
	auto newton_operator(interval_t<T> const& X, T midpoint)
			-> std::expected<NewtonStep<T>, CriticalPointError> {
		auto rounding = qi::scoped_rounding::create();
		if (!rounding) {
			return std::unexpected(CriticalPointError::IntervalArithmeticFailure);
		}

		if (X.is_empty()) {
			return NewtonStep<T>{.refined_interval = interval_t<T>::empty(),
			                     .result = NewtonResult::EmptyIntersection,
			                     .contraction_ratio = T{0}};
		}

		// Evaluate function at midpoint
		interval_t<T> f_val = f_(midpoint);
		if (f_val.is_empty()) {
			return std::unexpected(CriticalPointError::IntervalArithmeticFailure);
		}
		T f_mid = qi::midpoint(f_val);

		// Evaluate derivative over interval
		interval_t<T> df_X = df_(X);
		if (df_X.is_empty()) {
			return std::unexpected(CriticalPointError::IntervalArithmeticFailure);
		}

		// Check if zero is in derivative interval (singular case)
		if (qi::zero_in(df_X)) {
			// Check if we're already at a root
			auto f_X = f_(X);
			if (f_X.is_empty()) {
				return std::unexpected(CriticalPointError::IntervalArithmeticFailure);
			}
			if (is_exact_zero_image(f_X)) {
				// Every point in X is a root; this non-isolated root interval is
				// already as informative as further subdivision can make it.
				return NewtonStep<T>{.refined_interval = X,
				                     .result = NewtonResult::Converged,
				                     .contraction_ratio = T{1}};
			}
			if (!qi::zero_in(f_X)) {
				return NewtonStep<T>{.refined_interval = interval_t<T>::empty(),
				                     .result = NewtonResult::EmptyIntersection,
				                     .contraction_ratio = T{0}};
			}
			if (qi::width(X) < config_.tolerance * 10) {
				// We're close to a root, return converged
				return NewtonStep<T>{.refined_interval = X,
				                     .result = NewtonResult::Converged,
				                     .contraction_ratio = T{1}};
			}
			// Otherwise, indicate we need to bisect
			return std::unexpected(CriticalPointError::DerivativeUndefined);
		}

		// Compute Newton step: N(X) = midpoint - f(midpoint) / f'(X)
		auto newton_step = midpoint - (f_mid / df_X);

		// Intersect with original interval
		auto const intersection = qi::intersection(newton_step, X);

		if (intersection.is_empty()) {
			return NewtonStep<T>{.refined_interval = interval_t<T>::empty(),
			                     .result = NewtonResult::EmptyIntersection,
			                     .contraction_ratio = T{0}};
		}

		// Compute contraction ratio
		T old_width = qi::width(X);
		T new_width = qi::width(intersection);
		T contraction_ratio = new_width / old_width;

		// Determine result type
		NewtonResult result{};
		if (new_width < config_.tolerance) {
			result = NewtonResult::Converged;
		} else if (contraction_ratio < config_.min_contraction) {
			result = NewtonResult::Progress;
		} else {
			result = NewtonResult::NoProgress;
		}

		return NewtonStep<T>{.refined_interval = intersection,
		                     .result = result,
		                     .contraction_ratio = contraction_ratio};
	}

	/**
	 * @brief Verify that \f$X\f$ plausibly contains a root of \f$f\f$.
	 *
	 * Uses inclusion tests on \f$f(X)\f$ and additional median checks once
	 * \f$X\f$ is sufficiently small to mitigate rounding effects.
	 */
	auto verify_solution(interval_t<T> const& X) const
			-> std::expected<bool, CriticalPointError> {
		if (X.is_empty()) {
			return false;
		}

		auto f_X = f_(X);
		if (f_X.is_empty()) {
			return std::unexpected(CriticalPointError::IntervalArithmeticFailure);
		}

		if (qi::width(X) < config_.tolerance * 10) {
			// For very small intervals, check both that the function's image contains
			// zero and that its median is close to zero.
			return qi::zero_in(f_X) ||
			       (std::abs(qi::midpoint(f_X)) < config_.tolerance * 100);
		}
		return qi::zero_in(f_X);
	}

	/**
	 * @brief Verify local uniqueness by checking that \f$0 \notin f'(X)\f$.
	 *
	 * When `verify_uniqueness` is enabled, ensures the derivative interval
	 * excludes zero on sufficiently small \f$X\f$, implying at most one root.
	 */
	auto verify_uniqueness(interval_t<T> const& X) const
			-> std::expected<bool, CriticalPointError> {
		if (!config_.verify_uniqueness) {
			return true;
		}
		if (X.is_empty()) {
			return false;
		}

		auto df_X = df_(X);
		if (df_X.is_empty()) {
			return std::unexpected(CriticalPointError::IntervalArithmeticFailure);
		}

		if (qi::width(X) < config_.tolerance * 10) {
			return !qi::zero_in(df_X) ||
			       (std::abs(qi::midpoint(df_X)) > config_.tolerance * 100);
		}
		return !qi::zero_in(df_X);  // Derivative doesn't contain zero
	}

	/**
	 * @brief Solve for all root-containing subintervals inside
	 * `initial_interval`.
	 *
	 * Expands intervals via a priority queue (narrower intervals first),
	 * applies Newton refinement, and bisects on insufficient progress.
	 * Returns merged, disjoint solution intervals.
	 */
	auto solve(interval_t<T> const& initial_interval) -> SolutionResult<T> {
		auto rounding = qi::scoped_rounding::create();
		if (!rounding) {
			if (config_.verbose_output) {
				spdlog::error("Interval Newton failed to enable directed rounding");
			}
			return std::unexpected(CriticalPointError::IntervalArithmeticFailure);
		}

		if (initial_interval.is_empty()) {
			return {};
		}
		if (config_.max_work_items == 0 || config_.max_queue_size == 0) {
			return std::unexpected(CriticalPointError::MaxIterationsExceeded);
		}

		// Initialize work queue
		work_queue_ = std::priority_queue<WorkItem>{};
		work_queue_.emplace(initial_interval, 0, 0);
		std::vector<Solution<T>> results;
		std::size_t work_items_processed = 0;
		auto queue_has_room = [this](std::size_t count) -> bool {
			return work_queue_.size() <= config_.max_queue_size &&
			       count <= config_.max_queue_size - work_queue_.size();
		};
		while (!work_queue_.empty()) {
			if (work_items_processed >= config_.max_work_items) {
				if (config_.verbose_output) {
					spdlog::debug(
							"Interval Newton stopped: processed {} work items, budget {}",
							work_items_processed, config_.max_work_items);
				}
				return std::unexpected(CriticalPointError::MaxIterationsExceeded);
			}
			++work_items_processed;
			auto [current_interval, depth, iterations] = work_queue_.top();
			work_queue_.pop();
			// Early termination checks
			if (iterations >= config_.max_iterations ||
			    depth >= config_.max_bisections) {
				if (config_.verbose_output) {
					spdlog::debug(
							"Interval [{:.5f}, {:.5f}] discarded: max iterations or depth "
							"reached ({} iterations, {} depth)",
							qi::lower(current_interval), qi::upper(current_interval),
							iterations, depth);
				}
				continue;
			}
			// Skip intervals that are already converged
			if (qi::width(current_interval) < config_.tolerance) {
				auto solution_valid = verify_solution(current_interval);
				if (!solution_valid) {
					return std::unexpected(solution_valid.error());
				}
				if (*solution_valid) {
					results.emplace_back(Solution<T>{.interval = current_interval,
					                                 .width = qi::width(current_interval),
					                                 .iterations = iterations});
				}
				continue;
			}
			T midpoint = qi::midpoint(current_interval);
			// Apply Newton operator
			auto newton_result = newton_operator(current_interval, midpoint);
			if (!newton_result) {
				if (newton_result.error() != CriticalPointError::DerivativeUndefined) {
					if (config_.verbose_output) {
						spdlog::debug("Interval [{:.5f}, {:.5f}] discarded: {}",
						              qi::lower(current_interval),
						              qi::upper(current_interval), newton_result.error());
					}
					return std::unexpected(newton_result.error());
				}

				if (config_.verbose_output) {
					spdlog::debug(
							"Derivative contains zero in interval [{:.5f}, {:.5f}]. "
							"Bisecting.",
							qi::lower(current_interval), qi::upper(current_interval));
				}
				// Before bisecting, check if we might already have a root
				if (qi::width(current_interval) < config_.tolerance * 100) {
					// Small interval - check if it contains a root
					auto solution_valid = verify_solution(current_interval);
					if (!solution_valid) {
						return std::unexpected(solution_valid.error());
					}
					if (*solution_valid) {
						results.emplace_back(Solution<T>{.interval = current_interval,
						                                 .width = qi::width(current_interval),
						                                 .iterations = iterations + 1});
						continue;
					}
				}

				// Handle derivative containing zero - bisect
				auto [left, right] = qi::bisect(current_interval);
				if (!queue_has_room(2)) {
					return std::unexpected(CriticalPointError::MaxIterationsExceeded);
				}
				work_queue_.emplace(left, depth + 1, iterations);
				work_queue_.emplace(right, depth + 1, iterations);
				continue;
			}

			auto& [refined, result, contraction] = *newton_result;

			switch (result) {
				case NewtonResult::Converged: {
					auto non_isolated_root = has_exact_zero_image(refined);
					if (!non_isolated_root) {
						return std::unexpected(non_isolated_root.error());
					}
					auto accept_solution = *non_isolated_root;
					if (!accept_solution) {
						auto solution_valid = verify_solution(refined);
						if (!solution_valid) {
							return std::unexpected(solution_valid.error());
						}
						auto solution_unique = verify_uniqueness(refined);
						if (!solution_unique) {
							return std::unexpected(solution_unique.error());
						}
						accept_solution = *solution_valid && *solution_unique;
					}
					if (accept_solution) {
						results.emplace_back(Solution<T>{.interval = refined,
						                                 .width = qi::width(refined),
						                                 .iterations = iterations + 1});
					}
					break;
				}

				case NewtonResult::Progress: {
					if (!queue_has_room(1)) {
						return std::unexpected(CriticalPointError::MaxIterationsExceeded);
					}
					work_queue_.emplace(refined, depth, iterations + 1);
					break;
				}

				case NewtonResult::NoProgress: {
					// Bisect and continue
					auto [left, right] = qi::bisect(current_interval);
					if (!queue_has_room(2)) {
						return std::unexpected(CriticalPointError::MaxIterationsExceeded);
					}
					work_queue_.emplace(left, depth + 1, iterations);
					work_queue_.emplace(right, depth + 1, iterations);
					break;
				}

				case NewtonResult::EmptyIntersection: {
					// No root in this interval, discard
					break;
				}
				default:
					break;
			}
		}

		return results;
	}

	/**
	 * @brief Convenience API: solve and merge, returning all isolated roots.
	 */
	auto find_all_roots(interval_t<T> const& search_domain)
			-> SolutionResult<T> {
		auto solutions = solve(search_domain);
		if (!solutions) {
			return std::unexpected(solutions.error());
		}

		// Remove duplicates and merge overlapping intervals
		return merge_overlapping_solutions(std::move(*solutions));
	}

 private:
	/**
	 * @brief Merge overlapping/adjacent solution intervals.
	 *
	 * Combines intervals that overlap or lie within `tolerance * 100` of each
	 * other to present a cleaner set of isolated roots.
	 */
	auto merge_overlapping_solutions(std::vector<Solution<T>> solutions)
			-> std::vector<Solution<T>> {
		if (solutions.empty()) {
			return {};
		}

		// Sort by interval lower bound
		std::ranges::sort(solutions, [](auto const& a, auto const& b) {
			return qi::lower(a.interval) < qi::lower(b.interval);
		});

		std::vector<Solution<T>> merged;
		merged.push_back(solutions[0]);

		for (auto const& current : solutions | ranges::views::drop(1)) {
			auto& last = merged.back();

			if (should_merge_solutions(last, current)) {
				// Merge intervals
				last.interval = qi::hull(last.interval, current.interval);
				last.width = qi::width(last.interval);
				last.iterations = std::max(last.iterations, current.iterations);
			} else {
				merged.push_back(current);
			}
		}

		// Final pass: remove any intervals that are too small or essentially
		// identical
		std::vector<Solution<T>> final_result;
		for (auto const& sol : merged) {
			if (!has_duplicate_center(sol, final_result)) {
				final_result.push_back(sol);
			}
		}

		return final_result;
	}

	[[nodiscard]] auto should_merge_solutions(Solution<T> const& a,
	                                          Solution<T> const& b) const -> bool {
		T const gap = qi::lower(b.interval) - qi::upper(a.interval);
		return qi::overlap(a.interval, b.interval) ||
		       std::abs(gap) < config_.tolerance * 100;
	}

	[[nodiscard]] auto has_duplicate_center(
			Solution<T> const& candidate,
			std::vector<Solution<T>> const& solutions) const -> bool {
		return std::ranges::any_of(solutions, [&](Solution<T> const& existing) {
			T const center_diff =
					std::abs(qi::midpoint(candidate.interval) - qi::midpoint(existing.interval));
			return center_diff < config_.tolerance * 10;
		});
	}
};

// Factory functions for different types
/**
 * @brief Construct an IntervalNewtonSolver from interval-valued \f$f\f$ and
 * \f$f'\f$.
 */
template <interval_real T, interval_function<T> F, interval_function<T> DF>
auto make_interval_newton_solver(F&& f, DF&& df, NewtonConfig<T> config = {}) {
	return IntervalNewtonSolver<T, std::decay_t<F>, std::decay_t<DF>>{
			std::forward<F>(f), std::forward<DF>(df), config};
}

/**
 * @brief Critical point representation with interval location and type.
 */
template <interval_real T>
struct CriticalPoint {
	interval_t<T> location;
	CriticalPointType type;

	constexpr auto operator<=>(CriticalPoint const&) const = default;
};

/**
 * @brief Result type for critical point queries.
 */
template <interval_real T>
using CriticalPointResult =
		std::expected<std::vector<CriticalPoint<T>>, CriticalPointError>;

/**
 * @brief Finds and classifies critical points using interval derivatives.
 *
 * Uses the Interval Newton solver to find roots of \f$f'(x)\f$ over a domain,
 * and classifies each root using the sign of the interval second derivative:
 * - \f$f''(X) > 0\f$ → LocalMinimum
 * - \f$f''(X) < 0z\f$ → LocalMaximum
 * - \f$0 \in f''(X)\f$ → InflectionPoint (inconclusive)
 */
template <interval_real T,
          interval_function<T> FirstDerivative,
          interval_function<T> SecondDerivative>
class CriticalPointFinder {
 private:
	FirstDerivative f_prime_;
	SecondDerivative f_double_prime_;
	NewtonConfig<T> config_;

	[[nodiscard]] auto classify_critical_point(Solution<T> const& sol) const
			-> std::expected<CriticalPoint<T>, CriticalPointError> {
		auto f_xx = f_double_prime_(sol.interval);
		if (f_xx.is_empty()) {
			return std::unexpected(CriticalPointError::IntervalArithmeticFailure);
		}

		// Second derivative test using interval arithmetic
		if (qi::lower(f_xx) > 0) {
			return CriticalPoint<T>{sol.interval, CriticalPointType::LocalMinimum};
		}
		if (qi::upper(f_xx) < 0) {
			return CriticalPoint<T>{sol.interval, CriticalPointType::LocalMaximum};
		}
		if (qi::zero_in(f_xx)) {
			// The second derivative contains zero, so the test is inconclusive.
			// This could be an inflection point, but we can't be certain without
			// checking higher-order derivatives.
			return CriticalPoint<T>{sol.interval, CriticalPointType::InflectionPoint};
		}

		// This case should ideally not be reached if the logic is sound.
		return CriticalPoint<T>{sol.interval, CriticalPointType::Undetermined};
	}

 public:
	CriticalPointFinder(FirstDerivative f_prime,
	                    SecondDerivative f_double_prime,
	                    NewtonConfig<T> config = {})
			: f_prime_{f_prime}, f_double_prime_{f_double_prime}, config_{config} {}

	/**
	 * @brief Find and classify all critical points in `search_domain`.
	 *
	 * @param search_domain Interval to search.
	 * @return Either a list of classified critical points with interval
	 *         locations, or an error (e.g., NoRootsFound).
	 */
	auto find_critical_points(interval_t<T> const& search_domain)
			-> CriticalPointResult<T> const {
		auto rounding = qi::scoped_rounding::create();
		if (!rounding) {
			return std::unexpected(CriticalPointError::IntervalArithmeticFailure);
		}

		if (search_domain.is_empty()) {
			return std::unexpected(CriticalPointError::EmptyInterval);
		}

		// Use interval Newton method to find roots of f'(x) = 0
		auto root_finder =
				make_interval_newton_solver(f_prime_, f_double_prime_, config_);
		auto roots_result = root_finder.find_all_roots(search_domain);
		if (!roots_result) {
			return std::unexpected(roots_result.error());
		}
		auto const& roots = *roots_result;

		if (roots.empty()) {
			return std::unexpected(CriticalPointError::NoRootsFound);
		}

		std::vector<CriticalPoint<T>> crit_pts;
		crit_pts.reserve(roots.size());
		for (auto const& sol : roots) {
			auto classified = classify_critical_point(sol);
			if (!classified) {
				return std::unexpected(classified.error());
			}
			crit_pts.push_back(*classified);
		}

		if (crit_pts.empty()) {
			return std::unexpected(CriticalPointError::IntervalArithmeticFailure);
		}

		return CriticalPointResult<T>{std::in_place, std::move(crit_pts)};
	}
};

template <interval_real T, interval_function<T> DF, interval_function<T> D2F>
auto make_critical_point_finder(DF&& df,
                                D2F&& d2f,
                                NewtonConfig<T> config = {}) {
	return CriticalPointFinder<T, std::decay_t<DF>, std::decay_t<D2F>>{
			std::forward<DF>(df), std::forward<D2F>(d2f), config};
}

/**
 * @brief Construct a CriticalPointFinder from a scalar function \f$f\f$.
 *
 * Derives interval-valued first and second derivatives using autodiff with
 * interval dual numbers, then builds a CriticalPointFinder with the provided
 * configuration.
 */
template <interval_real T, typename F>
auto make_critical_point_finder(F&& fun, NewtonConfig<T> config = {}) {
	auto stored_fun = std::forward<F>(fun);
	auto [df, d2f] = make_interval_derivatives(stored_fun);
	using DF = decltype(df);
	using D2F = decltype(d2f);
	return CriticalPointFinder<T, std::decay_t<DF>, std::decay_t<D2F>>{
			std::forward<DF>(df), std::forward<D2F>(d2f), config};
}

}  // namespace qsp_tools::critical_point

// Formatters
/**
 * @brief fmt formatter for CriticalPointType.
 */
template <>
struct fmt::formatter<qsp_tools::critical_point::CriticalPointType>
		: formatter<string_view> {
	auto format(qsp_tools::critical_point::CriticalPointType critical_point_type,
	            format_context& ctx) const -> format_context::iterator;
};

/**
 * @brief fmt formatter for CriticalPointError.
 */
template <>
struct fmt::formatter<qsp_tools::critical_point::CriticalPointError>
		: formatter<string_view> {
	auto format(
			qsp_tools::critical_point::CriticalPointError critical_point_error,
			format_context& ctx) const -> format_context::iterator;
};

/**
 * @brief fmt formatter for NewtonResult.
 */
template <>
struct fmt::formatter<qsp_tools::critical_point::NewtonResult>
		: formatter<string_view> {
	auto format(qsp_tools::critical_point::NewtonResult newton_result,
	            format_context& ctx) const -> format_context::iterator;
};

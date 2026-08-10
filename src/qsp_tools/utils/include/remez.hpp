//
// Remez exchange algorithm for Chebyshev (minimax) polynomial approximation.
//
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <numbers>
#include <optional>
#include <tuple>
#include <vector>

#include <spdlog/spdlog.h>
#include <Eigen/Eigen>
#include <range/v3/algorithm/sort.hpp>
#include <range/v3/range/conversion.hpp>
#include <range/v3/view/iota.hpp>
#include <range/v3/view/transform.hpp>

#include "chebyshev.hpp"
#include "critical_points.hpp"
#include "function_info.hpp"
#include "interval_derivative.hpp"

namespace qsp_tools::remez {

/**
 * @file remez.hpp
 * @brief Chebyshev-basis Remez exchange approximation on a real interval.
 *
 * Implements a practical variant of the Remez exchange algorithm to compute
 * a degree-n polynomial p that minimises the maximum error ||f - p||_∞ on a
 * finite interval [a, b]. The implementation uses:
 * - Chebyshev basis to form a well-conditioned linear system at alternation
 *   points (n+2 control points).
 * - Evidence-bearing interval root isolation to locate error extrema.
 * - Domain mappings to and from [-1, 1] for Chebyshev evaluation.
 *
 * Returned coefficients are in the Chebyshev basis for the target interval
 * [a, b].
 */

enum struct CriticalPointFailurePolicy : std::uint8_t {
	UseEndpointCandidates,
	Abort
};

/**
 * @brief Result of a Remez approximation run.
 */
template <critical_point::interval_real Real>
struct RemezResult {
	Eigen::Matrix<Real, Eigen::Dynamic, 1>
			coefficients;  // Coefficients in Chebyshev basis for [a,b]
	Real error{};
	int iterations{};
	critical_point::interval_t<Real> domain{-1, 1};
	std::optional<critical_point::CriticalPointError> critical_point_error{};
	/// True only when every stationary-root branch was resolved and no
	/// stationary zero region remained.
	bool critical_point_search_complete{false};
	/// True only when an explicit Remez convergence criterion was met.
	bool converged{false};
};

/**
 * @brief Configuration parameters for the Remez algorithm.
 *
 * - tolerance: Relative criterion on alternation error change.
 * - abs_tolerance: Absolute criterion to guard small-error regimes.
 * - max_iterations: Iteration cap for the exchange loop.
 * - finder_config: Validated resource limits for stationary root isolation.
 * - critical_point_failure_policy: Whether incomplete/failed critical search
 *   is fatal or recorded while falling back to scan and endpoint candidates.
 * - verbose: Enable logging of iteration details.
 */
template <critical_point::interval_real Real>
struct RemezParams {
	Real tolerance = Real(1e-12);
	Real abs_tolerance = Real(1e-14);
	int max_iterations = 100;
	critical_point::RootIsolationConfig<Real> finder_config{};
	CriticalPointFailurePolicy critical_point_failure_policy{
			CriticalPointFailurePolicy::UseEndpointCandidates};
	bool verbose = false;
};

template <critical_point::interval_real Real>
class RemezApproximation {
 public:
	using Result = std::optional<RemezResult<Real>>;
	using Params = RemezParams<Real>;

	explicit RemezApproximation(Params params = {}) : params_(params) {}

	/**
	 * @brief Compute a degree-`degree` minimax approximation of `fun` on
	 * `domain`.
	 *
	 * Forms an n+2 point alternation set in the standard domain [-1, 1],
	 * solves the Chebyshev linear system with alternating signs to obtain
	 * coefficients and error E, locates the maximum of the error function via
	 * interval critical-point search, and exchanges the weakest alternation
	 * point. Stops when the maximum error is near-equioscillating within the
	 * configured tolerances.
	 *
	 * @tparam F   Callable type convertible to Real when evaluated on Real.
	 * @param fun  Objective function f(x) to approximate.
	 * @param degree Degree n of the approximating polynomial.
	 * @param domain Real interval [a, b] (defaults to [-1, 1]).
	 * @return Optional result with Chebyshev coefficients for [a, b], the
	 *         estimated error amplitude and the iteration count.
	 */
	template <typename F>
	auto approximate(F&& fun,
	                 int degree,
	                 critical_point::interval_t<Real> const& domain = {
											 -1, 1}) const -> Result {
		if (params_.verbose) {
			spdlog::info("Remez approximation starting");
		}
		// Store function with perfect forwarding to avoid lifetime issues
		auto stored_func = std::forward<F>(fun);

		// Mapping function domain onto [-1, 1] interval
		auto trans_to_standard = [domain](auto x) {
			auto const a = critical_point::qi::lower(domain);
			auto const b = critical_point::qi::upper(domain);
			return (a + b - Real(2.0) * x) / (a - b);
		};

		// Mapping [-1, 1] onto function domain
		auto trans_from_standard = [domain](auto t) {
			auto const a = critical_point::qi::lower(domain);
			auto const b = critical_point::qi::upper(domain);
			return (a + b + (t * (b - a))) / Real(2.0);
		};

		// Initialize control points (n+2 points for degree n polynomial)
		Eigen::VectorX<Real> control_points = initialize_control_points(degree);
		Eigen::MatrixX<Real> mat_a =
				Eigen::MatrixX<Real>::Zero(degree + 2, degree + 2);
		Eigen::VectorX<Real> vec_b = Eigen::VectorX<Real>::Zero(degree + 2);
		Eigen::VectorX<Real> vec_sol = Eigen::VectorX<Real>::Zero(degree + 2);
		Eigen::VectorX<Real> vec_coeffs = Eigen::VectorX<Real>::Zero(degree + 1);
		std::optional<critical_point::CriticalPointError> critical_point_error{};
		bool critical_point_search_complete = true;
		Real last_max_err = std::numeric_limits<Real>::infinity();

		for (int iter = 1; iter < params_.max_iterations; ++iter) {
			// Build linear system for approximation
			auto const rows = mat_a.rows();
			auto const cols = mat_a.cols();
			for (Eigen::Index i = 0; i < rows; ++i) {
				for (Eigen::Index k = 0; k < cols - 1; ++k) {
					mat_a(i, k) = chebyshev::chebyshev_t(static_cast<std::size_t>(k),
					                                     control_points(i));
				}
				mat_a(i, cols - 1) = (i % 2 == 0) ? Real(1) : Real(-1);
			}

			vec_b =
					control_points.unaryExpr([trans_from_standard, stored_func](auto t) {
						auto x = trans_from_standard(t);
						return stored_func(x);
					});

			// Solving the system
			Eigen::ColPivHouseholderQR<Eigen::MatrixX<Real>> const solver(mat_a);
			vec_sol = solver.solve(vec_b);
			vec_coeffs = vec_sol.head(degree + 1);
			Real E = vec_sol(degree + 1);

			// Defining Error function
			auto error_function =
					[vec_coeffs, stored_func,
			     trans_to_standard]<typename Scalar>(Scalar x) -> Scalar {
				auto t = trans_to_standard(x);
				return stored_func(x) - chebyshev::evaluate_chebyshev(vec_coeffs, t);
			};
			if (params_.verbose) {
				spdlog::info("\nRemez iteration: {}\nCoeff: {}", iter,
				             vec_coeffs.transpose());
			}

			// Locate the maximum error
			auto critical_finder = critical_point::make_critical_point_finder<Real>(
					error_function, params_.finder_config);
			auto cp_result = critical_finder(domain);

			std::vector<std::tuple<Real, Real>> candidate_points{};
			if (!cp_result.has_value()) {
				if (params_.verbose) {
					spdlog::debug("Remez error: {}", cp_result.error());
				}
				critical_point_error = cp_result.error();
				critical_point_search_complete = false;
				if (params_.critical_point_failure_policy ==
				    CriticalPointFailurePolicy::Abort) {
					return std::nullopt;
				}
				append_scan_candidates(candidate_points, domain, degree,
				                       error_function);
			} else if (cp_result->termination() ==
			               critical_point::IsolationTermination::Partial ||
			           !cp_result->root_isolation().zero_regions().empty()) {
				critical_point_search_complete = false;
				if (params_.critical_point_failure_policy ==
				    CriticalPointFailurePolicy::Abort) {
					return std::nullopt;
				}
				append_scan_candidates(candidate_points, domain, degree,
				                       error_function);
			} else {
				candidate_points =
						cp_result->critical_points() |
						ranges::views::transform(
								[&error_function](
										critical_point::CriticalPoint<Real> const& point) {
									Real const location =
											critical_point::qi::midpoint(point.location());
									return std::make_tuple(location, error_function(location));
								}) |
						ranges::to_vector;
				append_scan_candidates(candidate_points, domain, degree,
				                       error_function);
			}

			/// Sorting candidates using priority queue or multiset
			auto set_cmp = [](std::tuple<Real, Real> const& a,
			                  std::tuple<Real, Real> const& b) {
				return std::abs(std::get<1>(a)) > std::abs(std::get<1>(b));
			};

			// Add boundary points
			candidate_points.emplace_back(domain.lower(),
			                              error_function(domain.lower()));
			candidate_points.emplace_back(domain.upper(),
			                              error_function(domain.upper()));
			if (params_.verbose) {
				spdlog::info("Candidate points: {}", candidate_points);
			}

			if (std::abs(E) < params_.abs_tolerance) {
				if (params_.verbose) {
					spdlog::info(
							"Remez: negligible alternation error; evidence complete={}",
							critical_point_search_complete);
				}
				return RemezResult{std::move(vec_coeffs),
				                   params_.abs_tolerance,
				                   iter,
				                   domain,
				                   critical_point_error,
				                   critical_point_search_complete,
				                   critical_point_search_complete};
			}

			// Sort to find maximum error
			ranges::sort(candidate_points, set_cmp);

			auto [x_new, max_err] = candidate_points.front();
			last_max_err = max_err;
			if (params_.verbose) {
				spdlog::info("x_new, max_err: [{}, {}]", x_new, max_err);
			}

			// Checking Equioscillation
			Real const diff = std::abs(std::abs(max_err) - std::abs(E));
			if (diff < params_.tolerance * std::abs(E) ||
			    diff < params_.abs_tolerance) {
				if (params_.verbose) {
					spdlog::info("Remez: Converged");
				}
				return RemezResult{std::move(vec_coeffs),
				                   max_err,
				                   iter,
				                   domain,
				                   critical_point_error,
				                   critical_point_search_complete,
				                   critical_point_search_complete};
			}

			//  Replace weakest alternation point by the new critical point
			if (params_.verbose) {
				spdlog::info(
						"Remez: Replacing alternation point and continuing iteration");
			}
			Real const t_new = trans_to_standard(x_new);

			// find index j with minimal |error| at current alternation points
			Eigen::Index j_min = 0;
			Real min_abs_err = std::numeric_limits<Real>::infinity();

			for (Eigen::Index i = 0; i < control_points.size(); ++i) {
				Real const x_i = trans_from_standard(control_points(i));
				Real const err_i = std::abs(error_function(x_i));

				if (err_i < min_abs_err) {
					min_abs_err = err_i;
					j_min = i;
				}
			}

			// replace that point by the newcomer
			control_points(j_min) = t_new;
			ranges::sort(control_points, std::less<>{});
		}

		if (params_.verbose) {
			spdlog::error("Remez: Error unable to converge");
		}
		if (std::isfinite(last_max_err)) {
			return RemezResult{std::move(vec_coeffs),
			                   last_max_err,
			                   params_.max_iterations,
			                   domain,
			                   critical_point_error,
			                   critical_point_search_complete,
			                   false};
		}
		return std::nullopt;
	}

 private:
	Params params_;

	/**
	 * @brief Initialise n+2 alternation control points as Chebyshev nodes.
	 *
	 * Uses cos(π (2i+1)/(2n+4)) for i=0..n+1 in the standard domain [-1, 1].
	 */
	static auto initialize_control_points(int n) -> Eigen::VectorX<Real> {
		std::vector<Real> points =
				ranges::views::iota(0, n + 2) | ranges::views::transform([n](int i) {
					Real theta =
							std::numbers::pi_v<Real> * (2.0 * i + 1) / (2.0 * n + 4.0);
					return std::cos(theta);
				}) |
				ranges::to_vector;
		Eigen::VectorX<Real> nodes = Eigen::Map<Eigen::VectorX<Real>>(
				points.data(), static_cast<Eigen::Index>(points.size()));
		return nodes;
	};

	template <typename ErrorFunction>
	static auto append_scan_candidates(
			std::vector<std::tuple<Real, Real>>& candidate_points,
			critical_point::interval_t<Real> const& domain,
			int degree,
			ErrorFunction const& error_function) -> void {
		auto const a = critical_point::qi::lower(domain);
		auto const b = critical_point::qi::upper(domain);
		auto const interior_points =
				std::max<std::size_t>(64, static_cast<std::size_t>(degree + 2) * 16);
		auto const spacing = (b - a) / static_cast<Real>(interior_points + 1);

		for (std::size_t i = 1; i <= interior_points; ++i) {
			auto const x = a + spacing * static_cast<Real>(i);
			candidate_points.emplace_back(x, error_function(x));
		}
	}
};

/**
 * @brief Convenience wrapper for a one-shot Remez approximation.
 *
 * Constructs an instance with `params` and calls `approximate` on [a, b].
 */
template <typename F, critical_point::interval_real Real>
auto remez_approximation(F&& func,
                         int degree,
                         Real a = -1,
                         Real b = 1,
                         RemezParams<Real> params = {}) {
	RemezApproximation<Real> remez(params);
	return remez.approximate(std::forward<F>(func), degree, {a, b});
}
/**
 * @brief Evaluate a Remez result at x in its target domain.
 *
 * Applies the affine map from [a, b] to [-1, 1] and evaluates the Chebyshev
 * series stored in `res.coefficients`.
 */
template <critical_point::interval_real Real>
auto evaluate_remez_result(RemezResult<Real> const& res, Real x) -> Real {
	// Transform x to [-1, 1] if needed
	auto a = res.domain.lower();
	auto b = res.domain.upper();
	auto t = (a + b - 2.0 * x) / (a - b);
	return chebyshev::evaluate_chebyshev(res.coefficients, t);
};

}  // namespace qsp_tools::remez

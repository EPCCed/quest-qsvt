module;
#include <expected>
#include <vector>

export module qsp.utils.critical_points:finder;
import :interval_newton;

export namespace qsp_tools::critical_point {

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

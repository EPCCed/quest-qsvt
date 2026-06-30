//
// Golden-section search for 1D unimodal minimization with robust typing.
//
module;
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <numbers>
#include <type_traits>
#include <utility>

#include <spdlog/spdlog.h>
#include <boost/multiprecision/cpp_bin_float.hpp>

export module qsp.utils.golden_search;
import qsp.utils.function_info;

export namespace qsp_tools::golden_search {

/**
 * @file golden_search.ixx
 * @brief Golden-section search utilities for scalar objective minimization.
 *
 * Provides a templated golden-section optimizer for minimising a real-valued
 * function on a closed interval \f$[a, b]\f$. The implementation is type-aware
 * to support builtin floating-point and Boost multiprecision real types, with
 * configurable tolerance, iteration caps, and optional verbose logging.
 */

/**
 * @brief Error codes returned by golden-section routines.
 */
enum class GoldenSearchError : std::uint8_t {
	InvalidInterval,
	MaxIterationsExceeded,
	FunctionEvaluationError,
	NumericalInstability
};

// Implementation details
namespace details {
inline constexpr std::size_t DEFAULT_MAX_ITERATIONS = 1'000;

// Per-type default tolerances

template <floating_point T>
inline T const default_tol_v = [] {
	if constexpr (std::same_as<T, float>) {
		return T{1e-6F};
	} else if constexpr (std::same_as<T, double>) {
		return T{1e-10};
	} else {
		return T{1e-12L};
	}
}();

// Golden‑ratio helpers
template <floating_point T>
inline T const inv_phi_v = [] {
	if constexpr (std::same_as<T, float> || std::same_as<T, double> ||
	              std::same_as<T, long double>) {
		return T{1} / std::numbers::phi_v<T>;
	} else if constexpr (boost::multiprecision::is_number<T>::value) {
		T one("1");
		T two("2");
		T five("5");
		return abs((one - boost::multiprecision::sqrt(five)) / two);
	} else {
		return 1.0L / std::numbers::phi_v<long double>;
	}
}();

template <floating_point T>
inline T const tau_v = T{1} - inv_phi_v<T>;

template <floating_point T>
auto normalise_interval(T a, T b, T tolerance)
		-> std::expected<std::pair<T, T>, GoldenSearchError> {
	using std::abs;
	if (a == b || abs(b - a) <= tolerance) {
		return std::unexpected(GoldenSearchError::InvalidInterval);
	}
	if (a > b) {
		std::swap(a, b);
	}
	return std::pair{a, b};
}

}  // namespace details

/**
 * @brief Configuration options for golden-section minimization.
 *
 * - tolerance: Stop when current interval width ≤ tolerance.
 * - max_iterations: Upper bound on iteration count to avoid infinite loops.
 * - verbose_output: Emit progress via spdlog when true.
 */
template <floating_point T>
struct GoldenConfig {
	T tolerance = details::default_tol_v<T>;
	std::size_t max_iterations = details::DEFAULT_MAX_ITERATIONS;
	bool verbose_output = false;
};

/**
 * @brief Per‑iteration state of the golden-section search.
 *
 * Holds the bracketing interval [lower, upper], interior points c and d,
 * their function values, and iteration index.
 */
template <floating_point T>
struct GoldenState {
	T lower{};
	T upper{};
	T c{};  // right interior (≈0.618)
	T d{};  // left interior  (≈0.382)
	T fc{};
	T fd{};
	std::size_t iter{0};

	[[nodiscard]] constexpr auto width() const noexcept -> T {
		return upper - lower;
	}
	[[nodiscard]] constexpr auto midpoint() const noexcept -> T {
		return (lower + upper) / T{2};
	}
	[[nodiscard]] constexpr auto converged(T tol) const noexcept -> bool {
		return width() <= tol;
	}
};

/**
 * @brief Golden-section optimizer for unimodal 1D functions.
 *
 * Maintains \f$\mathcal{O}(1)\f$ function evaluations per iteration by reusing
 * one interior point each step. Converges linearly with contraction factor
 * \f$\frac{1}{\phi} \approx 0.618\f$.
 *
 * @tparam T Real floating-point type (supports multiprecision).
 */
template <floating_point T>
class GoldenSearchOptimizer {
 public:
	/**
	 * @brief Construct from a unary objective f and configuration.
	 */
	explicit GoldenSearchOptimizer(std::function<T(T)> f,
	                               GoldenConfig<T> cfg = {})
			: f_{std::move(f)}, cfg_{std::move(cfg)} {}

	/**
	 * @brief Minimise \f$f\f$ on \f$[a, b]\f$ using golden-section search.
	 *
	 * Preconditions: \f$f\f$ is unimodal on \f$[a, b]\f$; \f$a \neq b\f$ and
	 * \f$|b-a| > \eta\f$.
	 *
	 * @param a Lower bound (order automatically corrected if a > b).
	 * @param b Upper bound.
	 * @return Midpoint of the final bracket on success, or an error code.
	 */
	[[nodiscard]] auto optimise(T a, T b) const
			-> std::expected<T, GoldenSearchError> {
		// --- initial interval checks ----------------------------------------
		auto interval = details::normalise_interval(a, b, cfg_.tolerance);
		if (!interval) {
			return std::unexpected(interval.error());
		}
		auto const [lower, upper] = *interval;

		// --- initial state ---------------------------------------------------
		GoldenState<T> s{.lower = lower,
		                 .upper = upper,
		                 .c = upper - ((upper - lower) * details::inv_phi_v<T>),
		                 .d = lower + ((upper - lower) * details::inv_phi_v<T>)};

		try {
			s.fd = f_(s.d);
			s.fc = f_(s.c);
		} catch (...) {
			return std::unexpected(GoldenSearchError::FunctionEvaluationError);
		}

		auto next_state = [this](GoldenState<T> cur) {
			if (cur.fc < cur.fd) {
				// [  x1  |  x2  |  x3  |  x4  ]
				// minimum lies in [a, d]
				cur.upper = cur.d;
				cur.d = cur.c;  // reuse
				cur.fd = cur.fc;
				cur.c = cur.d * details::inv_phi_v<T> + cur.lower * details::tau_v<T>;
				cur.fc = f_(cur.c);
			} else {
				// minimum lies in [c, b]
				cur.lower = cur.c;
				cur.c = cur.d;  // reuse
				cur.fc = cur.fd;
				cur.d = cur.c * details::inv_phi_v<T> + cur.upper * details::tau_v<T>;
				cur.fd = f_(cur.d);
			}
			++cur.iter;
			return cur;
		};

		while (!s.converged(cfg_.tolerance) && s.iter < cfg_.max_iterations) {
			if (cfg_.verbose_output) {
				if constexpr (boost::multiprecision::is_number<T>::value) {
					spdlog::debug("[iter {}] [{}, {}], w={:}", s.iter, s.lower.str(),
					              s.upper.str(), s.width().str());
				} else {
					spdlog::debug("[iter {}] [{:.10f}, {:.10f}], w={:.2e}", s.iter,
					              s.lower, s.upper, s.width());
				}
			}
			try {
				s = next_state(s);
			} catch (...) {
				return std::unexpected(GoldenSearchError::FunctionEvaluationError);
			}
		}

		if (!s.converged(cfg_.tolerance)) {
			return std::unexpected(GoldenSearchError::MaxIterationsExceeded);
		}

		if (cfg_.verbose_output) {
			if constexpr (boost::multiprecision::is_number<T>::value) {
				spdlog::info("Converged in {} iterations → {}", s.iter,
				             s.midpoint().str());
			} else {
				spdlog::info("Converged in {} iterations → {:.10f}", s.iter,
				             s.midpoint());
			}
		}
		return s.midpoint();
	}

 private:
	std::function<T(T)> f_;
	GoldenConfig<T> cfg_;
};

//  Helpers (deduce argument type) ---------------------------------------------

namespace details {
template <typename F>
using arg_t =
		typename qsp_tools::Function_Traits<std::decay_t<F>>::template argument<0>;
}

/**
 * @brief Build a GoldenSearchOptimizer from a callable, deducing type T.
 */
template <typename F>
	requires qsp_tools::floating_point<details::arg_t<F>> &&
           std::invocable<F, details::arg_t<F>> &&
           std::convertible_to<std::invoke_result_t<F, details::arg_t<F>>,
                               details::arg_t<F>>
[[nodiscard]] auto make_golden_search_optimizer(
		F&& obj,
		GoldenConfig<details::arg_t<F>> cfg = {}) {
	using T = details::arg_t<F>;
	return GoldenSearchOptimizer<T>{std::function<T(T)>{std::forward<F>(obj)},
	                                std::move(cfg)};
}

/**
 * @brief One-shot golden-section minimization convenience function.
 *
 * Constructs an optimizer with `obj` and runs `optimise(a, b)`.
 *
 * @param obj Objective function f: T -> T.
 * @param a   Lower bound.
 * @param b   Upper bound.
 * @param cfg Optional configuration.
 * @return Minimiser estimate (midpoint of final bracket) or error code.
 */
template <typename F>
	requires qsp_tools::floating_point<details::arg_t<F>> &&
           std::invocable<F, details::arg_t<F>> &&
           std::convertible_to<std::invoke_result_t<F, details::arg_t<F>>,
                               details::arg_t<F>>
[[nodiscard]] auto golden_section_minimise(
		F&& obj,
		details::arg_t<F> a,
		details::arg_t<F> b,
		GoldenConfig<details::arg_t<F>> cfg = {})
		-> std::expected<details::arg_t<F>, GoldenSearchError> {
	return make_golden_search_optimizer(std::forward<F>(obj), std::move(cfg))
	    .optimise(a, b);
}

}  // namespace qsp_tools::golden_search


//
// Golden-section search for 1D unimodal minimization with robust typing.
//
#pragma once

#include <cmath>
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

#include "function_info.hpp"

namespace qsp_tools::golden_search {

/**
 * @file golden_search.hpp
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
	InvalidConfiguration,
	InvalidInterval,
	MaxIterationsExceeded,
	FunctionEvaluationError,
	NonFiniteObjective,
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
[[nodiscard]] auto is_finite(T const& value) -> bool {
	using std::isfinite;
	return isfinite(value);
}

template <floating_point T>
auto normalise_interval(T a, T b, T tolerance)
		-> std::expected<std::pair<T, T>, GoldenSearchError> {
	using std::abs;
	if (!is_finite(a) || !is_finite(b)) {
		return std::unexpected(GoldenSearchError::InvalidInterval);
	}
	if (a > b) {
		std::swap(a, b);
	}
	T const width = b - a;
	if (!is_finite(width)) {
		return std::unexpected(GoldenSearchError::NumericalInstability);
	}
	if (a == b || abs(width) <= tolerance) {
		return std::unexpected(GoldenSearchError::InvalidInterval);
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
	T c{};  // left interior  (≈0.382)
	T d{};  // right interior (≈0.618)
	T fc{};
	T fd{};
	std::size_t iter{0};

	[[nodiscard]] constexpr auto width() const noexcept -> T {
		return upper - lower;
	}
	[[nodiscard]] constexpr auto midpoint() const noexcept -> T {
		return lower + width() / T{2};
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
		if (!details::is_finite(cfg_.tolerance) || !(cfg_.tolerance > T{0})) {
			return std::unexpected(GoldenSearchError::InvalidConfiguration);
		}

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

		auto evaluate = [this](T const& x) -> std::expected<T, GoldenSearchError> {
			try {
				T const value = f_(x);
				if (!details::is_finite(value)) {
					return std::unexpected(GoldenSearchError::NonFiniteObjective);
				}
				return value;
			} catch (...) {
				return std::unexpected(GoldenSearchError::FunctionEvaluationError);
			}
		};

		if (!(s.lower < s.c && s.c < s.d && s.d < s.upper)) {
			return std::unexpected(GoldenSearchError::NumericalInstability);
		}
		auto fc = evaluate(s.c);
		if (!fc) {
			return std::unexpected(fc.error());
		}
		s.fc = *fc;
		auto fd = evaluate(s.d);
		if (!fd) {
			return std::unexpected(fd.error());
		}
		s.fd = *fd;

		while (!s.converged(cfg_.tolerance)) {
			if (s.iter >= cfg_.max_iterations) {
				return std::unexpected(GoldenSearchError::MaxIterationsExceeded);
			}
			if (cfg_.verbose_output) {
				if constexpr (boost::multiprecision::is_number<T>::value) {
					spdlog::debug("[iter {}] [{}, {}], w={:}", s.iter, s.lower.str(),
					              s.upper.str(), s.width().str());
				} else {
					spdlog::debug("[iter {}] [{:.10f}, {:.10f}], w={:.2e}", s.iter,
					              s.lower, s.upper, s.width());
				}
			}

			T const old_width = s.width();
			bool const contract_left = s.fc < s.fd;
			if (contract_left) {
				s.upper = s.d;
				s.d = s.c;
				s.fd = s.fc;
			} else {
				s.lower = s.c;
				s.c = s.d;
				s.fc = s.fd;
			}
			++s.iter;

			T const new_width = s.width();
			if (!details::is_finite(new_width) || !(new_width < old_width)) {
				return std::unexpected(GoldenSearchError::NumericalInstability);
			}
			if (s.converged(cfg_.tolerance)) {
				break;
			}

			if (contract_left) {
				s.c = s.upper - new_width * details::inv_phi_v<T>;
				if (!(s.lower < s.c && s.c < s.d && s.d < s.upper)) {
					return std::unexpected(GoldenSearchError::NumericalInstability);
				}
				auto next_fc = evaluate(s.c);
				if (!next_fc) {
					return std::unexpected(next_fc.error());
				}
				s.fc = *next_fc;
			} else {
				s.d = s.lower + new_width * details::inv_phi_v<T>;
				if (!(s.lower < s.c && s.c < s.d && s.d < s.upper)) {
					return std::unexpected(GoldenSearchError::NumericalInstability);
				}
				auto next_fd = evaluate(s.d);
				if (!next_fd) {
					return std::unexpected(next_fd.error());
				}
				s.fd = *next_fd;
			}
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
		typename qsp_tools::FunctionTraits<std::decay_t<F>>::template argument<0>;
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
